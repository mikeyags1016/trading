#include "main.hpp"

#include <cstdlib>
#include <iostream>
#include <regex>
#include <utility>
#include <vector>

namespace {

const std::string marketSeriesTicker = "KXFEDDECISION";

std::optional<std::vector<std::string>> getOpenMarketTickers(
    NetworkManager& network,
    const std::string& apiKeyId
)
{
    const auto response = network.sendApiRequest(
        "GET",
        "/trade-api/v2/markets?series_ticker=" + marketSeriesTicker
            + "&status=open&limit=1000",
        "",
        apiKeyId
    );
    if (!response) {
        return std::nullopt;
    }
    if (response->statusCode != 200) {
        std::cerr << "Unable to list open " << marketSeriesTicker
                  << " markets (HTTP " << response->statusCode << ").\n";
        return std::nullopt;
    }

    const std::regex tickerPattern(
        R"regex("ticker"\s*:\s*"([A-Z0-9.-]+)")regex"
    );
    std::vector<std::string> tickers;
    for (std::sregex_iterator match(
             response->body.begin(),
             response->body.end(),
             tickerPattern), end;
         match != end;
         ++match) {
        tickers.push_back((*match)[1].str());
    }

    if (tickers.empty()) {
        std::cerr << "No open markets found for " << marketSeriesTicker
                  << ".\n";
        return std::nullopt;
    }
    return tickers;
}

}

TradingApp::TradingApp(std::string keyPath, std::string apiKeyId)
    : keyPath_(std::move(keyPath)),
      apiKeyId_(std::move(apiKeyId))
{
}

int TradingApp::run()
{
    if (!network_.loadPrivateKey(keyPath_)) {
        return 1;
    }
    const auto marketTickers = getOpenMarketTickers(network_, apiKeyId_);
    if (!marketTickers) {
        return 1;
    }

    // Store open markets in the fed_markets map for later use.
    for (const auto& ticker : *marketTickers) {
        fed_markets[ticker] =
            Market{
                MarketData{ticker, marketSeriesTicker, "", "", "open", "", 0},
                OrderBookInst{}
            };
    }

    // Fetch and print the raw REST order-book response for each open market.
    int result = 0;
    for (const auto& [key, market] : fed_markets) {
        const auto response = network_.sendApiRequest(
            "GET",
            "/trade-api/v2/markets/" + market.data.ticker + "/orderbook",
            "",
            apiKeyId_
        );
        if (!response) {
            result = 1;
            continue;
        }
        if (response->statusCode != 200) {
            std::cerr << "Unable to get order book for " << key
                      << " (HTTP " << response->statusCode << "): "
                      << response->body << '\n';
            result = 1;
            continue;
        }

        std::cout << "Order book API response for " << key << ":\n"
                  << response->body << "\n\n";
    }
    return result;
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

    TradingApp app(keyPath, apiKeyId);
    return app.run();
}
