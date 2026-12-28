#ifndef TEMPLATES_HPP
#define TEMPLATES_HPP

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>

struct MarketData {
    std::string ticker;
    std::string event_ticker;

    std::string title;
    std::string subtitle;

    std::string status;
    std::string close_time;

    int volume_24h = 0;
};

struct PriceLevel {
    std::int64_t quantityCenti = 0;
};

struct OrderBook {
    std::map<int, PriceLevel, std::greater<int>> yes_bids;
    std::map<int, PriceLevel, std::greater<int>> no_bids;

    std::uint64_t sequence = 0;
    bool initialized = false;
};

#endif // TEMPLATES_HPP