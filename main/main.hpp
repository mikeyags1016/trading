#ifndef TRADE_MAIN_HPP
#define TRADE_MAIN_HPP

#include "../mcast/network.hpp"

#include <string>

class TradingApp {
public:
    TradingApp(std::string keyPath, std::string apiKeyId);

    int run();

private:
    NetworkManager network_;
    std::string keyPath_;
    std::string apiKeyId_;
};

#endif // TRADE_MAIN_HPP
