#ifndef TRADE_MAIN_HPP
#define TRADE_MAIN_HPP

#include "../mcast/network.hpp"
#include "../classes/templates.hpp"
#include "../orderbook/order_book.hpp"

#include <string>
#include <unordered_map>

struct Market {
    MarketData data;
    OrderBookInst orderBook;
};

class TradingApp {
public:
    TradingApp(std::string keyPath, std::string apiKeyId, bool useDemo);

    int run();

private:
    NetworkManager network_;

    std::string keyPath_;
    std::string apiKeyId_;
    bool useDemo_;

    std::unordered_map<std::string, Market> fed_markets;
};

#endif // TRADE_MAIN_HPP
