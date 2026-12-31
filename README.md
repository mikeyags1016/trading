# trading

- Market Making Trading Strat on Kalshi

## Building

Run `make` to build the module DLLs in `dll/`, the `network_test.exe` test
program, and the `trade_app.exe` WebSocket client. Run `make trade_app` to build
only the app. The network module and test require OpenSSL and libcurl
development libraries. WebSocket support requires libcurl 7.86.0 or newer.
Override `CXX`, `CXXFLAGS`, or `NETWORK_LIBS` when needed.

## Setup and run

The current `trade_app.exe` is a Kalshi market-data monitor: it finds open
`KXFEDDECISION` markets, subscribes to their order-book WebSocket updates,
maintains the books, and prints each book when it changes. It does not place
orders.

### 1. Install build dependencies

On Windows, install MSYS2 and open an **MSYS2 UCRT64** terminal. Install the
compiler, Make, OpenSSL, and libcurl packages:

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-make \
  mingw-w64-ucrt-x86_64-openssl mingw-w64-ucrt-x86_64-curl make
```

### 2. Create API credentials

Create a Kalshi API key and keep its matching private-key PEM file on your
computer. The current network code supports Ed25519 keys. Demo and production
use separate API key IDs and private keys; never share or commit the private
key.

### 3. Build the app

From the project directory in the UCRT64 terminal:

```sh
cd /c/Users/your-name/Documents/Projects/trade
make trade_app
```

### 4. Configure the environment and run

Set the API key ID and the path to its matching private-key file in the same
terminal session. Start in demo mode first:

```sh
export DEMO=true
export KALSHI_API_KEY_ID="your-demo-api-key-id"
export KALSHI_PRIVATE_KEY_PATH="/c/Users/your-name/path/to/demo-private-key.pem"
./trade_app.exe
```

The app writes the selected `DEMO` value to the local, git-ignored
`config.ini` in the current working directory. Run it from the project
directory so it uses the expected config. If `DEMO` is not set on a later run,
it uses the saved value. Press Ctrl+C to stop the live feed.

To select production, explicitly set `DEMO=false` and use the matching
production API key ID and private key:

```sh
export DEMO=false
export KALSHI_API_KEY_ID="your-production-api-key-id"
export KALSHI_PRIVATE_KEY_PATH="/c/Users/your-name/path/to/production-private-key.pem"
./trade_app.exe
```

This setting is saved as well. Production REST order requests are blocked by
the network client; the app currently only monitors market data.

The network module keeps REST calls available for REST-only endpoints and also
supports an authenticated Kalshi WebSocket connection. After loading the
private key, call `connectWebSocket(apiKeyId)`, use `sendWebSocketMessage` to
send protocol messages such as subscriptions, and call
`receiveWebSocketMessage` to read server messages. Receiving waits indefinitely
by default; pass a timeout in milliseconds, or `0` to poll without waiting.
Close the connection with `closeWebSocket`.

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