#ifndef NETWORK_HPP
#define NETWORK_HPP

#include <curl/curl.h>
#include <openssl/evp.h>

#include <memory>
#include <optional>
#include <string>

struct EvpKeyDeleter {
    void operator()(EVP_PKEY* key) const {
        EVP_PKEY_free(key);
    }
};

struct ApiResponse {
    long statusCode = 0;
    std::string body;
};

class NetworkManager {
public:
    explicit NetworkManager(bool useDemo = true);
    ~NetworkManager();

    bool loadPrivateKey(const std::string& keyPath);
    std::optional<std::string> signText(const std::string& text) const;

    std::optional<ApiResponse> sendApiRequest(
        const std::string& method,
        const std::string& path,
        const std::string& body,
        const std::string& apiKeyId
    );

    bool connectWebSocket(const std::string& apiKeyId);
    bool sendWebSocketMessage(const std::string& message);
    std::optional<std::string> receiveWebSocketMessage(long timeoutMs = -1);
    void closeWebSocket();
    bool isWebSocketConnected() const;

private:
    std::unique_ptr<EVP_PKEY, EvpKeyDeleter> privateKey_;
    bool useDemo_;
    CURL* webSocket_ = nullptr;
    std::string pendingWebSocketMessage_;
};

#endif // NETWORK_HPP