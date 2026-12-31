CXX ?= g++
CXXFLAGS ?= -std=c++20 -Wall -Wextra -pedantic
#DLL_LDFLAGS ?= -shared -Wl,--export-dynamic
#NETWORK_LIBS ?= -lcrypto -lcurl -lws2_32

ifeq ($(OS),Windows_NT)
	DLL_LDFLAGS ?= -shared -Wl,--export-all-symbols
	NETWORK_LIBS ?= -lcrypto -lcurl -lws2_32
	APP_LDFLAGS ?=
else
	DLL_LDFLAGS ?= -shared -fPIC
	NETWORK_LIBS ?= -lcrypto -lcurl
	APP_LDFLAGS ?= -rdynamic
endif

DLL_DIR := dll
DLLS := \
	$(DLL_DIR)/classes.dll \
	$(DLL_DIR)/mcast.dll \
	$(DLL_DIR)/orderbook.dll \
	$(DLL_DIR)/risk_system.dll \
	$(DLL_DIR)/strategy.dll

.PHONY: all dlls clean network_test trade_app

all: dlls network_test trade_app

dlls: $(DLLS)

$(DLL_DIR):
	mkdir $(DLL_DIR)

$(DLL_DIR)/classes.dll: classes/templates.cpp classes/templates.hpp | $(DLL_DIR)
	$(CXX) $(CXXFLAGS) $(DLL_LDFLAGS) -o $@ classes/templates.cpp

$(DLL_DIR)/mcast.dll: mcast/network.cpp mcast/network.hpp | $(DLL_DIR)
	$(CXX) $(CXXFLAGS) $(DLL_LDFLAGS) -o $@ mcast/network.cpp $(NETWORK_LIBS)

$(DLL_DIR)/orderbook.dll: orderbook/order_book.cpp orderbook/order_book.hpp classes/templates.cpp classes/templates.hpp | $(DLL_DIR)
	$(CXX) $(CXXFLAGS) $(DLL_LDFLAGS) -o $@ orderbook/order_book.cpp classes/templates.cpp

$(DLL_DIR)/risk_system.dll: risk_system/risk_system.cpp risk_system/risk_system.hpp classes/templates.cpp classes/templates.hpp | $(DLL_DIR)
	$(CXX) $(CXXFLAGS) $(DLL_LDFLAGS) -o $@ risk_system/risk_system.cpp classes/templates.cpp

$(DLL_DIR)/strategy.dll: strategy/strategy.cpp strategy/strategy.hpp classes/templates.cpp classes/templates.hpp | $(DLL_DIR)
	$(CXX) $(CXXFLAGS) $(DLL_LDFLAGS) -o $@ strategy/strategy.cpp classes/templates.cpp

network_test: network_test.exe

network_test.exe: mcast/network.cpp mcast/network.hpp test/test.cpp
	$(CXX) $(CXXFLAGS) $(APP_LDFLAGS) -o $@ mcast/network.cpp test/test.cpp $(NETWORK_LIBS)

trade_app: trade_app.exe

trade_app.exe: main/main.cpp main/main.hpp mcast/network.cpp mcast/network.hpp orderbook/order_book.cpp orderbook/order_book.hpp classes/templates.hpp
	$(CXX) $(CXXFLAGS) $(APP_LDFLAGS) -o $@ main/main.cpp orderbook/order_book.cpp mcast/network.cpp $(NETWORK_LIBS)

clean:
	$(RM) $(DLLS) network_test network_test.exe trade_app.exe
