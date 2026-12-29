#include "order_book.hpp"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <utility>

namespace {

bool parseHundredths(const std::string& value, std::int64_t& result)
{
    const std::size_t decimal = value.find('.');
    const std::string wholeText = value.substr(0, decimal);
    if (wholeText.empty()) {
        return false;
    }

    std::int64_t whole = 0;
    for (char character : wholeText) {
        if (character < '0' || character > '9') {
            return false;
        }
        const int digit = character - '0';
        if (whole > (std::numeric_limits<std::int64_t>::max() - digit) / 10) {
            return false;
        }
        whole = whole * 10 + digit;
    }

    std::string fraction;
    if (decimal != std::string::npos) {
        fraction = value.substr(decimal + 1);
        if (fraction.empty() || value.find('.', decimal + 1) != std::string::npos) {
            return false;
        }
        for (std::size_t i = 2; i < fraction.size(); ++i) {
            if (fraction[i] != '0') {
                return false;
            }
        }
    }

    int fractionalHundredths = 0;
    for (std::size_t i = 0; i < 2; ++i) {
        fractionalHundredths *= 10;
        if (i < fraction.size()) {
            if (fraction[i] < '0' || fraction[i] > '9') {
                return false;
            }
            fractionalHundredths += fraction[i] - '0';
        }
    }

    if (whole > (std::numeric_limits<std::int64_t>::max()
                 - fractionalHundredths) / 100) {
        return false;
    }
    result = whole * 100 + fractionalHundredths;
    return true;
}

bool parseSignedHundredths(
    const std::string& value,
    std::int64_t& result
)
{
    if (value.empty()) {
        return false;
    }

    const bool negative = value.front() == '-';
    const bool hasSign = negative || value.front() == '+';
    const std::string magnitude = hasSign ? value.substr(1) : value;
    std::int64_t parsedMagnitude = 0;
    if (!parseHundredths(magnitude, parsedMagnitude)) {
        return false;
    }

    result = negative ? -parsedMagnitude : parsedMagnitude;
    return true;
}

bool parsePriceLevels(
    const json& message,
    const char* field,
    std::map<int, PriceLevel, std::greater<int>>& levels
)
{
    const auto priceLevels = message.find(field);
    if (priceLevels == message.end()) {
        return true;
    }
    if (!priceLevels->is_array()) {
        return false;
    }

    for (const auto& level : *priceLevels) {
        if (!level.is_array() || level.size() != 2
                || !level[0].is_string() || !level[1].is_string()) {
            return false;
        }

        std::int64_t priceCents = 0;
        std::int64_t quantityCenti = 0;
        if (!parseHundredths(level[0].get<std::string>(), priceCents)
                || !parseHundredths(level[1].get<std::string>(), quantityCenti)
                || priceCents > 100) {
            return false;
        }
        if (!levels.emplace(
                static_cast<int>(priceCents),
                PriceLevel{quantityCenti}
            ).second) {
            return false;
        }
    }
    return true;
}

}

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
    if (!data.is_object()) {
        std::cerr << "Order book snapshot must be a JSON object.\n";
        return false;
    }

    const auto sequenceField = data.find("seq");
    const auto messageField = data.find("msg");
    if (sequenceField == data.end()
            || (!sequenceField->is_number_unsigned()
                && !sequenceField->is_number_integer())
            || messageField == data.end()
            || !messageField->is_object()) {
        std::cerr << "Order book snapshot is missing seq or msg.\n";
        return false;
    }

    std::uint64_t sequence = 0;
    if (sequenceField->is_number_unsigned()) {
        sequence = sequenceField->get<std::uint64_t>();
    } else {
        const std::int64_t signedSequence =
            sequenceField->get<std::int64_t>();
        if (signedSequence < 0) {
            std::cerr << "Order book snapshot has a negative sequence.\n";
            return false;
        }
        sequence = static_cast<std::uint64_t>(signedSequence);
    }
    if (sequence == 0) {
        std::cerr << "Order book snapshot has an invalid sequence.\n";
        return false;
    }

    OrderBook snapshot;
    if (!parsePriceLevels(
            *messageField,
            "yes_dollars_fp",
            snapshot.yes_bids
        )
            || !parsePriceLevels(
                *messageField,
                "no_dollars_fp",
                snapshot.no_bids
            )) {
        std::cerr << "Order book snapshot contains invalid price levels.\n";
        return false;
    }

    snapshot.sequence = sequence;
    snapshot.initialized = true;
    orderbook_ = std::move(snapshot);

    return true;
}

bool OrderBookInst::handleMarketUpdate(const json& data)
{
    if (!orderbook_.initialized) {
        std::cerr << "Error: Received order book update before snapshot.\n";
        return false;
    }
    if (!data.is_object()) {
        std::cerr << "Order book delta must be a JSON object.\n";
        return false;
    }

    const auto sequenceField = data.find("seq");
    const auto messageField = data.find("msg");
    if (sequenceField == data.end()
            || (!sequenceField->is_number_unsigned()
                && !sequenceField->is_number_integer())
            || messageField == data.end()
            || !messageField->is_object()) {
        std::cerr << "Order book delta is missing seq or msg.\n";
        return false;
    }

    std::uint64_t sequence = 0;
    if (sequenceField->is_number_unsigned()) {
        sequence = sequenceField->get<std::uint64_t>();
    } else {
        const std::int64_t signedSequence =
            sequenceField->get<std::int64_t>();
        if (signedSequence < 0) {
            std::cerr << "Order book delta has a negative sequence.\n";
            return false;
        }
        sequence = static_cast<std::uint64_t>(signedSequence);
    }
    if (sequence == 0) {
        std::cerr << "Order book delta has an invalid sequence.\n";
        return false;
    }

    const auto sideField = messageField->find("side");
    const auto priceField = messageField->find("price_dollars");
    const auto deltaField = messageField->find("delta_fp");
    if (sideField == messageField->end()
            || !sideField->is_string()
            || priceField == messageField->end()
            || !priceField->is_string()
            || deltaField == messageField->end()
            || !deltaField->is_string()) {
        std::cerr << "Order book delta is missing side, price, or quantity.\n";
        return false;
    }

    const std::string side = sideField->get<std::string>();
    std::int64_t priceCents = 0;
    std::int64_t quantityDelta = 0;
    if ((side != "yes" && side != "no")
            || !parseHundredths(
                priceField->get<std::string>(),
                priceCents
            )
            || priceCents > 100
            || !parseSignedHundredths(
                deltaField->get<std::string>(),
                quantityDelta
            )) {
        std::cerr << "Order book delta contains invalid values.\n";
        return false;
    }

    auto& levels = side == "yes" ? orderbook_.yes_bids : orderbook_.no_bids;
    const int price = static_cast<int>(priceCents);
    const auto existing = levels.find(price);
    const std::int64_t currentQuantity = existing == levels.end()
        ? 0
        : existing->second.quantityCenti;

    if (quantityDelta > 0
            && currentQuantity
                > std::numeric_limits<std::int64_t>::max() - quantityDelta) {
        std::cerr << "Order book delta quantity overflow.\n";
        return false;
    }
    if (quantityDelta < 0 && currentQuantity < -quantityDelta) {
        std::cerr << "Order book delta would make a level negative.\n";
        return false;
    }

    const std::int64_t updatedQuantity = currentQuantity + quantityDelta;
    if (updatedQuantity == 0) {
        if (existing != levels.end()) {
            levels.erase(existing);
        }
    } else {
        levels[price] = PriceLevel{updatedQuantity};
    }
    orderbook_.sequence = sequence;
    return true;
}

const OrderBook& OrderBookInst::returnOrderBook() const
{
    return orderbook_;
}
