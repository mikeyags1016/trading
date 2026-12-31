#include "network.hpp"

#include <openssl/pem.h>
#include <curl/curl.h>

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cerrno>
#include <iostream>
#include <limits>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/select.h>
#endif

namespace {

constexpr long sendTimeoutMs = 30000;
constexpr std::size_t maxWebSocketMessageSize = 16 * 1024 * 1024;

size_t appendResponse(char* data, size_t size, size_t count, void* userData)
{
    const size_t bytes = size * count;
    auto* response = static_cast<std::string*>(userData);
    response->append(data, bytes);
    return bytes;
}

std::string base64Encode(const std::vector<unsigned char>& bytes)
{
    if (bytes.empty()) {
        return {};
    }

    const std::size_t encodedLength =
        4 * ((bytes.size() + 2) / 3) + 1;
    std::vector<unsigned char> encoded(encodedLength);

    const int resultLength = EVP_EncodeBlock(
        encoded.data(),
        bytes.data(),
        static_cast<int>(bytes.size())
    );
    if (resultLength <= 0) {
        return {};
    }

    return std::string(
        reinterpret_cast<const char*>(encoded.data()),
        static_cast<std::size_t>(resultLength)
    );
}

std::string toUpper(std::string text)
{
    for (char& character : text) {
        if (character >= 'a' && character <= 'z') {
            character = static_cast<char>(character - 'a' + 'A');
        }
    }
    return text;
}

int waitForSocket(CURL* curl, bool writable, long timeoutMs)
{
    curl_socket_t socket = CURL_SOCKET_BAD;
    if (curl_easy_getinfo(curl, CURLINFO_ACTIVESOCKET, &socket) != CURLE_OK
            || socket == CURL_SOCKET_BAD) {
        std::cerr << "Error: Unable to get WebSocket socket.\n";
        return -1;
    }

    fd_set sockets;
    FD_ZERO(&sockets);
    FD_SET(socket, &sockets);

    timeval timeout;
    timeval* timeoutPointer = nullptr;
    if (timeoutMs >= 0) {
        timeout.tv_sec = static_cast<long>(timeoutMs / 1000);
        timeout.tv_usec = static_cast<long>((timeoutMs % 1000) * 1000);
        timeoutPointer = &timeout;
    }

#ifdef _WIN32
    const int result = select(
        0,
        writable ? nullptr : &sockets,
        writable ? &sockets : nullptr,
        nullptr,
        timeoutPointer
    );
#else
    const int result = select(
        static_cast<int>(socket) + 1,
        writable ? nullptr : &sockets,
        writable ? &sockets : nullptr,
        nullptr,
        timeoutPointer
    );
#endif

    if (result == 0) {
        return 0;
    }
    if (result < 0) {
#ifdef _WIN32
        if (WSAGetLastError() == WSAEINTR) {
            return 0;
        }
#else
        if (errno == EINTR) {
            return 0;
        }
#endif
        std::cerr << "Error: Waiting for WebSocket data failed.\n";
        return -1;
    }
    return 1;
}

}

NetworkManager::NetworkManager(bool useDemo)
    : useDemo_(useDemo)
{
    curl_global_init(CURL_GLOBAL_DEFAULT);
}

NetworkManager::~NetworkManager()
{
    closeWebSocket();
    curl_global_cleanup();
}

bool NetworkManager::loadPrivateKey(const std::string& keyPath)
{
    FILE* keyFile = std::fopen(keyPath.c_str(), "r");
    if (!keyFile) {
        std::cerr << "Error: Unable to open private key file: "
                  << keyPath << '\n';
        return false;
    }

    EVP_PKEY* key = PEM_read_PrivateKey(
        keyFile,
        nullptr,
        nullptr,
        nullptr
    );
    std::fclose(keyFile);

    if (!key) {
        std::cerr << "Error: Unable to load private key.\n";
        return false;
    }

    if (EVP_PKEY_id(key) != EVP_PKEY_ED25519) {
        EVP_PKEY_free(key);
        std::cerr << "Error: Private key is not Ed25519.\n";
        return false;
    }

    privateKey_.reset(key);
    return true;
}

std::optional<std::string> NetworkManager::signText(const std::string& text) const
{
    if (!privateKey_) {
        return std::nullopt;
    }

    EVP_MD_CTX* context = EVP_MD_CTX_new();
    if (!context) {
        return std::nullopt;
    }

    const bool initialized = EVP_DigestSignInit(
        context,
        nullptr,
        nullptr,
        nullptr,
        privateKey_.get()
    ) == 1;

    std::size_t signatureLength = 0;
    const bool lengthKnown = initialized &&
        EVP_DigestSign(
            context,
            nullptr,
            &signatureLength,
            reinterpret_cast<const unsigned char*>(text.data()),
            text.size()
        ) == 1;

    std::optional<std::string> result;

    if (lengthKnown) {
        std::vector<unsigned char> signature(signatureLength);
        if (EVP_DigestSign(
                context,
                signature.data(),
                &signatureLength,
                reinterpret_cast<const unsigned char*>(text.data()),
                text.size()
            ) == 1) {
            signature.resize(signatureLength);
            result = base64Encode(signature);
            if (result->empty()) {
                result.reset();
            }
        }
    }

    EVP_MD_CTX_free(context);
    return result;
}

std::optional<ApiResponse> NetworkManager::sendApiRequest(
    const std::string& method,
    const std::string& path,
    const std::string& body,
    const std::string& apiKeyId
)
{
    if (!privateKey_) {
        std::cerr << "Error: Private key has not been loaded.\n";
        return std::nullopt;
    }

    if (apiKeyId.empty()) {
        std::cerr << "Error: API key ID is required.\n";
        return std::nullopt;
    }

    if (path.empty() || path.front() != '/') {
        std::cerr << "Error: API path must start with '/'.\n";
        return std::nullopt;
    }

    const std::string normalizedMethod = toUpper(method);
    const std::string signingPath = path.substr(0, path.find('?'));
    const std::string orderPath = "/trade-api/v2/portfolio/orders";
    if (!useDemo_
            && normalizedMethod != "GET"
            && signingPath.compare(0, orderPath.size(), orderPath) == 0
            && (signingPath.size() == orderPath.size()
                || signingPath[orderPath.size()] == '/')) {
        std::cerr << "Error: Order requests are disabled in production mode.\n";
        return std::nullopt;
    }

    const std::string timestamp = std::to_string(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );

    const std::string signingText =
        timestamp + normalizedMethod + signingPath;

    const std::optional<std::string> signature = signText(signingText);
    if (!signature) {
        std::cerr << "Error: Unable to sign API request.\n";
        return std::nullopt;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        std::cerr << "Error: Unable to initialize libcurl.\n";
        return std::nullopt;
    }

    const std::string url = (useDemo_
        ? "https://demo-api.kalshi.co"
        : "https://api.elections.kalshi.com") + path;
    std::string responseBody;

    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Accept: application/json");
    headers = curl_slist_append(headers, "Content-Type: application/json");

    const std::string apiKeyHeader = "KALSHI-ACCESS-KEY: " + apiKeyId;
    const std::string timestampHeader =
        "KALSHI-ACCESS-TIMESTAMP: " + timestamp;
    const std::string signatureHeader =
        "KALSHI-ACCESS-SIGNATURE: " + *signature;

    headers = curl_slist_append(headers, apiKeyHeader.c_str());
    headers = curl_slist_append(headers, timestampHeader.c_str());
    headers = curl_slist_append(headers, signatureHeader.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, normalizedMethod.c_str());

    if (!body.empty()) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE,
                         static_cast<long>(body.size()));
    }

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, appendResponse);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &responseBody);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    const CURLcode transferResult = curl_easy_perform(curl);

    long statusCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &statusCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (transferResult != CURLE_OK) {
        std::cerr << "API request failed: "
                  << curl_easy_strerror(transferResult) << '\n';
        return std::nullopt;
    }

    return ApiResponse{statusCode, std::move(responseBody)};
}

bool NetworkManager::connectWebSocket(
    const std::string& apiKeyId
)
{
    if (!privateKey_) {
        std::cerr << "Error: Private key has not been loaded.\n";
        return false;
    }

    if (apiKeyId.empty()) {
        std::cerr << "Error: API key ID is required.\n";
        return false;
    }

    closeWebSocket();

    const std::string timestamp = std::to_string(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );
    const std::string path = "/trade-api/ws/v2";
    const std::optional<std::string> signature =
        signText(timestamp + "GET" + path);
    if (!signature) {
        std::cerr << "Error: Unable to sign WebSocket handshake.\n";
        return false;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        std::cerr << "Error: Unable to initialize libcurl.\n";
        return false;
    }

    curl_slist* headers = nullptr;
    const std::string keyHeader = "KALSHI-ACCESS-KEY: " + apiKeyId;
    const std::string timestampHeader =
        "KALSHI-ACCESS-TIMESTAMP: " + timestamp;
    const std::string signatureHeader =
        "KALSHI-ACCESS-SIGNATURE: " + *signature;
    const char* headerValues[] = {
        keyHeader.c_str(),
        timestampHeader.c_str(),
        signatureHeader.c_str()
    };

    for (const char* value : headerValues) {
        curl_slist* updatedHeaders = curl_slist_append(headers, value);
        if (!updatedHeaders) {
            std::cerr << "Error: Unable to create WebSocket headers.\n";
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
            return false;
        }
        headers = updatedHeaders;
    }

    const std::string url = useDemo_
        ? "wss://external-api-ws.demo.kalshi.co" + path
        : "wss://external-api-ws.kalshi.com" + path;
    char errorBuffer[CURL_ERROR_SIZE] = {};
    CURLcode result = curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    if (result == CURLE_OK) {
        result = curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    }
    if (result == CURLE_OK) {
        result = curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 2L);
    }
    if (result == CURLE_OK) {
        result = curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    }
    if (result == CURLE_OK) {
        result = curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errorBuffer);
    }
    if (result == CURLE_OK) {
        result = curl_easy_perform(curl);
    }

    long statusCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &statusCode);
    curl_slist_free_all(headers);

    if (result != CURLE_OK || statusCode != 101) {
        std::cerr << "WebSocket connection failed";
        if (statusCode != 0) {
            std::cerr << " (HTTP " << statusCode << ')';
        }
        if (errorBuffer[0] != '\0') {
            std::cerr << ": " << errorBuffer;
        } else if (result != CURLE_OK) {
            std::cerr << ": " << curl_easy_strerror(result);
        }
        std::cerr << '\n';
        curl_easy_cleanup(curl);
        return false;
    }

    webSocket_ = curl;
    return true;
}

bool NetworkManager::sendWebSocketMessage(const std::string& message)
{
    if (!webSocket_) {
        std::cerr << "Error: WebSocket is not connected.\n";
        return false;
    }
    if (message.empty()) {
        std::cerr << "Error: WebSocket message must not be empty.\n";
        return false;
    }

    std::size_t offset = 0;
    while (offset < message.size()) {
        std::size_t sent = 0;
        const CURLcode result = curl_ws_send(
            webSocket_,
            message.data() + offset,
            message.size() - offset,
            &sent,
            0,
            CURLWS_TEXT
        );

        if (result != CURLE_OK && result != CURLE_AGAIN) {
            std::cerr << "WebSocket send failed: "
                      << curl_easy_strerror(result) << '\n';
            return false;
        }

        if (result == CURLE_AGAIN) {
            const int ready =
                waitForSocket(webSocket_, true, sendTimeoutMs);
            if (ready == 0) {
                std::cerr << "Error: Timed out waiting to send WebSocket message.\n";
                return false;
            }
            if (ready < 0) {
                return false;
            }
            continue;
        }

        offset += sent;
        if (offset < message.size()) {
            const int ready =
                waitForSocket(webSocket_, true, sendTimeoutMs);
            if (ready == 0) {
                std::cerr << "Error: Timed out waiting to send WebSocket message.\n";
                return false;
            }
            if (ready < 0) {
                return false;
            }
        }
    }

    return true;
}

std::optional<std::string> NetworkManager::receiveWebSocketMessage(
    long timeoutMs
)
{
    if (!webSocket_) {
        std::cerr << "Error: WebSocket is not connected.\n";
        return std::nullopt;
    }
    if (timeoutMs < -1) {
        std::cerr << "Error: WebSocket timeout must be -1 or greater.\n";
        return std::nullopt;
    }

    const auto deadline = timeoutMs >= 0
        ? std::chrono::steady_clock::now()
            + std::chrono::milliseconds(timeoutMs)
        : std::chrono::steady_clock::time_point::max();
    bool readImmediately = false;

    for (;;) {
        if (!readImmediately) {
            long remainingMs = -1;
            if (timeoutMs >= 0) {
                const auto remaining = std::chrono::duration_cast<
                    std::chrono::milliseconds>(
                        deadline - std::chrono::steady_clock::now()
                    ).count();
                remainingMs = remaining <= 0
                    ? 0
                    : remaining > std::numeric_limits<long>::max()
                    ? std::numeric_limits<long>::max()
                    : static_cast<long>(remaining);
            }

            const int ready = waitForSocket(webSocket_, false, remainingMs);
            if (ready == 0) {
                return std::nullopt;
            }
            if (ready < 0) {
                curl_easy_cleanup(webSocket_);
                webSocket_ = nullptr;
                pendingWebSocketMessage_.clear();
                return std::nullopt;
            }
        }

        readImmediately = false;
        char buffer[4096];
        std::size_t received = 0;
        const curl_ws_frame* frame = nullptr;
        const CURLcode result = curl_ws_recv(
            webSocket_,
            buffer,
            sizeof(buffer),
            &received,
            &frame
        );

        if (result == CURLE_AGAIN) {
            continue;
        }
        if (result != CURLE_OK) {
            std::cerr << "WebSocket receive failed: "
                      << curl_easy_strerror(result) << '\n';
            curl_easy_cleanup(webSocket_);
            webSocket_ = nullptr;
            pendingWebSocketMessage_.clear();
            return std::nullopt;
        }
        if (!frame) {
            std::cerr << "Error: WebSocket returned no frame metadata.\n";
            curl_easy_cleanup(webSocket_);
            webSocket_ = nullptr;
            pendingWebSocketMessage_.clear();
            return std::nullopt;
        }
        if ((frame->flags & CURLWS_CLOSE) != 0) {
            std::cerr << "WebSocket server closed the connection.\n";
            closeWebSocket();
            return std::nullopt;
        }
        if ((frame->flags & (CURLWS_PING | CURLWS_PONG)) != 0) {
            readImmediately = frame->bytesleft > 0;
            continue;
        }
        if ((frame->flags & CURLWS_TEXT) == 0) {
            std::cerr << "Error: Received a non-text WebSocket message.\n";
            closeWebSocket();
            return std::nullopt;
        }
        if (received > maxWebSocketMessageSize
                - pendingWebSocketMessage_.size()) {
            std::cerr << "Error: WebSocket message exceeds the 16 MiB limit.\n";
            closeWebSocket();
            return std::nullopt;
        }

        pendingWebSocketMessage_.append(buffer, received);
        if (frame->bytesleft > 0 || (frame->flags & CURLWS_CONT) != 0) {
            readImmediately = true;
            continue;
        }

        std::string message = std::move(pendingWebSocketMessage_);
        pendingWebSocketMessage_.clear();
        return message;
    }
}

void NetworkManager::closeWebSocket()
{
    if (!webSocket_) {
        return;
    }

    const unsigned char closePayload[] = {0x03, 0xE8};
    std::size_t offset = 0;
    while (offset < sizeof(closePayload)) {
        std::size_t sent = 0;
        const CURLcode result = curl_ws_send(
            webSocket_,
            closePayload + offset,
            sizeof(closePayload) - offset,
            &sent,
            0,
            CURLWS_CLOSE
        );
        if (result == CURLE_AGAIN) {
            if (waitForSocket(webSocket_, true, 1000) == 1) {
                continue;
            }
        } else if (result == CURLE_OK) {
            offset += sent;
            if (offset == sizeof(closePayload)) {
                break;
            }
            if (sent > 0 && waitForSocket(webSocket_, true, 1000) == 1) {
                continue;
            }
        }

        std::cerr << "Warning: Unable to send WebSocket close frame";
        if (result != CURLE_OK && result != CURLE_AGAIN) {
            std::cerr << ": " << curl_easy_strerror(result);
        }
        std::cerr << '\n';
        break;
    }

    curl_easy_cleanup(webSocket_);
    webSocket_ = nullptr;
    pendingWebSocketMessage_.clear();
}

bool NetworkManager::isWebSocketConnected() const
{
    return webSocket_ != nullptr;
}
