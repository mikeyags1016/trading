#ifndef ORDER_BOOK_HPP
#define ORDER_BOOK_HPP

#include "../classes/templates.hpp"

class OrderBookInst {
public:
    bool updateOrderBook(const std::string& message);

    const OrderBook& returnOrderBook() const;

private:
    OrderBook orderbook_;
};

#endif // ORDER_BOOK_HPP