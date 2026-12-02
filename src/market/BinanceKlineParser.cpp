#include "market/BinanceKlineParser.h"
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <vector>

namespace market {
namespace {
bool splitRows(const std::string& s, std::vector<std::vector<std::string>>& rows) {
    std::size_t i=0;
    auto ws=[&](){ while(i<s.size() && (s[i]==' '||s[i]=='\n'||s[i]=='\r'||s[i]=='\t')) ++i; };
    ws(); if(i>=s.size() || s[i++]!='[') return false;
    while(true) {
        ws(); if(i<s.size() && s[i]==']') { ++i; break; }
        if(i>=s.size() || s[i++]!='[') return false;
        std::vector<std::string> row;
        while(true) {
            ws(); if(i>=s.size()) return false;
            if(s[i]==']') { ++i; break; }
            std::string token;
            if(s[i]=='"') {
                ++i; bool closed=false;
                while(i<s.size()) {
                    char c=s[i++];
                    if(c=='\\') { if(i>=s.size()) return false; token.push_back(s[i++]); }
                    else if(c=='"') { closed=true; break; }
                    else token.push_back(c);
                }
                if(!closed) return false;
            } else {
                const auto begin=i;
                while(i<s.size() && s[i]!=',' && s[i]!=']' && s[i]!=' ' && s[i]!='\n' && s[i]!='\r' && s[i]!='\t') ++i;
                if(begin==i) return false;
                token=s.substr(begin,i-begin);
            }
            row.push_back(token); ws();
            if(i<s.size() && s[i]==',') { ++i; continue; }
            if(i<s.size() && s[i]==']') { ++i; break; }
            return false;
        }
        rows.push_back(std::move(row)); ws();
        if(i<s.size() && s[i]==',') { ++i; continue; }
        if(i<s.size() && s[i]==']') { ++i; break; }
        return false;
    }
    ws(); return i==s.size();
}
bool integer(const std::string& s,long long& out) {
    if(s.empty()) return false; char* end=nullptr; errno=0;
    const auto v=std::strtoll(s.c_str(),&end,10);
    if(errno || end!=s.c_str()+s.size()) return false; out=v; return true;
}
bool number(const std::string& s,double& out) {
    if(s.empty()) return false; char* end=nullptr; errno=0;
    const auto v=std::strtod(s.c_str(),&end);
    if(errno || end!=s.c_str()+s.size() || !std::isfinite(v)) return false;
    out=v; return true;
}
}
long long BinanceKlineParser::intervalMilliseconds(const std::string& in) {
    if(in.size()<2) return 0;
    char unit=in.back(); long long n=0;
    if(!integer(in.substr(0,in.size()-1),n) || n<=0) return 0;
    long long scale=0;
    switch(unit) { case 'm': scale=60000; break; case 'h': scale=3600000; break;
      case 'd': scale=86400000; break; case 'w': scale=604800000; break; default: return 0; }
    if(n>std::numeric_limits<long long>::max()/scale) return 0;
    return n*scale;
}
KlineParseResult BinanceKlineParser::parse(const std::string& json,const std::string& symbol,
                                            const std::string& interval,long long nowMs) {
    KlineParseResult result; result.series.symbol=symbol; result.series.interval=interval;
    const auto intervalMs=intervalMilliseconds(interval);
    if(symbol!="BTCUSDT" || intervalMs==0 || nowMs<=0) { result.error="unsupported symbol, interval, or clock"; return result; }
    std::vector<std::vector<std::string>> rows;
    if(!splitRows(json,rows) || rows.empty()) { result.error="invalid kline JSON array"; return result; }
    long long previousOpen=-1, previousClose=-1;
    for(std::size_t i=0;i<rows.size();++i) {
        const auto& r=rows[i];
        if(r.size()!=12) { result.error="kline row must contain 12 fields"; return result; }
        Candle c;
        if(!integer(r[0],c.openTimeMs) || !number(r[1],c.open) || !number(r[2],c.high) ||
           !number(r[3],c.low) || !number(r[4],c.close) || !number(r[5],c.volume) ||
           !integer(r[6],c.closeTimeMs)) { result.error="invalid numeric kline field"; return result; }
        if(c.openTimeMs<0 || c.openTimeMs > std::numeric_limits<long long>::max() - (intervalMs - 1) ||\n           c.openTimeMs%intervalMs!=0 ||
           c.closeTimeMs!=c.openTimeMs+intervalMs-1 ||
           (previousOpen>=0 && (previousOpen > std::numeric_limits<long long>::max() - intervalMs ||\n                                c.openTimeMs<=previousOpen || c.openTimeMs!=previousOpen+intervalMs))) {
            result.error="kline timestamps are invalid, duplicated, or non-contiguous"; return result;
        }
        if(!std::isfinite(c.open)||!std::isfinite(c.high)||!std::isfinite(c.low)||
           !std::isfinite(c.close)||!std::isfinite(c.volume)||c.open<=0||c.high<=0||
           c.low<=0||c.close<=0||c.volume<0||c.high<c.low||c.high<c.open||
           c.high<c.close||c.low>c.open||c.low>c.close) {
            result.error="invalid OHLCV values"; return result;
        }
        previousOpen=c.openTimeMs; previousClose=c.closeTimeMs;
        if(c.closeTimeMs<nowMs) result.series.candles.push_back(c);
        else if(i+1<rows.size()) { result.error="incomplete candle is not the final row"; return result; }
    }
    if(result.series.candles.empty()) result.error="no fully closed candles";
    else if(!result.series.isValid()) result.error="parsed series failed validation";
    return result;
}
}
