#include "research/G40CrossMarginOfflineRunner.h"

#include <cmath>
#include <iostream>

namespace {
market::Candle candle(std::int64_t t, double o, double h, double l, double c) {
    return {t, t + 59999, o, h, l, c, 1.0};
}
bool near(double a, double b, double eps = 1e-6) {
    return std::abs(a - b) <= eps;
}
}

int main() {
    using namespace research;
    market::KlineSeries trades{"BTCUSDT", "1m", {
        candle(0, 100000.0, 101000.0, 99000.0, 100000.0),
        candle(60000, 100000.0, 102000.0, 99000.0, 101000.0),
        candle(120000, 101000.0, 102000.0, 99000.0, 100000.0)
    }};
    market::KlineSeries marks = trades;
    G40CrossMarginConfig cfg;
    cfg.brackets = {{0.0, 500000.0, 0.004, 0.0},
                    {500000.0, 5000000.0, 0.005, 500.0},
                    {5000000.0, 0.0, 0.01, 25500.0}};
    SharedPortfolioEntryOrder order;
    order.orderId = 1;
    order.activationBar = 0;
    order.sleeve = SharedPortfolioSleeve::Trend;
    order.side = SharedPortfolioSide::Short;
    order.kind = SharedPortfolioOrderKind::MarketAtOpen;
    order.requestedQuantity = 1.0;
    order.stopPrice = 150000.0;
    order.targetPrice = 50000.0;
    std::vector<SharedPortfolioRegimePoint> regimes{{0, market::Regime::Downtrend}};
    std::vector<SharedPortfolioFundingPoint> funding{{60000, 100000.0, 0.001}};

    G40CrossMarginShortExecution engine;
    const auto result = engine.run(trades, marks, {order}, regimes, funding, cfg);
    if (!result.valid || result.acceptedEntries != 1 || result.trades.size() != 1 ||
        result.trades[0].exitReason != "end_of_data" ||
        !(result.trades[0].funding > 0.0) ||
        !near(result.trades[0].actualGrossLeverage, 5.0, 1e-4)) {
        std::cerr << "G40 short execution or funding settlement failed: "
                  << result.error << "\n";
        return 1;
    }

    auto liquidationTrades = trades;
    liquidationTrades.candles[1].high = 130000.0;
    auto liquidationMarks = marks;
    liquidationMarks.candles[1].high = 130000.0;
    order.stopPrice = 110000.0;
    const auto liquidated = engine.run(
        liquidationTrades, liquidationMarks, {order}, regimes, {}, cfg);
    if (!liquidated.valid || liquidated.liquidationCount != 1 ||
        liquidated.trades.size() != 1 ||
        liquidated.trades[0].exitReason != "cross_margin_liquidation") {
        std::cerr << "mark-price liquidation must precede the stop: "
                  << liquidated.error << "\n";
        return 2;
    }

    auto gapTrades = trades;
    auto gapMarks = marks;
    gapMarks.candles[0].open = 150000.0;
    gapMarks.candles[0].high = 151000.0;
    gapMarks.candles[0].low = 149000.0;
    gapMarks.candles[0].close = 150000.0;
    const auto bankrupt = engine.run(gapTrades, gapMarks, {order}, regimes, {}, cfg);
    if (!bankrupt.valid || !bankrupt.bankrupt ||
        bankrupt.liquidationCount != 1 ||
        !(bankrupt.bankruptcyDeficit > 0.0) ||
        !near(bankrupt.finalWalletBalance, 0.0)) {
        std::cerr << "gap-through liquidation must report account bankruptcy: "
                  << bankrupt.error << "\n";
        return 5;
    }

    auto datedTrades = trades;
    auto datedMarks = marks;
    for (auto& bar : datedTrades.candles) {
        bar.openTimeMs += 60000;
        bar.closeTimeMs += 60000;
    }
    for (auto& bar : datedMarks.candles) {
        bar.openTimeMs += 60000;
        bar.closeTimeMs += 60000;
    }
    auto laterTiers = cfg.brackets;
    laterTiers[0].maintenanceMarginRate = 0.0045;
    G40CrossMarginConfig datedConfig = cfg;
    datedConfig.brackets.clear();
    datedConfig.tierSchedules = {
        {60000, 0.0, false, cfg.brackets},
        {120000, 0.001, true, laterTiers}
    };
    const auto dated = engine.run(
        datedTrades, datedMarks, {order}, regimes, {}, datedConfig);
    if (!dated.valid || dated.acceptedEntries != 1 ||
        dated.trades.size() != 1 || dated.minutes.size() != 3 ||
        !(dated.minutes[0].liquidationPrice > dated.minutes[1].liquidationPrice)) {
        std::cerr << "effective-dated margin tiers must replay across schedule changes: "
                  << dated.error << "\n";
        return 6;
    }

    const std::vector<std::int64_t> oneMissingMarkMinute{60000};
    const auto flatGap = engine.run(
        trades, marks, {}, regimes, {}, cfg, oneMissingMarkMinute);
    if (!flatGap.valid || flatGap.minutes.size() != 3 ||
        flatGap.minutes[1].markPriceAvailable ||
        !near(flatGap.minutes[1].markPrice, 0.0)) {
        std::cerr << "unavailable mark minutes are allowed only while flat\\n";
        return 7;
    }
    const auto exposedGap = engine.run(
        trades, marks, {order}, regimes, {}, cfg, oneMissingMarkMinute);
    if (exposedGap.valid ||
        exposedGap.error.find("g40_missing_mark_price_while_position_open_at_") != 0) {
        std::cerr << "G40 must refuse an open position across unavailable mark data\\n";
        return 8;
    }
    auto gapEntryOrder = order;
    gapEntryOrder.activationBar = 1;
    const auto entryGap = engine.run(
        trades, marks, {gapEntryOrder}, regimes, {}, cfg, oneMissingMarkMinute);
    if (entryGap.valid ||
        entryGap.error.find("g40_entry_on_unavailable_mark_price_minute_at_") != 0) {
        std::cerr << "G40 must refuse entries on unavailable mark minutes\\n";
        return 9;
    }

    G40CrossMarginConfig riskCappedConfig = cfg;
    riskCappedConfig.maxStopRiskFraction = 0.01;
    const auto riskCapped = engine.run(
        trades, marks, {order}, regimes, {}, riskCappedConfig);
    if (!riskCapped.valid || riskCapped.trades.size() != 1 ||
        riskCapped.trades[0].stopRiskUsdt > 100.0 + 1e-6 ||
        !(riskCapped.trades[0].actualGrossLeverage < 5.0)) {
        std::cerr << "G40 stop-risk cap must limit stop exposure while retaining 5x as a ceiling\\n";
        return 10;
    }
    G40CrossMarginConfig invalidRiskCap = cfg;
    invalidRiskCap.maxStopRiskFraction = 1.01;
    if (engine.run(trades, marks, {order}, regimes, {}, invalidRiskCap).valid) {
        std::cerr << "G40 must reject stop-risk caps above 100%\\n";
        return 11;
    }

    auto misalignedMarks = marks;
    misalignedMarks.candles[1].openTimeMs += 1;
    if (engine.run(trades, misalignedMarks, {order}, regimes, {}, cfg).valid) {
        std::cerr << "mark/trade candle misalignment must fail closed\n";
        return 3;
    }

    auto longOrder = order;
    longOrder.side = SharedPortfolioSide::Long;
    if (engine.run(trades, marks, {longOrder}, regimes, {}, cfg).valid) {
        std::cerr << "G40 must reject non-short orders\n";
        return 4;
    }

    std::cout << "G40 cross-margin short execution tests passed\n";
    return 0;
}
