#include "core/RiskConfigLoader.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
namespace {
std::string trim(const std::string& s) {
    const auto start=s.find_first_not_of(" \t\r\n");
    if(start==std::string::npos) return {};
    const auto end=s.find_last_not_of(" \t\r\n");
    return s.substr(start,end-start+1);
}
double parseDouble(const std::string& value,const std::string& key) {
    std::size_t n=0; double v=0.0;
    try { v=std::stod(value,&n); } catch(...) { throw std::runtime_error("invalid_risk_config:"+key); }
    if(n!=value.size() || !std::isfinite(v)) throw std::runtime_error("invalid_risk_config:"+key);
    return v;
}
int parseInt(const std::string& value,const std::string& key) {
    std::size_t n=0; int v=0;
    try { v=std::stoi(value,&n); } catch(...) { throw std::runtime_error("invalid_risk_config:"+key); }
    if(n!=value.size()) throw std::runtime_error("invalid_risk_config:"+key);
    return v;
}
}
RiskConfig RiskConfigLoader::loadFromFile(const std::string& path,const RiskConfig& defaults) {
    RiskConfig cfg=defaults;
    std::ifstream in(path);
    if(!in.is_open()) return cfg;
    std::string line;
    while(std::getline(in,line)) {
        line=trim(line);
        if(line.empty() || line[0]=='#') continue;
        const auto pos=line.find('=');
        if(pos==std::string::npos) throw std::runtime_error("malformed_risk_config_line:"+line);
        const auto key=trim(line.substr(0,pos));
        const auto value=trim(line.substr(pos+1));
        if(key=="max_abs_position_qty") cfg.maxAbsPositionQty=parseDouble(value,key);
        else if(key=="max_order_notional") cfg.maxOrderNotional=parseDouble(value,key);
        else if(key=="max_orders_per_minute") cfg.maxOrdersPerMinute=parseInt(value,key);
        else if(key=="max_consecutive_losses") cfg.maxConsecutiveLosses=parseInt(value,key);
        else if(key=="max_daily_loss") cfg.maxDailyLoss=parseDouble(value,key);
        else if(key=="risk_per_trade") cfg.riskPerTrade=parseDouble(value,key);
        else if(key=="max_leverage") cfg.maxLeverage=parseDouble(value,key);
        else throw std::runtime_error("unknown_risk_config_key:"+key);
    }
    if(cfg.maxAbsPositionQty<=0 || cfg.maxOrderNotional<=0 || cfg.maxOrdersPerMinute<=0 ||
       cfg.maxConsecutiveLosses<=0 || cfg.maxDailyLoss<=0 || cfg.riskPerTrade<=0 ||
       cfg.riskPerTrade>0.02 || cfg.maxLeverage<=0 || cfg.maxLeverage>1.0)
        throw std::runtime_error("risk_config_values_out_of_safe_range");
    return cfg;
}
RiskConfig RiskConfigLoader::loadFromProfile(const std::string& profile,const RiskConfig& defaults,
                                             const std::string& configRoot) {
    if(profile.empty() || profile=="." || profile==".." ||
       profile.find('/')!=std::string::npos || profile.find('\\')!=std::string::npos)
        throw std::invalid_argument("invalid_profile_name");
    const auto profilePath=std::filesystem::path(configRoot)/profile/"risk.conf";
    if(std::filesystem::exists(profilePath)) return loadFromFile(profilePath.string(),defaults);
    return loadFromFile((std::filesystem::path(configRoot)/"risk.conf").string(),defaults);
}
