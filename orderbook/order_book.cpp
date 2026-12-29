#include "order_book.hpp"

#include <cctype>
#include <cstdint>
#include <iostream>
#include <limits>
#include <regex>
#include <string>
#include <utility>

bool OrderBookInst::updateOrderBook(const std::string& message)
{
    json data = json::parse(message);

    std::string type = data.at("type").get<std::string>();

    if (type == "orderbook_snapshot") {
        return handleSnapshot(data);
    } else if (type == "orderbook_delta") {
        return handleMarketUpdate(data);
    }

    return false;
}

bool OrderBookInst::handleSnapshot(const json& data)
{
    // Should replace whole orderbook
    orderbook_.yes_bids.clear();
    orderbook_.no_bids.clear(); 

    orderbook_.sequence = data.at("seq").get<std::uint64_t>();
    orderbook_.initialized = true;

    orderbook_.yes_bids = data.at("yes_dollars_fp").get<std::map<int, PriceLevel, std::greater<int>>>();
    orderbook_.no_bids = data.at("no_dollars_fp").get<std::map<int, PriceLevel, std::greater<int>>>();

    return true;
}

bool OrderBookInst::handleMarketUpdate(const json& data)
{
    return true;
}

const OrderBook& OrderBookInst::returnOrderBook() const
{
    return orderbook_;
}
