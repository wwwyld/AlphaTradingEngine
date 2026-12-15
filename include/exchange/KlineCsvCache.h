#pragma once

#include "market/Candle.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <string>
#include <utility>

namespace exchange {

// Small deterministic CSV cache for downloaded, already-closed OHLCV candles.
// Cache files are local research artifacts; they do not contain credentials.
class KlineCsvCache {
public:
    static bool save(const std::string& path, const market::KlineSeries& series,
                     std::string* error = nullptr) {
        if (path.empty() || !series.isValid()) {
            setError(error, "invalid_cache_path_or_series");
            return false;
        }
        const std::filesystem::path destination(path);
        const std::filesystem::path temporary(path + ".tmp");
        std::error_code ec;
        std::filesystem::remove(temporary, ec);

        {
            std::ofstream output(temporary, std::ios::out | std::ios::trunc);
            if (!output) {
                setError(error, "cannot_open_temporary_cache_file");
                return false;
            }
            output << "ALPHA_KLINES_V1\n" << series.symbol << "," << series.interval << "\n";
            output << std::setprecision(17);
            for (const auto& candle : series.candles) {
                output << candle.openTimeMs << ',' << candle.closeTimeMs << ','
                       << candle.open << ',' << candle.high << ',' << candle.low << ','
                       << candle.close << ',' << candle.volume << '\n';
            }
            output.flush();
            if (!output.good()) {
                output.close();
                std::filesystem::remove(temporary, ec);
                setError(error, "failed_writing_cache_file");
                return false;
            }
        }

        std::filesystem::rename(temporary, destination, ec);
        if (ec) {
            // Windows does not replace an existing destination on rename.
            std::error_code removeError;
            std::filesystem::remove(destination, removeError);
            ec.clear();
            std::filesystem::rename(temporary, destination, ec);
        }
        if (ec) {
            std::filesystem::remove(temporary, ec);
            setError(error, "failed_committing_cache_file");
            return false;
        }
        if (error) error->clear();
        return true;
    }

    static bool load(const std::string& path, market::KlineSeries& series,
                     std::string* error = nullptr) {
        if (path.empty()) {
            setError(error, "empty_cache_path");
            return false;
        }
        std::ifstream input(path);
        if (!input) {
            setError(error, "cannot_open_cache_file");
            return false;
        }
        std::string line;
        if (!std::getline(input, line)) {
            setError(error, "unsupported_cache_format");
            return false;
        }
        stripCarriageReturn(line);
        if (line != "ALPHA_KLINES_V1") {
            setError(error, "unsupported_cache_format");
            return false;
        }
        if (!std::getline(input, line)) {
            setError(error, "missing_cache_metadata");
            return false;
        }
        stripCarriageReturn(line);
        const auto comma = line.find(',');
        if (comma == std::string::npos || comma == 0 || comma + 1 >= line.size() ||
            line.find(',', comma + 1) != std::string::npos) {
            setError(error, "invalid_cache_metadata");
            return false;
        }

        market::KlineSeries parsed;
        parsed.symbol = line.substr(0, comma);
        parsed.interval = line.substr(comma + 1);
        while (std::getline(input, line)) {
            stripCarriageReturn(line);
            if (line.empty()) continue;
            market::Candle candle;
            std::size_t begin = 0;
            std::string fields[7];
            for (int i = 0; i < 7; ++i) {
                const auto end = line.find(',', begin);
                if (i < 6 && end == std::string::npos) {
                    setError(error, "malformed_cache_row");
                    return false;
                }
                if (i == 6 && end != std::string::npos) {
                    setError(error, "malformed_cache_row");
                    return false;
                }
                fields[i] = line.substr(begin, end == std::string::npos
                    ? std::string::npos : end - begin);
                begin = end == std::string::npos ? line.size() : end + 1;
            }
            if (!parseInteger(fields[0], candle.openTimeMs) ||
                !parseInteger(fields[1], candle.closeTimeMs) ||
                !parseNumber(fields[2], candle.open) ||
                !parseNumber(fields[3], candle.high) ||
                !parseNumber(fields[4], candle.low) ||
                !parseNumber(fields[5], candle.close) ||
                !parseNumber(fields[6], candle.volume)) {
                setError(error, "invalid_numeric_cache_field");
                return false;
            }
            parsed.candles.push_back(candle);
        }
        if (!input.eof() || !parsed.isValid()) {
            setError(error, "cache_series_failed_validation");
            return false;
        }
        series = std::move(parsed);
        if (error) error->clear();
        return true;
    }

private:
    // Python's csv.writer emits CRLF by default. std::getline removes only LF,
    // so normalize the remaining CR before parsing the final numeric field.
    static void stripCarriageReturn(std::string& value) {
        if (!value.empty() && value.back() == '\\r') value.pop_back();
    }
    static void setError(std::string* error, const char* value) {
        if (error) *error = value;
    }
    static bool parseInteger(const std::string& value, std::int64_t& out) {
        try {
            std::size_t used = 0;
            const auto parsed = std::stoll(value, &used);
            if (used != value.size()) return false;
            out = parsed;
            return true;
        } catch (...) { return false; }
    }
    static bool parseNumber(const std::string& value, double& out) {
        try {
            std::size_t used = 0;
            const auto parsed = std::stod(value, &used);
            if (used != value.size() || !std::isfinite(parsed)) return false;
            out = parsed;
            return true;
        } catch (...) { return false; }
    }
};

} // namespace exchange
