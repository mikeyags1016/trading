#include "order_book.hpp"

#include <cctype>
#include <cstdint>
#include <iostream>
#include <limits>
#include <regex>
#include <string>

bool OrderBookInst::updateOrderBook(const std::string& message)
{
    return true;
}

const OrderBook& OrderBookInst::returnOrderBook() const
{
    return orderbook_;
}