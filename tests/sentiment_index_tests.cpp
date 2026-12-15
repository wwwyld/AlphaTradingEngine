#include "market/SentimentIndex.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

int main() {
    using namespace market;
    assert(std::abs(SentimentIndex::percentile(2.0, {1.0, 2.0, 3.0}) - 50.0) < 1e-12);
    assert(std::abs(SentimentIndex::percentile(3.0, {1.0, 2.0, 3.0}) - 83.3333333333) < 1e-8);

    SentimentIndex index({90, 365});
    std::vector<SentimentFactors> rows;
    for (int i = 0; i < 92; ++i) {
        SentimentFactors x;
        x.observedAtMs = 1700000000000LL + static_cast<long long>(i) * 86400000LL;
        x.momentum30d = i * 0.001;
        x.momentum90d = i * 0.002;
        x.drawdown30d = 0.20 - i * 0.001;
        x.downsideVol30d = 0.03 - i * 0.0001;
        x.takerBuyRatio = 0.45 + i * 0.001;
        x.fundingRate = -0.001 + i * 0.00001;
        rows.push_back(x);
    }
    assert(!index.calculate(rows, 89).available);
    const auto first = index.calculate(rows, 90);
    assert(first.available && first.observedAtMs == rows[90].observedAtMs);
    assert(first.value >= 0.0 && first.value <= 100.0);
    const auto second = index.calculate(rows, 91);
    assert(second.available);

    auto invalid = rows;
    invalid[91].takerBuyRatio = 1.1;
    assert(!index.calculate(invalid, 91).available);

    // Future rows must not affect an earlier observation.
    auto withFuture = rows;
    SentimentFactors future = rows.back();
    future.observedAtMs += 86400000LL;
    future.momentum30d = 1000.0;
    withFuture.push_back(future);
    const auto unchanged = index.calculate(withFuture, 91);
    assert(std::abs(unchanged.value - second.value) < 1e-12);

    // Missing history and invalid configuration fail closed.
    SentimentIndex tooShort({100, 365});
    assert(!tooShort.calculate(rows, 91).available);
    SentimentIndex badConfig({365, 90});
    assert(!badConfig.calculate(rows, 91).available);

    std::cout << "sentiment_index_tests: PASS\n";
    return 0;
}
