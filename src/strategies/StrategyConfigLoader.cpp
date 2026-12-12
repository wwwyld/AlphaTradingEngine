#include "strategies/StrategyConfigLoader.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
namespace {
std::string trimValue(const std::string& s) {
 const auto a=s.find_first_not_of(" \t\r\n");
 if(a==std::string::npos) return {};
 const auto b=s.find_last_not_of(" \t\r\n"); return s.substr(a,b-a+1);
}
double parseNumber(const std::string& value,const std::string& key) {
 std::size_t n=0; double result=0.0;
 try { result=std::stod(value,&n); } catch(...) { throw std::runtime_error("invalid_strategy_config:"+key); }
 if(n!=value.size() || !std::isfinite(result)) throw std::runtime_error("invalid_strategy_config:"+key);
 return result;
}
FundingRateStrategyConfig readFile(const std::filesystem::path& path, FundingRateStrategyConfig cfg) {
 std::ifstream in(path); if(!in) return cfg;
 std::string line;
 while(std::getline(in,line)) {
  line=trimValue(line); if(line.empty() || line[0]=='#') continue;
  const auto pos=line.find('=');
  if(pos==std::string::npos) throw std::runtime_error("malformed_strategy_config_line:"+line);
  const auto key=trimValue(line.substr(0,pos)); const auto value=trimValue(line.substr(pos+1));
  if(key=="funding_rate_trigger") cfg.triggerRate=parseNumber(value,key);
  else if(key=="default_order_qty") cfg.defaultQty=parseNumber(value,key);
  else if(key=="momentum_filter") cfg.momentumFilter=parseNumber(value,key);
  else throw std::runtime_error("unknown_strategy_config_key:"+key);
 }
 if(cfg.triggerRate<=0.0 || cfg.defaultQty<=0.0 || cfg.momentumFilter<=0.0)
  throw std::runtime_error("strategy_config_values_must_be_positive");
 return cfg;
}
}
FundingRateStrategyConfig StrategyConfigLoader::loadFromProfile(const std::string& profile,
 const FundingRateStrategyConfig& defaults,const std::string& configRoot) {
 if(profile.empty() || profile=="." || profile==".." ||
    profile.find('/')!=std::string::npos || profile.find('\\')!=std::string::npos)
  throw std::invalid_argument("invalid_profile_name");
 const auto profilePath=std::filesystem::path(configRoot)/profile/"strategy.conf";
 if(std::filesystem::exists(profilePath)) return readFile(profilePath,defaults);
 return readFile(std::filesystem::path(configRoot)/"strategy.conf",defaults);
}
