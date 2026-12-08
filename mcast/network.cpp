#include "network.hpp"

#include <openssl/pem.h>
#include <curl/curl.h>

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <iostream>
#include <vector>

namespace {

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

}

NetworkManager::NetworkManager()
{
    curl_global_init(CURL_GLOBAL_DEFAULT);
}

NetworkManager::~NetworkManager()
{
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

    const std::string timestamp = std::to_string(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );

    const std::string normalizedMethod = toUpper(method);
    const std::string signingPath = path.substr(0, path.find('?'));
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

    const std::string url = "https://api.elections.kalshi.com" + path;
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
