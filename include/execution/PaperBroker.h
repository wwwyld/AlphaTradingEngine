#pragma once

#include "account/AccountManager.h"
#include "account/FillEvent.h"
#include "core/Execution.h"

#include <cmath>
#include <string>

namespace execution {

struct PaperExecutionConfig {
    double takerFeeRate = 0.0005;
    double slippageBps = 2.0;
};

struct PaperExecutionResult {
    bool approved = false;
    long long orderId = 0;
    double fillPrice = 0.0;
    double fee = 0.0;
    std::string reason;
};

class PaperBroker {
public:
    PaperExecutionResult execute(Execution& execution,
                                 account::AccountManager& account,
                                 const Signal& signal,
                                 double referencePrice,
                                 const std::string& timestamp,
                                 const PaperExecutionConfig& config = {}) const {
        PaperExecutionResult result;
        if (signal.symbol.empty() ||
            (signal.action != SignalAction::BUY && signal.action != SignalAction::SELL) ||
            !std::isfinite(signal.qty) || signal.qty <= 0.0 ||
            !std::isfinite(referencePrice) || referencePrice <= 0.0 ||
            !std::isfinite(config.takerFeeRate) || config.takerFeeRate < 0.0 ||
            config.takerFeeRate > 0.1 ||
            !std::isfinite(config.slippageBps) || config.slippageBps < 0.0 ||
            config.slippageBps >= 10000.0) {
            result.reason = "invalid paper order or execution configuration";
            return result;
        }

        if (!execution.openOrders().empty()) {
            result.reason = "paper execution has an unresolved open order";
            return result;
        }

        const double side = signal.action == SignalAction::BUY ? 1.0 : -1.0;
        const double slippage = config.slippageBps / 10000.0;
        const double fillPrice = referencePrice * (side > 0.0 ? 1.0 + slippage : 1.0 - slippage);
        const double fee = signal.qty * fillPrice * config.takerFeeRate;
        const auto* current = account.positions().get(signal.symbol);
        const double currentQty = current == nullptr ? 0.0 : current->quantity;
        const double nextMargin = std::abs((currentQty + side * signal.qty) * fillPrice);
        const double equityAfterFee = account.account().equity - fee;

        // The configured paper account is constrained to 1x notional exposure.
        if (!std::isfinite(nextMargin) || equityAfterFee <= 0.0 ||
            nextMargin > equityAfterFee + 1e-9) {
            result.reason = "paper order exceeds available 1x equity";
            return result;
        }

        const auto order = execution.submitOrder(signal, timestamp, "paper");
        const auto fill = execution.onFill(order.orderId, signal.qty, fillPrice, timestamp, fee);
        if (fill.orderStatus != OrderStatus::FILLED || fill.tradeEvent.type != EventType::TRADE) {
            result.reason = "paper execution did not produce a complete fill";
            return result;
        }

        account.onFill(account::toFillEvent(fill.tradeEvent));
        result.approved = true;
        result.orderId = order.orderId;
        result.fillPrice = fillPrice;
        result.fee = fee;
        result.reason = "paper fill completed";
        return result;
    }
};

} // namespace execution
