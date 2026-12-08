#ifndef NETWORK_HPP
#define NETWORK_HPP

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
    NetworkManager();
    ~NetworkManager();

    bool loadPrivateKey(const std::string& keyPath);
    std::optional<std::string> signText(const std::string& text) const;

    std::optional<ApiResponse> sendApiRequest(
        const std::string& method,
        const std::string& path,
        const std::string& body,
        const std::string& apiKeyId
    );

private:
    std::unique_ptr<EVP_PKEY, EvpKeyDeleter> privateKey_;
};

#endif // NETWORK_HPP