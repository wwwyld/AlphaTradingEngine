#pragma once

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace execution {

// Versioned, checksummed checkpoint for the PAPER account and strategy guard state.
// This store is deliberately independent of live-exchange credentials and APIs.
struct PaperAccountCheckpoint {
    int schemaVersion = 4;
    std::string symbol = "BTCUSDT";
    double initialEquity = 10000.0;
    double cash = 10000.0;
    double equity = 10000.0;
    double margin = 0.0;
    double available = 10000.0;
    double positionQty = 0.0;
    double averagePrice = 0.0;
    double realizedPnL = 0.0;
    double unrealizedPnL = 0.0;
    double totalFees = 0.0;
    double totalFundingCashImpact = 0.0;
    std::int64_t lastProcessedFundingTimeMs = 0;
    bool protectionActive = false;
    double stopPrice = 0.0;
    double targetPrice = 0.0;
    std::int64_t lastEntrySignalTime = -1;
    std::int64_t lastMarkTime = 0;
    double lastMarkPrice = 0.0;
};

class PaperAccountStateStore {
public:
    explicit PaperAccountStateStore(std::string path)
        : path_(std::move(path)) {}

    bool save(const PaperAccountCheckpoint& state, std::string& error) const {
        if (!valid(state, error)) return false;
        const std::string payload = serialize(state);
        const auto checksum = fnv1a(payload);
        const std::filesystem::path target(path_);
        std::error_code ec;
        if (!target.parent_path().empty()) {
            std::filesystem::create_directories(target.parent_path(), ec);
            if (ec) { error = "cannot create checkpoint directory: " + ec.message(); return false; }
        }
        const std::filesystem::path temp = target.string() + ".tmp";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            if (!out) { error = "cannot open checkpoint temp file"; return false; }
            out << payload << "CHECKSUM," << std::hex << checksum << "\n";
            out.flush();
            if (!out.good()) { error = "checkpoint write/flush failed"; return false; }
        }
#ifdef _WIN32
        // Replace the destination atomically on Windows without deleting the
        // last known-good checkpoint first.
        if (!MoveFileExW(temp.c_str(), target.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            error = "atomic checkpoint replacement failed; previous state retained; win32_error=" +
                    std::to_string(GetLastError());
            return false;
        }
#else
        // POSIX rename atomically replaces an existing destination on the same filesystem.
        std::filesystem::rename(temp, target, ec);
        if (ec) {
            error = "atomic checkpoint rename failed; previous state retained: " + ec.message();
            return false;
        }
#endif
        error.clear();
        return true;
    }

    bool load(PaperAccountCheckpoint& state, std::string& error) const {
        std::ifstream in(path_, std::ios::binary);
        if (!in) { error = "checkpoint not found"; return false; }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        if (!in.good() && !in.eof()) { error = "checkpoint read failed"; return false; }
        const std::string contents = buffer.str();
        const auto marker = contents.rfind("CHECKSUM,");
        if (marker == std::string::npos || marker == 0) {
            error = "checkpoint checksum missing or truncated";
            return false;
        }
        const std::string payload = contents.substr(0, marker);
        std::string checksumText = contents.substr(marker + 9);
        while (!checksumText.empty() && (checksumText.back() == '\n' || checksumText.back() == '\r'))
            checksumText.pop_back();
        std::uint64_t stored = 0;
        std::istringstream checksumStream(checksumText);
        checksumStream >> std::hex >> stored;
        if (!checksumStream || !checksumStream.eof() || stored != fnv1a(payload)) {
            error = "checkpoint checksum mismatch";
            return false;
        }
        PaperAccountCheckpoint candidate;
        if (!parse(payload, candidate, error)) return false;
        if (!valid(candidate, error)) return false;
        state = candidate;
        error.clear();
        return true;
    }

    bool exists() const { return std::filesystem::exists(path_); }

private:
    static std::uint64_t fnv1a(const std::string& value) {
        std::uint64_t hash = 14695981039346656037ull;
        for (unsigned char c : value) { hash ^= c; hash *= 1099511628211ull; }
        return hash;
    }

    static std::string serialize(const PaperAccountCheckpoint& s) {
        std::ostringstream out;
        out << std::setprecision(17)
            << "PAPER_ACCOUNT_STATE," << s.schemaVersion << "\\n"
            << "SYMBOL," << s.symbol << "\\n";
        if (s.schemaVersion >= 3) out << "INITIAL_EQUITY," << s.initialEquity << "\\n";
        out << "ACCOUNT," << s.cash << "," << s.equity << "," << s.margin << "," << s.available << "\\n"
            << "POSITION," << s.positionQty << "," << s.averagePrice << "\\n"
            << "PNL," << s.realizedPnL << "," << s.unrealizedPnL << "," << s.totalFees << "\\n";
        if (s.schemaVersion >= 4)
            out << "FUNDING," << s.totalFundingCashImpact << "," << s.lastProcessedFundingTimeMs << "\\n";
        out << "PROTECTION," << (s.protectionActive ? 1 : 0) << "," << s.stopPrice << "," << s.targetPrice << "\\n"
            << "GUARDS," << s.lastEntrySignalTime << "," << s.lastMarkTime << "\\n"
            << "MARK," << s.lastMarkPrice << "\\n";
        return out.str();
    }

    static bool parse(const std::string& payload, PaperAccountCheckpoint& s, std::string& error) {
        std::istringstream input(payload);
        std::string line;
        int seen = 0;
        try {
            while (std::getline(input, line)) {
                std::istringstream row(line);
                std::string tag;
                std::getline(row, tag, ',');
                if (tag == "PAPER_ACCOUNT_STATE") {
                    row >> s.schemaVersion; seen |= 1;
                } else if (tag == "SYMBOL") {
                    std::getline(row, s.symbol); seen |= 2;
                } else if (tag == "INITIAL_EQUITY") {
                    row >> s.initialEquity; if (!row) throw 1; seen |= 256;
                } else if (tag == "ACCOUNT") {
                    char comma;
                    row >> s.cash >> comma >> s.equity >> comma >> s.margin >> comma >> s.available;
                    if (!row || comma != ',') throw 1; seen |= 4;
                } else if (tag == "POSITION") {
                    char comma; row >> s.positionQty >> comma >> s.averagePrice;
                    if (!row || comma != ',') throw 1; seen |= 8;
                } else if (tag == "PNL") {
                    char comma; row >> s.realizedPnL >> comma >> s.unrealizedPnL >> comma >> s.totalFees;
                    if (!row || comma != ',') throw 1; seen |= 16;
                } else if (tag == "FUNDING") {
                    char comma; row >> s.totalFundingCashImpact >> comma >> s.lastProcessedFundingTimeMs;
                    if (!row || comma != ',') throw 1; seen |= 512;
                } else if (tag == "PROTECTION") {
                    int active; char comma; row >> active >> comma >> s.stopPrice >> comma >> s.targetPrice;
                    if (!row || comma != ',' || (active != 0 && active != 1)) throw 1;
                    s.protectionActive = active != 0; seen |= 32;
                } else if (tag == "GUARDS") {
                    char comma; row >> s.lastEntrySignalTime >> comma >> s.lastMarkTime;
                    if (!row || comma != ',') throw 1; seen |= 64;
                } else if (tag == "MARK") {
                    row >> s.lastMarkPrice;
                    if (!row) throw 1; seen |= 128;
                } else {
                    error = "unknown checkpoint record";
                    return false;
                }
            }
        } catch (...) {
            error = "malformed checkpoint record";
            return false;
        }
        if (s.schemaVersion == 2 && (seen & 255) == 255 && (seen & 256) == 0) {
            // Legacy v2 checkpoints used a 100 USDT initial-equity baseline.
            s.initialEquity = 100.0;
        }
        const int required = s.schemaVersion == 2 ? 255 : (s.schemaVersion == 3 ? 511 : 1023);
        if ((seen & required) != required || (seen & ~required) != 0) {
            error = "checkpoint is missing required records"; return false;
        }
        return true;
    }

    static bool valid(const PaperAccountCheckpoint& s, std::string& error) {
        const double values[] = {s.initialEquity, s.cash, s.equity, s.margin, s.available, s.positionQty,
            s.averagePrice, s.realizedPnL, s.unrealizedPnL, s.totalFees, s.totalFundingCashImpact, s.stopPrice, s.targetPrice, s.lastMarkPrice};
        for (double value : values) {
            if (!std::isfinite(value)) { error = "checkpoint contains non-finite number"; return false; }
        }
        if ((s.schemaVersion != 2 && s.schemaVersion != 3 && s.schemaVersion != 4) || s.symbol != "BTCUSDT" ||
            s.initialEquity <= 0.0 || s.cash < 0.0 ||
            s.equity < 0.0 || s.margin < 0.0 ||
            std::abs(s.available - (s.equity - s.margin)) > 1e-6 ||
            s.averagePrice < 0.0 || s.totalFees < 0.0 || s.lastProcessedFundingTimeMs < 0 || s.lastEntrySignalTime < -1 || s.lastMarkTime < 0 ||
            (s.lastMarkTime > 0 && s.lastMarkPrice <= 0.0) ||
            (std::abs(s.positionQty) < 1e-12 && s.protectionActive) ||
            (std::abs(s.positionQty) >= 1e-12 &&
             (!s.protectionActive || s.averagePrice <= 0.0 || s.stopPrice <= 0.0 || s.targetPrice <= 0.0)) ||
            (s.positionQty > 1e-12 && !(s.stopPrice < s.averagePrice && s.targetPrice > s.averagePrice)) ||
            (s.positionQty < -1e-12 && !(s.stopPrice > s.averagePrice && s.targetPrice < s.averagePrice))) {
            error = "checkpoint violates PAPER account invariants";
            return false;
        }
        if (s.lastMarkTime > 0) {
            const double marketValue = s.positionQty * s.lastMarkPrice;
            const double expectedEquity = s.cash + marketValue;
            const double expectedMargin = std::abs(marketValue);
            const double expectedUnrealized = std::abs(s.positionQty) < 1e-12
                ? 0.0 : s.positionQty * (s.lastMarkPrice - s.averagePrice);
            const auto mismatch = [](double actual, double expected) {
                return std::abs(actual - expected) > 1e-8 * (1.0 + std::abs(expected));
            };
            const double pnlReconciledEquity =
                s.initialEquity + s.realizedPnL + s.unrealizedPnL - s.totalFees + s.totalFundingCashImpact;
            if (mismatch(s.equity, expectedEquity) ||
                mismatch(s.margin, expectedMargin) ||
                mismatch(s.unrealizedPnL, expectedUnrealized) ||
                mismatch(s.equity, pnlReconciledEquity)) {
                error = "checkpoint account values do not reconcile to its last mark";
                return false;
            }
        }
        error.clear();
        return true;
    }

    std::string path_;
};

} // namespace execution
