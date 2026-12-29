#ifndef ORDER_BOOK_HPP
#define ORDER_BOOK_HPP

#include "../classes/templates.hpp"
#include <nlohmann/json.hpp>


using json = nlohmann::json;

class OrderBookInst {
public:
    bool updateOrderBook(const std::string& responseBody);

    const OrderBook& returnOrderBook() const;

private:
    OrderBook orderbook_;

	bool handleSnapshot(const json& data);
	bool handleMarketUpdate(const json& data);
};

#endif // ORDER_BOOK_HPP