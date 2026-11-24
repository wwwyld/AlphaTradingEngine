#include "market/FundingRateCsvStore.h"
#include <fstream>
#include <iomanip>
namespace market {
bool FundingRateCsvStore::save(const std::string& path, const FundingRateSeries& series, std::string& error) {
    error.clear();
    if (path.empty() || !series.isValid()) { error = "invalid path or funding-rate series"; return false; }
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out) { error = "cannot open funding CSV: " + path; return false; }
    out << "funding_time_ms,funding_rate,mark_price\n" << std::setprecision(17);
    for (const auto& r : series.rates) out << r.fundingTimeMs << ',' << r.fundingRate << ',' << r.markPrice << '\n';
    if (!out.good()) { error = "failed writing funding CSV"; return false; }
    return true;
}
}
