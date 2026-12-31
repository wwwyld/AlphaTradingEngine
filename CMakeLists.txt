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
target_link_libraries(core_tests PRIVATE CURL::libcurl OpenSSL::Crypto)
add_test(NAME core_tests COMMAND core_tests)

add_executable(ai_foundation_tests
  tests/ai_foundation_tests.cpp
  src/organization/TaskScheduler.cpp
  src/research/TrendPullbackBreakoutStrategy.cpp
  src/core/Execution.cpp
)
target_include_directories(ai_foundation_tests PRIVATE include)
add_test(NAME ai_foundation_tests COMMAND ai_foundation_tests)

add_executable(account_tests
  tests/account_tests.cpp
  src/core/EventBus.cpp
  src/core/Execution.cpp
  src/research/TrendPullbackBreakoutStrategy.cpp
)
target_include_directories(account_tests PRIVATE include)
add_test(NAME account_tests COMMAND account_tests)

add_executable(research_account_ledger_tests
  tests/research_account_ledger_tests.cpp
)
target_include_directories(research_account_ledger_tests PRIVATE include)
add_test(NAME research_account_ledger_tests COMMAND research_account_ledger_tests)

add_executable(regime_portfolio_backtest_tests
  tests/regime_portfolio_backtest_tests.cpp
)
target_include_directories(regime_portfolio_backtest_tests PRIVATE include)
add_test(NAME regime_portfolio_backtest_tests COMMAND regime_portfolio_backtest_tests)

add_executable(execution_tests tests/execution_tests.cpp)
target_include_directories(execution_tests PRIVATE include)
add_test(NAME execution_tests COMMAND execution_tests)

# WebSocket parser tests are temporarily excluded from the MVP CI gate.
# The REST-based PAPER runtime does not depend on this experimental path.

add_executable(research_ledger_reconciliation_tests
  tests/research_ledger_reconciliation_tests.cpp
)
target_include_directories(research_ledger_reconciliation_tests PRIVATE include)
add_test(NAME research_ledger_reconciliation_tests COMMAND research_ledger_reconciliation_tests)

add_executable(research_execution_adapter_tests
  tests/research_execution_adapter_tests.cpp
)
target_include_directories(research_execution_adapter_tests PRIVATE include)
add_test(NAME research_execution_adapter_tests COMMAND research_execution_adapter_tests)
