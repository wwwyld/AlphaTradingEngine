#pragma once
#include "core/IMarketDataSource.h"
#include <fstream>
class CsvMarketDataSource final : public IMarketDataSource {
public:
 explicit CsvMarketDataSource(std::string filePath);
 bool start() override;
 std::optional<MarketData> next() override;
 std::string lastError() const override;
private:
 std::string filePath_;
 std::ifstream input_;
 std::string error_;
 std::size_t lineNumber_ = 0;
};
