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
# PAPER-only validation invariant: live_trade must exit before credentials,
# exchange preflight, or any order-routing path can be reached.
add_test(NAME live_trade_disabled COMMAND binance_trader --run-mode=live_trade)
set_tests_properties(live_trade_disabled PROPERTIES
  PASS_REGULAR_EXPRESSION "LIVE_TRADING_DISABLED"
)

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
  src/research/RangeMeanReversionStrategy.cpp
  src/core/Execution.cpp
)
target_include_directories(ai_foundation_tests PRIVATE include)
add_test(NAME ai_foundation_tests COMMAND ai_foundation_tests)

add_executable(account_tests
  tests/account_tests.cpp
  src/core/EventBus.cpp
  src/core/Execution.cpp
  src/research/TrendPullbackBreakoutStrategy.cpp
  src/research/RangeMeanReversionStrategy.cpp
)
target_include_directories(account_tests PRIVATE include)
add_test(NAME account_tests COMMAND account_tests)

add_executable(execution_tests tests/execution_tests.cpp)
target_include_directories(execution_tests PRIVATE include)
add_test(NAME execution_tests COMMAND execution_tests)

# WebSocket parser tests are temporarily excluded from the MVP CI gate.
# The REST-based PAPER runtime does not depend on this experimental path.

add_executable(market_regime_tests tests/market_regime_tests.cpp)
target_include_directories(market_regime_tests PRIVATE include)
add_test(NAME market_regime_tests COMMAND market_regime_tests)

add_executable(range_strategy_tests
  tests/range_strategy_tests.cpp
  src/research/RangeMeanReversionStrategy.cpp
)
target_include_directories(range_strategy_tests PRIVATE include)
add_test(NAME range_strategy_tests COMMAND range_strategy_tests)

add_executable(trend_strategy_audit_tests
  tests/trend_strategy_audit_tests.cpp
  src/research/TrendPullbackBreakoutStrategy.cpp
)
target_include_directories(trend_strategy_audit_tests PRIVATE include)
add_test(NAME trend_strategy_audit_tests COMMAND trend_strategy_audit_tests)

add_executable(strategy_handoff_integration_tests
  tests/strategy_handoff_integration_tests.cpp
  src/core/Execution.cpp
)
target_include_directories(strategy_handoff_integration_tests PRIVATE include)
add_test(NAME strategy_handoff_integration_tests COMMAND strategy_handoff_integration_tests)

add_executable(regime_portfolio_backtest_tests
  tests/regime_portfolio_backtest_tests.cpp
)
target_include_directories(regime_portfolio_backtest_tests PRIVATE include)
add_test(NAME regime_portfolio_backtest_tests COMMAND regime_portfolio_backtest_tests)

add_executable(regime_strategy_backtest_tests
  tests/regime_strategy_backtest_tests.cpp
  src/research/TrendPullbackBreakoutStrategy.cpp
  src/research/RangeMeanReversionStrategy.cpp
)
target_include_directories(regime_strategy_backtest_tests PRIVATE include)
add_test(NAME regime_strategy_backtest_tests COMMAND regime_strategy_backtest_tests)

add_executable(regime_walk_forward_tests
  tests/regime_walk_forward_tests.cpp
  src/research/TrendPullbackBreakoutStrategy.cpp
  src/research/RangeMeanReversionStrategy.cpp
)
target_include_directories(regime_walk_forward_tests PRIVATE include)
add_test(NAME regime_walk_forward_tests COMMAND regime_walk_forward_tests)

add_executable(historical_kline_downloader_tests
  tests/historical_kline_downloader_tests.cpp
)
target_include_directories(historical_kline_downloader_tests PRIVATE include)
add_test(NAME historical_kline_downloader_tests COMMAND historical_kline_downloader_tests)

add_executable(kline_csv_cache_tests
  tests/kline_csv_cache_tests.cpp
)
target_include_directories(kline_csv_cache_tests PRIVATE include)
add_test(NAME kline_csv_cache_tests COMMAND kline_csv_cache_tests)

add_executable(sentiment_index_tests tests/sentiment_index_tests.cpp)
target_include_directories(sentiment_index_tests PRIVATE include)
add_test(NAME sentiment_index_tests COMMAND sentiment_index_tests)

add_executable(dynamic_range_grid_tests tests/dynamic_range_grid_tests.cpp)
target_include_directories(dynamic_range_grid_tests PRIVATE include)
add_test(NAME dynamic_range_grid_tests COMMAND dynamic_range_grid_tests)

add_executable(shared_portfolio_risk_budget_tests
  tests/shared_portfolio_risk_budget_tests.cpp
)
target_include_directories(shared_portfolio_risk_budget_tests PRIVATE include)
add_test(NAME shared_portfolio_risk_budget_tests COMMAND shared_portfolio_risk_budget_tests)

add_executable(shared_portfolio_account_tests
  tests/shared_portfolio_account_tests.cpp
)
target_include_directories(shared_portfolio_account_tests PRIVATE include)
add_test(NAME shared_portfolio_account_tests COMMAND shared_portfolio_account_tests)

add_executable(shared_trend_grid_portfolio_execution_tests
  tests/shared_trend_grid_portfolio_execution_tests.cpp
)
target_include_directories(shared_trend_grid_portfolio_execution_tests PRIVATE include)
add_test(NAME shared_trend_grid_portfolio_execution_tests
  COMMAND shared_trend_grid_portfolio_execution_tests)

add_executable(shared_portfolio_strategy_adapter_tests
  tests/shared_portfolio_strategy_adapter_tests.cpp
)
target_include_directories(shared_portfolio_strategy_adapter_tests PRIVATE include)
add_test(NAME shared_portfolio_strategy_adapter_tests
  COMMAND shared_portfolio_strategy_adapter_tests)

add_executable(shared_trend_grid_portfolio_backtest_tests
  tests/shared_trend_grid_portfolio_backtest_tests.cpp
)
target_include_directories(shared_trend_grid_portfolio_backtest_tests PRIVATE include)
add_test(NAME shared_trend_grid_portfolio_backtest_tests
  COMMAND shared_trend_grid_portfolio_backtest_tests)

add_executable(shared_regime_grid_portfolio_backtest_tests
  tests/shared_regime_grid_portfolio_backtest_tests.cpp
  src/research/TrendPullbackBreakoutStrategy.cpp
  src/research/RangeMeanReversionStrategy.cpp
  src/research/AdaptiveMemoryTransitionModel.cpp
  src/research/RecursiveStateFeatureEncoder.cpp
)
target_include_directories(shared_regime_grid_portfolio_backtest_tests PRIVATE include)
add_test(NAME shared_regime_grid_portfolio_backtest_tests
  COMMAND shared_regime_grid_portfolio_backtest_tests)

add_executable(recursive_state_tests
  tests/recursive_state_tests.cpp
  src/research/AdaptiveMemoryTransitionModel.cpp
)
target_include_directories(recursive_state_tests PRIVATE include)
add_test(NAME recursive_state_tests COMMAND recursive_state_tests)

add_executable(recursive_feature_encoder_tests
  tests/recursive_feature_encoder_tests.cpp
  src/research/RecursiveStateFeatureEncoder.cpp
)
target_include_directories(recursive_feature_encoder_tests PRIVATE include)
add_test(NAME recursive_feature_encoder_tests COMMAND recursive_feature_encoder_tests)

add_executable(daily_candle_aggregator_tests tests/daily_candle_aggregator_tests.cpp)
target_include_directories(daily_candle_aggregator_tests PRIVATE include)
add_test(NAME daily_candle_aggregator_tests COMMAND daily_candle_aggregator_tests)

add_executable(recursive_transition_sample_builder_tests
  tests/recursive_transition_sample_builder_tests.cpp
  src/research/AdaptiveMemoryTransitionModel.cpp
  src/research/RecursiveStateFeatureEncoder.cpp
)
target_include_directories(recursive_transition_sample_builder_tests PRIVATE include)
add_test(NAME recursive_transition_sample_builder_tests
  COMMAND recursive_transition_sample_builder_tests)

# G29 PIT feature and risk-overlay contract tests.
add_executable(crowd_structure_feature_builder_tests
  tests/crowd_structure_feature_builder_tests.cpp
)
target_include_directories(crowd_structure_feature_builder_tests PRIVATE include)
add_test(NAME crowd_structure_feature_builder_tests
  COMMAND crowd_structure_feature_builder_tests)

add_executable(crowd_structure_risk_overlay_tests
  tests/crowd_structure_risk_overlay_tests.cpp
)
target_include_directories(crowd_structure_risk_overlay_tests PRIVATE include)
add_test(NAME crowd_structure_risk_overlay_tests
  COMMAND crowd_structure_risk_overlay_tests)
