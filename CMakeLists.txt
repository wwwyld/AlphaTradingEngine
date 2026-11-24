cmake_minimum_required(VERSION 3.16)
project(BinanceTrader)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "src/*.cpp")

add_executable(binance_trader app/main.cpp ${SOURCES})
target_include_directories(binance_trader PRIVATE include)
target_link_libraries(binance_trader
  PRIVATE
    CURL::libcurl
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads
)

enable_testing()
add_executable(core_tests
  tests/core_tests.cpp
  src/core/Execution.cpp
  src/core/RiskManager.cpp
  src/core/RiskConfigLoader.cpp
  src/strategies/FundingRateStrategy.cpp
  src/core/ReplayGuard.cpp
  src/exchange/FuturesAPI.cpp
  src/exchange/BinanceUserStream.cpp
  src/exchange/WebSocketConnector.cpp
  src/utils/HttpClient.cpp
  src/utils/Signer.cpp
)
target_include_directories(core_tests PRIVATE include)
target_link_libraries(core_tests PRIVATE CURL::libcurl OpenSSL::Crypto Threads::Threads)
add_test(NAME core_tests COMMAND core_tests)

add_executable(ai_foundation_tests
  tests/ai_foundation_tests.cpp
  src/organization/AgentManager.cpp
  src/organization/TaskScheduler.cpp
)
target_include_directories(ai_foundation_tests PRIVATE include)
target_link_libraries(ai_foundation_tests PRIVATE Threads::Threads)
add_test(NAME ai_foundation_tests COMMAND ai_foundation_tests)

add_executable(account_tests
  tests/account_tests.cpp
  src/core/EventBus.cpp
)
target_include_directories(account_tests PRIVATE include)
target_link_libraries(account_tests PRIVATE Threads::Threads)
add_test(NAME account_tests COMMAND account_tests)

add_executable(execution_tests tests/execution_tests.cpp)
target_include_directories(execution_tests PRIVATE include)
add_test(NAME execution_tests COMMAND execution_tests)

add_executable(market_data_tests
  tests/market_data_tests.cpp
  src/market/BinanceKlineClient.cpp
  src/market/CandleCsvStore.cpp
  src/utils/HttpClient.cpp
)
target_include_directories(market_data_tests PRIVATE include)
target_link_libraries(market_data_tests PRIVATE CURL::libcurl Threads::Threads)
add_test(NAME market_data_tests COMMAND market_data_tests)

add_executable(funding_rate_tests
  tests/funding_rate_tests.cpp
  src/market/BinanceFundingRateClient.cpp
  src/market/FundingRateCsvStore.cpp
  src/utils/HttpClient.cpp
)
target_include_directories(funding_rate_tests PRIVATE include)
target_link_libraries(funding_rate_tests PRIVATE CURL::libcurl Threads::Threads)
add_test(NAME funding_rate_tests COMMAND funding_rate_tests)

add_executable(portfolio_backtest_tests
  tests/portfolio_backtest_tests.cpp
  src/research/PortfolioBacktestEngine.cpp
  src/market/BinanceKlineClient.cpp
  src/market/BinanceFundingRateClient.cpp
  src/utils/HttpClient.cpp
)
target_include_directories(portfolio_backtest_tests PRIVATE include)
target_link_libraries(portfolio_backtest_tests PRIVATE CURL::libcurl Threads::Threads)
add_test(NAME portfolio_backtest_tests COMMAND portfolio_backtest_tests)

add_executable(trend_strategy_tests
  tests/trend_strategy_tests.cpp
  src/research/TrendPullbackBreakoutStrategy.cpp
  src/market/BinanceKlineClient.cpp
  src/utils/HttpClient.cpp
)
target_include_directories(trend_strategy_tests PRIVATE include)
target_link_libraries(trend_strategy_tests PRIVATE CURL::libcurl Threads::Threads)
add_test(NAME trend_strategy_tests COMMAND trend_strategy_tests)

add_executable(walk_forward_trainer_tests
  tests/walk_forward_trainer_tests.cpp
  src/research/WalkForwardTrainer.cpp
  src/research/PortfolioBacktestEngine.cpp
  src/research/TrendPullbackBreakoutStrategy.cpp
  src/market/BinanceKlineClient.cpp
  src/market/BinanceFundingRateClient.cpp
  src/utils/HttpClient.cpp
)
target_include_directories(walk_forward_trainer_tests PRIVATE include)
target_link_libraries(walk_forward_trainer_tests PRIVATE CURL::libcurl Threads::Threads)
add_test(NAME walk_forward_trainer_tests COMMAND walk_forward_trainer_tests)
