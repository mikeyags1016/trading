# trading

- Market Making Trading Strat on Kalshi

## Building

Run `make` to build the module DLLs in `dll/`, the `network_test.exe` test
program, and the `trade_app.exe` WebSocket client. Run `make trade_app` to build
only the app. The network module and test require OpenSSL and libcurl
development libraries. WebSocket support requires libcurl 7.86.0 or newer.
Override `CXX`, `CXXFLAGS`, or `NETWORK_LIBS` when needed.

The app uses demo mode by default. Set `DEMO=true` or `DEMO=false` to choose
the environment; the selected value is saved in the local, git-ignored
`config.ini` file and is used by both REST and WebSocket requests. When `DEMO`
is not set, the app reads the saved value. Production REST order requests are
blocked by the network client.

The network module keeps REST calls available for REST-only endpoints and also
supports an authenticated Kalshi WebSocket connection. After loading the
private key, call `connectWebSocket(apiKeyId)`, use `sendWebSocketMessage` to send protocol messages such as
subscriptions, and call `receiveWebSocketMessage` to read server messages.
Receiving waits indefinitely by default; pass a timeout in milliseconds, or
`0` to poll without waiting. Close the connection with `closeWebSocket`.

For example, after loading the private key:

```cpp
NetworkManager network;
if (!network.loadPrivateKey(keyPath)
        || !network.connectWebSocket(apiKeyId)) {
    return 1;
}
network.sendWebSocketMessage(
    R"({"id":1,"cmd":"subscribe","params":{"channels":["ticker"],"market_tickers":["KXFEDDECISION-28JAN-H0"]}})"
);
const auto update = network.receiveWebSocketMessage(5000);
```

Modules:
- Templates:
    -   Holding data structures for orders, market data, etc
- Network:
    - Register to a group and listen to a multicast network (address based, NASDAQ, CME) for market data via UDP
    - Kalshi uses WebSockets, so we won't need to implement multicast listening
    - `make network_test`
- Market Data Handler: 
    - Takes in data from the exchange
        - SNAPSHOT:
            - GET https://external-api.kalshi.com/trade-api/v2/markets/{ticker}GET /markets/{ticker}: Market details
            - GET https://external-api.kalshi.com/trade-api/v2/markets/{ticker}/orderbook: Orderbook depth
        - Live Updates:
            - GET https://external-api.kalshi.com/trade-api/v2/live_data/milestone/{milestone_id}: Single ticker feed
- Order book builder:
    - Keep track of orders from the exchange
    - Keep track of our orders
    - Best bid/ask price/qty
        - YES bid price: highest_ask_dollars - highest_bid_dollars (1 - highest_no_dollars)
    - Order types: YES, NO position (between $0-$1.00)
    - YES and NO bids, use 99 price level ordered map to store number of orders
    - FIFO queue per level 
    - Hash map from order IDs to orders
    - Cached best-bid/best-ask pointers
- Order execution
- Order manager
- Strategy
    - For now market making, can experiment with other strats
- Risk system:
    - Checks based on rate limits
    - Prevent orders based on PnL, exposure, position limits
- Backtesting feature:
    - Kalshi has ways of providing market data for specific markets that we can use to verify/change our strategy