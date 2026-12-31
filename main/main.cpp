#include "main.hpp"

#include <csignal>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <regex>
#include <string>
#include <utility>
#include <vector>

namespace {

volatile std::sig_atomic_t shutdownRequested = 0;
const std::string marketSeriesTicker = "KXFEDDECISION";

bool parseDemoValue(std::string value, bool& useDemo)
{
    const auto notSpace = [](unsigned char character) {
        return !std::isspace(character);
    };
    const auto first = std::find_if(value.begin(), value.end(), notSpace);
    const auto last = std::find_if(value.rbegin(), value.rend(), notSpace).base();
    if (first >= last) {
        return false;
    }
    value = std::string(first, last);
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char character) {
            return static_cast<char>(std::tolower(character));
        });

    if (value == "true") {
        useDemo = true;
        return true;
    }
    if (value == "false") {
        useDemo = false;
        return true;
    }
    return false;
}

std::optional<bool> loadAndSaveDemoMode()
{
    const char* environmentValue = std::getenv("DEMO");
    bool useDemo = true;
    if (environmentValue) {
        if (!parseDemoValue(environmentValue, useDemo)) {
            std::cerr << "DEMO must be set to true or false.\n";
            return std::nullopt;
        }
    } else {
        std::ifstream config("config.ini");
        if (config) {
            std::string line;
            bool foundDemo = false;
            while (std::getline(config, line)) {
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (line.empty() || line[0] == '#') {
                    continue;
                }
                const std::size_t separator = line.find('=');
                if (separator == std::string::npos
                        || line.substr(0, separator) != "DEMO"
                        || foundDemo
                        || !parseDemoValue(line.substr(separator + 1), useDemo)) {
                    std::cerr << "Invalid config.ini; expected one DEMO=true "
                                 "or DEMO=false setting.\n";
                    return std::nullopt;
                }
                foundDemo = true;
            }
            if (!foundDemo) {
                std::cerr << "config.ini is missing its DEMO setting.\n";
                return std::nullopt;
            }
        } else if (std::filesystem::exists("config.ini")) {
            std::cerr << "Unable to read config.ini.\n";
            return std::nullopt;
        }
    }

    std::ofstream config("config.ini", std::ios::trunc);
    if (!config) {
        std::cerr << "Unable to save DEMO mode to config.ini.\n";
        return std::nullopt;
    }
    config << "DEMO=" << (useDemo ? "true" : "false") << '\n';
    if (!config) {
        std::cerr << "Failed writing DEMO mode to config.ini.\n";
        return std::nullopt;
    }
    return useDemo;
}

void handleInterrupt(int)
{
    shutdownRequested = 1;
}

bool getJsonStringField(
    const std::string& json,
    const std::string& field,
    std::string& value
)
{
    const std::regex pattern(
        "\"" + field + R"regex("\s*:\s*"([^"\\]*)")regex"
    );
    std::smatch match;
    if (!std::regex_search(json, match, pattern)) {
        return false;
    }
    value = match[1].str();
    return true;
}

bool getJsonUnsignedField(
    const std::string& json,
    const std::string& field,
    std::uint64_t& value
)
{
    const std::regex pattern("\"" + field + R"("\s*:\s*([0-9]+))");
    std::smatch match;
    if (!std::regex_search(json, match, pattern)) {
        return false;
    }

    value = 0;
    for (char character : match[1].str()) {
        const unsigned int digit =
            static_cast<unsigned int>(character - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    return true;
}

void printOrderBook(const std::string& ticker, const OrderBook& orderBook)
{
    const auto printSide = [](
        const char* side,
        const std::map<int, PriceLevel, std::greater<int>>& levels
    ) {
        std::cout << "  " << side << " bids:\n";
        if (levels.empty()) {
            std::cout << "    (empty)\n";
            return;
        }
        for (const auto& [priceCents, level] : levels) {
            std::cout << "    $" << std::fixed << std::setprecision(2)
                      << priceCents / 100.0 << " : "
                      << level.quantityCenti / 100.0 << '\n';
        }
    };

    std::cout << "\nOrder book for " << ticker
              << " (sequence " << orderBook.sequence << "):\n";
    printSide("YES", orderBook.yes_bids);
    printSide("NO", orderBook.no_bids);
}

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

TradingApp::TradingApp(
    std::string keyPath,
    std::string apiKeyId,
    bool useDemo
)
    : network_(useDemo),
      keyPath_(std::move(keyPath)),
      apiKeyId_(std::move(apiKeyId)),
      useDemo_(useDemo)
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

    if (!network_.connectWebSocket(apiKeyId_)) {
        return 1;
    }
    if (shutdownRequested) {
        network_.closeWebSocket();
        return 0;
    }

    std::string subscription =
        R"({"id":1,"cmd":"subscribe","params":{"channels":["orderbook_delta"],"market_tickers":[)";
    for (std::size_t i = 0; i < marketTickers->size(); ++i) {
        if (i > 0) {
            subscription += ',';
        }
        subscription += '"' + (*marketTickers)[i] + '"';
    }
    subscription += "]}}";
    if (!network_.sendWebSocketMessage(subscription)) {
        return 1;
    }

    std::cout << "Subscribed to orderbook updates for "
              << marketTickers->size() << " open " << marketSeriesTicker
              << " markets in " << (useDemo_ ? "DEMO" : "PRODUCTION")
              << " mode. Press Ctrl+C to stop.\n";

    std::uint64_t lastSequence = 0;
    bool haveSequence = false;
    while (!shutdownRequested && network_.isWebSocketConnected()) {
        const auto message = network_.receiveWebSocketMessage(500);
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

        std::string type;
        if (!getJsonStringField(*message, "type", type)) {
            std::cerr << "Received a WebSocket message without a type.\n";
            return 1;
        }
        if (type == "subscribed") {
            std::cout << *message << '\n';
            continue;
        }
        if (type == "error") {
            std::cerr << "WebSocket subscription error: "
                      << *message << '\n';
            return 1;
        }
        if (type != "orderbook_snapshot" && type != "orderbook_delta") {
            std::cout << *message << '\n';
            continue;
        }

        std::string ticker;
        if (!getJsonStringField(*message, "market_ticker", ticker)) {
            std::cerr << "Order book message has no market ticker.\n";
            return 1;
        }
        const auto market = fed_markets.find(ticker);
        if (market == fed_markets.end()) {
            std::cerr << "Received an update for unsubscribed market "
                      << ticker << ".\n";
            return 1;
        }

        std::uint64_t sequence = 0;
        if (!getJsonUnsignedField(*message, "seq", sequence)) {
            std::cerr << "Order book message has no valid sequence number.\n";
            return 1;
        }
        if (haveSequence && sequence != lastSequence + 1) {
            std::cerr << "Order book message sequence gap: expected "
                      << lastSequence + 1 << ", received " << sequence
                      << ". Restart the subscription to resynchronize.\n";
            return 1;
        }

        if (!market->second.orderBook.updateOrderBook(*message)) {
            std::cerr << "Unable to update order book for " << ticker << ".\n";
            return 1;
        }

        lastSequence = sequence;
        haveSequence = true;
        printOrderBook(
            ticker,
            market->second.orderBook.returnOrderBook()
        );
    }

    network_.closeWebSocket();
    if (shutdownRequested) {
        std::cout << "WebSocket closed.\n";
    }
    return 0;
}

int main()
{
    const auto useDemo = loadAndSaveDemoMode();
    if (!useDemo) {
        return 1;
    }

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

    TradingApp app(keyPath, apiKeyId, *useDemo);
    return app.run();
}
