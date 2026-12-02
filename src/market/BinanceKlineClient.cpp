#include "market/BinanceKlineClient.h"
#include "utils/HttpClient.h"
#include <cctype>

namespace market {
KlineParseResult BinanceKlineClient::fetch(const std::string& symbol,const std::string& interval,
                                            int limit,long long nowMs) const {
    KlineParseResult failed;
    if(symbol!="BTCUSDT" || BinanceKlineParser::intervalMilliseconds(interval)==0 ||
       limit<1 || limit>1500) {
        failed.error="invalid kline request (BTCUSDT only; limit 1..1500)";
        return failed;
    }
    for(char c:interval) if(!std::isalnum(static_cast<unsigned char>(c))) {
        failed.error="invalid interval"; return failed;
    }
    const std::string url="https://fapi.binance.com/fapi/v1/klines?symbol="+symbol+
        "&interval="+interval+"&limit="+std::to_string(limit);
    const auto payload=HttpClient::get(url);
    if(payload.empty()) { failed.error="empty response from Binance"; return failed; }
    return BinanceKlineParser::parse(payload,symbol,interval,nowMs);
}
}
