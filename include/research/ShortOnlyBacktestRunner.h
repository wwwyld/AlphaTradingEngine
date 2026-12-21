#pragma once
#include "exchange/KlineCsvCache.h"
#include "research/SharedRegimeGridPortfolioBacktest.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
namespace research {
class ShortOnlyBacktestRunner {
    static bool loadFunding(const std::string& path, std::vector<FundingEvent>& out) {
        std::ifstream in(path); std::string line;
        if (!in || !std::getline(in,line)) return false;
        if (!line.empty() && line.back()=='\r') line.pop_back();
        if (line!="timestamp_ms,mark_price_source_time_ms,mark_price_1m_open,funding_rate,mark_price_lag_ms") return false;
        while(std::getline(in,line)) {
            if(!line.empty() && line.back()=='\r') line.pop_back();
            if(line.empty()) continue;
            std::vector<std::string> f; std::size_t b=0;
            for(;;){auto c=line.find(',',b);f.push_back(line.substr(b,c==std::string::npos?c:c-b));if(c==std::string::npos)break;b=c+1;}
            if(f.size()!=5)return false;
            try {
                auto ts=std::stoll(f[0]); auto source=std::stoll(f[1]); auto mark=std::stod(f[2]); auto rate=std::stod(f[3]); auto lag=std::stoll(f[4]);
                auto minuteOpen=ts-ts%60000;
                if(ts<=0||source!=minuteOpen||ts-source!=lag||lag<0||lag>120000||!std::isfinite(mark)||mark<=0||!std::isfinite(rate))return false;
                out.push_back({minuteOpen,mark,rate});
            } catch(...) { return false; }
        }
        return !out.empty() && std::is_sorted(out.begin(),out.end(),[](const FundingEvent&a,const FundingEvent&b){return a.timestampMs<b.timestampMs;});
    }
public:
    static int run(const std::string& directory,const std::string& reportDirectory) {
        const auto path=[&](const char* name){return (std::filesystem::path(directory)/name).string();};
        std::error_code ec; std::filesystem::create_directories(reportDirectory,ec); if(ec)return 2;
        market::KlineSeries m1,m15,h1,h4; std::string error;
        for(const auto& item:std::vector<std::pair<const char*,market::KlineSeries*>>{{"BTCUSDT_1m.csv",&m1},{"BTCUSDT_15m.csv",&m15},{"BTCUSDT_1h.csv",&h1},{"BTCUSDT_4h.csv",&h4}}) {
            if(!exchange::KlineCsvCache::load(path(item.first),*item.second,&error)){std::cerr<<"[FAIL] "<<item.first<<": "<<error<<"\n";return 3;}
        }
        if(m1.interval!="1m"||m15.interval!="15m"||h1.interval!="1h"||h4.interval!="4h"||m1.symbol!="BTCUSDT"||m15.symbol!=m1.symbol||h1.symbol!=m1.symbol||h4.symbol!=m1.symbol||m1.candles.empty())return 3;
        std::vector<FundingEvent> funding; if(!loadFunding(path("funding_events.csv"),funding)){std::cerr<<"[FAIL] funding history malformed or unavailable\n";return 4;}
        constexpr std::int64_t threeYearsMs=static_cast<std::int64_t>(3.0*365.25*24.0*60.0*60.0*1000.0);
        const auto endMs=m1.candles.back().closeTimeMs; const auto startMs=endMs-threeYearsMs;
        if(m15.candles.back().closeTimeMs<endMs||m1.candles.front().openTimeMs>startMs||h1.candles.size()<216||h4.candles.size()<216){std::cerr<<"[FAIL] local cache lacks three-year coverage and warm-up\n";return 5;}
        for(std::size_t i=1;i<m1.candles.size();++i)if(m1.candles[i].openTimeMs-m1.candles[i-1].openTimeMs!=60000){std::cerr<<"[FAIL] 1m cache gap or duplicate\n";return 5;}
        SharedRegimeGridPortfolioBacktestConfig config;
        config.execution.initialEquity=10000.0; config.execution.maxRiskFraction=0.01; config.execution.maxGrossLeverage=1.0;
        config.execution.takerFeeRate=0.0005; config.execution.slippageBps=2.0;
        config.strategy.shortOnly=true; config.strategy.disableUptrendPullback=true; config.strategy.disableRangeMeanReversion=true;
        config.strategy.tradeStartTimeMs=startMs; config.strategy.trend.rewardRisk=2.5; config.disableGridOrders=true;
        const auto result=SharedRegimeGridPortfolioBacktest{}.run(m1,m15,h1,h4,funding,config);
        if(!result.valid){std::cerr<<"[FAIL] short-only backtest: "<<result.error<<"\n";return 6;}
        const auto& x=result.portfolio.execution;
        std::ofstream summary((std::filesystem::path(reportDirectory)/"short_only_summary.txt").string()); if(!summary)return 7;
        std::size_t wins=0,losses=0,lossStreak=0,maxLossStreak=0; double winning=0,losing=0;
        for(const auto&t:x.trades){
            if(t.side!=SharedPortfolioSide::Short||t.sleeve!=SharedPortfolioSleeve::Trend)return 8;
            if(t.netPnl>0){++wins;winning+=t.netPnl;lossStreak=0;}else if(t.netPnl<0){++losses;losing+=-t.netPnl;maxLossStreak=std::max(maxLossStreak,++lossStreak);}
        }
        summary<<std::setprecision(12)
          <<"experiment: BTCUSDT_3Y_short_only_M15_H1_H4\n"
          <<"decision_timeframes: 4h,1h,15m\nexecution_timeframe: 1m\ntrade_direction: short_only\n"
          <<"uptrend_policy: classify_only_no_entries\nrange_policy: classify_only_no_entries_no_grid\ndowntrend_policy: short_entries_only\n"
          <<"start_time_ms: "<<startMs<<"\nend_time_ms: "<<endMs<<"\nbars_1m: "<<m1.candles.size()<<"\nbars_15m: "<<m15.candles.size()<<"\nbars_1h: "<<h1.candles.size()<<"\nbars_4h: "<<h4.candles.size()<<"\nfunding_events: "<<funding.size()<<"\n"
          <<"uptrend_decision_bars: "<<result.strategy.uptrendBars<<"\ndowntrend_decision_bars: "<<result.strategy.downtrendBars<<"\nrange_decision_bars: "<<result.strategy.rangeBars<<"\nunknown_decision_bars: "<<result.strategy.unknownBars<<"\n"
          <<"initial_equity_usdt: "<<x.initialEquity<<"\nfinal_equity_usdt: "<<x.finalEquity<<"\nnet_pnl_usdt: "<<x.netPnl<<"\nnet_return_pct: "<<(x.initialEquity>0?x.netPnl/x.initialEquity*100:0)<<"\nmax_drawdown_pct: "<<x.maxDrawdown*100<<"\n"
          <<"gross_pnl_usdt: "<<x.grossPnl<<"\nfees_usdt: "<<x.totalFees<<"\nslippage_usdt: "<<x.totalSlippage<<"\nfunding_usdt: "<<x.totalFunding<<"\ntrades: "<<x.trades.size()<<"\nwins: "<<wins<<"\nlosses: "<<losses<<"\n"
          <<"win_rate_pct: "<<(x.trades.empty()?0.0:100.0*static_cast<double>(wins)/x.trades.size())<<"\nprofit_factor: "<<(losing>0?winning/losing:(winning>0?999999.0:0.0))<<"\nmax_consecutive_losses: "<<maxLossStreak<<"\naccepted_entries: "<<x.acceptedEntries<<"\nrejected_entries: "<<x.rejectedEntries<<"\ngrid_orders: 0\nreal_orders_enabled: no\nstatus: exploratory directional ablation; not investment advice\n";
        summary.close();
        std::ofstream ledger((std::filesystem::path(reportDirectory)/"short_only_trades.csv").string()); if(!ledger)return 7;
        ledger<<"position_id,entry_time_ms,exit_time_ms,side,entry_price,exit_price,quantity,gross_pnl_usdt,fees_usdt,funding_usdt,slippage_usdt,net_pnl_usdt,mae_r,mfe_r,exit_reason\n"<<std::setprecision(12);
        for(const auto&t:x.trades){if(t.entryBar>=m1.candles.size()||t.exitBar>=m1.candles.size())return 8;ledger<<t.positionId<<','<<m1.candles[t.entryBar].openTimeMs<<','<<m1.candles[t.exitBar].closeTimeMs<<",short,"<<t.entryPrice<<','<<t.exitPrice<<','<<t.quantity<<','<<t.grossPnl<<','<<t.fees<<','<<t.funding<<','<<t.totalSlippage<<','<<t.netPnl<<','<<t.maeR<<','<<t.mfeR<<','<<t.exitReason<<'\n';}
        std::cout<<"[PASS] three-year short-only M15/H1/H4 backtest\nnet_return_pct: "<<(x.initialEquity>0?x.netPnl/x.initialEquity*100:0)<<"\ntrades: "<<x.trades.size()<<"\nmax_drawdown_pct: "<<x.maxDrawdown*100<<"\n";
        return 0;
    }
};
} // namespace research
