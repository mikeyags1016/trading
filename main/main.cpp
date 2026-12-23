#include "main.hpp"

#include <csignal>
#include <cstdlib>
#include <iostream>
#include <utility>

namespace {

volatile std::sig_atomic_t shutdownRequested = 0;

void handleInterrupt(int)
{
    shutdownRequested = 1;
}

}

TradingApp::TradingApp(std::string keyPath, std::string apiKeyId)
    : keyPath_(std::move(keyPath)),
      apiKeyId_(std::move(apiKeyId))
{
}

int TradingApp::run()
{
    if (shutdownRequested) {
        return 0;
    }
    if (!network_.loadPrivateKey(keyPath_)) {
        return 1;
    }
    if (!network_.connectWebSocket(apiKeyId_)) {
        return 1;
    }
    if (shutdownRequested) {
        network_.closeWebSocket();
        return 0;
    }

    const std::string subscription =
        R"({"id":1,"cmd":"subscribe","params":{"channels":["ticker"]}})";
    if (!network_.sendWebSocketMessage(subscription)) {
        return 1;
    }

    std::cout << "Subscribed to all ticker updates. Press Ctrl+C to stop.\n";
    while (!shutdownRequested && network_.isWebSocketConnected()) {
        const std::optional<std::string> message =
            network_.receiveWebSocketMessage(500);
        if (!message) {
            if (shutdownRequested) {
                break;
            }
            if (network_.isWebSocketConnected()) {
                continue;
            }
            std::cerr << "WebSocket connection closed or receive failed.\n";
            return 1;
        }
        std::cout << *message << '\n';
    }

    network_.closeWebSocket();
    if (shutdownRequested) {
        std::cout << "WebSocket closed.\n";
    }
    return 0;
}

int main()
{
    const char* keyPath = std::getenv("KALSHI_PRIVATE_KEY_PATH");
    const char* apiKeyId = std::getenv("KALSHI_API_KEY_ID");

    if (!keyPath || !apiKeyId) {
        std::cerr
            << "Set KALSHI_PRIVATE_KEY_PATH and KALSHI_API_KEY_ID\n";
        return 1;
    }

    if (std::signal(SIGINT, handleInterrupt) == SIG_ERR) {
        std::cerr << "Unable to install Ctrl+C handler.\n";
        return 1;
    }

    TradingApp app(keyPath, apiKeyId);
    return app.run();
}
