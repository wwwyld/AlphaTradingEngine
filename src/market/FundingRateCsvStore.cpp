#include "market/FundingRateCsvStore.h"
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>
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
bool FundingRateCsvStore::load(const std::string& path, const std::string& symbol,
                               FundingRateSeries& output, std::string& error) {
    output = {}; error.clear();
    std::ifstream in(path);
    if (!in) { error = "cannot open funding CSV: " + path; return false; }
    std::string line;
    if (!std::getline(in, line) || line != "funding_time_ms,funding_rate,mark_price") {
        error = "invalid funding CSV header"; return false;
    }
    FundingRateSeries parsed; parsed.symbol = symbol;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::stringstream ss(line); std::string timeText, rateText, markText, extra;
        if (!std::getline(ss,timeText,',') || !std::getline(ss,rateText,',') ||
            !std::getline(ss,markText,',') || std::getline(ss,extra,',')) {
            error = "invalid funding CSV row"; return false;
        }
        char* end=nullptr; const long long time=std::strtoll(timeText.c_str(),&end,10);
        if (end==timeText.c_str() || !end || *end!='\\0') { error="invalid funding timestamp"; return false; }
        end=nullptr; const double rate=std::strtod(rateText.c_str(),&end);
        if (end==rateText.c_str() || !end || *end!='\\0' || !std::isfinite(rate)) { error="invalid funding rate"; return false; }
        end=nullptr; const double mark=std::strtod(markText.c_str(),&end);
        if (end==markText.c_str() || !end || *end!='\\0' || !std::isfinite(mark)) { error="invalid funding mark price"; return false; }
        FundingRate item{static_cast<std::int64_t>(time),rate,mark};
        if (!item.isValid() || (!parsed.rates.empty() && item.fundingTimeMs<=parsed.rates.back().fundingTimeMs)) {
            error="invalid or non-increasing funding timestamp"; return false;
        }
        parsed.rates.push_back(item);
    }
    if (!parsed.isValid()) { error="funding CSV contains no valid rows"; return false; }
    output=std::move(parsed); return true;
}
}
