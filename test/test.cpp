#include "../mcast/network.hpp"

#include <cstdlib>
#include <iostream>

int main()
{
    const char* keyPath = std::getenv("KALSHI_PRIVATE_KEY_PATH");
    const char* apiKeyId = std::getenv("KALSHI_API_KEY_ID");

    if (!keyPath || !apiKeyId) {
        std::cerr
            << "Set KALSHI_PRIVATE_KEY_PATH and "
               "KALSHI_API_KEY_ID\n";
        return 1;
    }

    NetworkManager network;

    if (!network.loadPrivateKey(keyPath)) {
        return 1;
    }

    const std::optional<ApiResponse> response =
        network.sendApiRequest(
            "GET",
            "/trade-api/v2/portfolio/balance",
            "",
            apiKeyId
        );

    if (!response) {
        return 1;
    }

    std::cout << "HTTP " << response->statusCode << '\n';
    std::cout << response->body << '\n';
}