#include "core/CsvMarketDataSource.h"
#include <cmath>
#include <sstream>
#include <vector>
namespace {
std::vector<std::string> splitRow(const std::string& line) {
 std::vector<std::string> fields; std::stringstream ss(line); std::string field;
 while (std::getline(ss, field, ',')) fields.push_back(field);
 return fields;
}
}
CsvMarketDataSource::CsvMarketDataSource(std::string path) : filePath_(std::move(path)) {}
bool CsvMarketDataSource::start() {
 input_.close(); input_.clear(); input_.open(filePath_); lineNumber_ = 0; error_.clear();
 if (!input_.is_open()) { error_ = "cannot_open_market_data_file:" + filePath_; return false; }
 return true;
}
std::optional<MarketData> CsvMarketDataSource::next() {
 std::string line;
 while (std::getline(input_, line)) {
  ++lineNumber_;
  if (line.empty() || line[0] == '#') continue;
  if (lineNumber_ == 1 && line.rfind("symbol,", 0) == 0) continue;
  const auto f = splitRow(line);
  if (f.size() != 4) { error_ = "invalid_csv_column_count_at_line:" + std::to_string(lineNumber_); return std::nullopt; }
  try {
   MarketData tick; tick.symbol=f[0]; tick.markPrice=std::stod(f[1]); tick.fundingRate=std::stod(f[2]); tick.timestamp=f[3];
   if (tick.symbol.empty() || !std::isfinite(tick.markPrice) || tick.markPrice<=0.0 ||
       !std::isfinite(tick.fundingRate) || tick.timestamp.empty()) {
    error_="invalid_market_data_value_at_line:"+std::to_string(lineNumber_); return std::nullopt;
   }
   return tick;
  } catch (const std::exception&) {
   error_="invalid_numeric_market_data_at_line:"+std::to_string(lineNumber_); return std::nullopt;
  }
 }
 return std::nullopt;
}
std::string CsvMarketDataSource::lastError() const { return error_; }
