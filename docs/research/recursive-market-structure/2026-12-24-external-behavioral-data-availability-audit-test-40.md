# 第40轮：心理与市场行为外部数据源可得性审计

日期：2026-12-24  
项目：AlphaTradingEngine / recursive-market-structure  
目标：判断能否从价格派生代理升级到真正独立的行为与市场参与数据。  
范围：公开数据文档与归档结构审计；本轮没有下载或声称已验证完整历史数据文件。

## 1. 结论先行

**具备开展真正行为数据研究的可行路径，但不是所有字段都同样容易获得。**

优先级最高的是 Binance USDⓈ-M Futures 的历史 5m metrics 归档和 futures klines：
- Klines可提供成交量、成交笔数、taker buy量；
- metrics归档可提供OI、账户/头部交易者多空比例、taker买卖量比；
- fundingRate归档可提供资金费率；
- 这些数据比OHLC派生的“心理代理”更接近真实市场参与行为。

但历史清算和历史订单簿深度存在明显缺口；Google Trends API仍是alpha申请制；Fear & Greed是第三方合成指数，不是原始心理观测。

## 2. 数据源矩阵

| 数据源 | 可观察内容 | 历史覆盖/频率线索 | 可行性 | 研究价值 |
|---|---|---|---|---|
| Binance USD-M Futures klines | OHLC、base/quote volume、trade count、taker buy base/quote volume | Binance Public Data提供daily/monthly文件；1m及多周期 | 高 | 主动买卖压力近似、成交参与强度 |
| Binance USD-M aggTrades | 成交价量、时间、buyer-is-maker标记 | 官方公开归档按日/月；文件体量较大 | 高但数据量大 | 重建带方向的主动成交流 |
| Binance futures metrics | OI、OI价值、全体账户多空比例、头部账户/持仓多空比例、taker买卖量比 | 公开daily metrics目录；第三方整理数据声称BTCUSDT 5m覆盖2020-09至2026-04，需自行校验官方逐日文件 | 高优先级，下载核验待做 | 仓位拥挤、参与行为和订单流代理 |
| Funding rate | 永续合约资金费率与结算时间 | 官方REST支持start/end分页；Binance Public Data有fundingRate归档目录 | 高 | 持仓偏向、杠杆拥挤成本 |
| Open interest REST | 当前OI；历史OI统计 | 官方历史统计接口仅保留最近1个月 | 低（REST长期历史） | 若metrics归档缺失，可做近月补充 |
| 强平/清算 | 强平订单事件 | 官方公开历史USD-M清算归档当前可用性不确定；历史snapshot曾被移除/存在争议，WebSocket偏实时 | 低/待确认 | 恐慌和杠杆出清，但不能假设三年历史完整 |
| Order book | 深度、挂单变化、撤单/补单 | REST/WS主要是当前或实时；未找到官方可复现三年历史L2归档 | 低 | 流动性、供需失衡；需要自行长期采集或采购 |
| Google Trends | 搜索注意力 | Google Trends API alpha宣称滚动5年、日/周/月等聚合，但需申请早期访问 | 中低 | 注意力代理，受采样、词项和地区影响 |
| Alternative.me Fear & Greed | 每日综合情绪指数 | API可请求全部可用历史记录；需按要求标注来源，商业使用也需显著署名 | 中 | 低频情绪外部参照，不是独立原始心理测量 |

## 3. 已核对的官方/公开文档事实

### 3.1 Futures klines 与 aggTrades

Binance Public Data说明USD-M Futures的Kline文件来自 /fapi/v1/klines，字段包括成交量、成交额、成交笔数、taker buy base volume和taker buy quote volume；aggTrades归档包含时间、价格、数量和buyer-is-maker标记。归档按daily/monthly组织，并提供校验和文件。  
来源：
- https://github.com/binance/binance-public-data
- https://github.com/binance/binance-public-data/tree/master/python

这意味着我们可以先从5m/15m K线提取方向性成交压力和参与强度，而不必一开始就下载数十亿条逐笔成交。

### 3.2 Futures metrics 与 OI

官方USD-M市场数据文档中的 /futures/data/openInterestHist 历史统计接口，注明仅提供最近一个月数据，因此不能单靠REST接口重建三年OI。  
来源：
- https://developers.binance.info/en/docs/catalog/core-trading-derivatives-trading-usd-s-m-futures/api/rest-api/market-data

但Binance Public Data存在 futures/um/daily/metrics 归档路径。第三方整理数据集记录了BTCUSDT 5m metrics字段：sum_open_interest、sum_open_interest_value、top trader long/short ratios、all-account long/short ratio、taker buy/sell volume ratio，并声称覆盖2020-09至2026-04。该覆盖声明是第三方整理结果，**不是本轮对原始官方归档逐日下载后的完整性证明**。  
来源：
- https://huggingface.co/datasets/Mindbyte-89/btcusdt_perp_metrics_5m_09_2020_to_04_2026
- 官方归档索引入口：https://data.binance.vision/

特别风险：2026年metrics文件的时间标签曾出现边界约定变化讨论，必须对原始文件检查时间戳语义、重复边界和字段变化，不能直接拼接后建模。

### 3.3 Funding rate

Binance USD-M的 /fapi/v1/fundingRate 支持startTime/endTime分页，单次最多1000条；官方公共数据仓库也说明提供futures fundingRate历史归档。  
来源：
- https://developers.binance.info/en/docs/catalog/core-trading-derivatives-trading-usd-s-m-futures/api/rest-api/market-data
- https://github.com/binance/binance-public-data

Funding时间戳应按结算时间处理，不能误当成连续5m观测值；建模时需做向前可用的as-of对齐。

### 3.4 清算数据

Binance Public Data的GitHub issue记录了USD-M forceOrders访问受限、历史liquidationSnapshot归档不可用/移除的情况；讨论中有人确认COIN-M snapshot仍可找到，但USD-M历史归档未得到确认。该issue不是官方政策声明，只能作为可用性风险线索。  
来源：
- https://github.com/binance/binance-public-data/issues/420

结论：在没有拿到BTCUSDT USD-M完整历史清算文件前，清算量不得进入主模型，也不得用WebSocket当前流补造过去三年的数据。

### 3.5 Google Trends 与 Fear & Greed

Google Trends API官方页面称其alpha提供滚动5年、日/周/月/年聚合，并支持多词比较，但当前需要申请early access。  
来源：
- https://developers.google.com/search/apis/trends

Alternative.me提供Fear & Greed API，可用limit=0请求全部可用历史记录；其规则要求清晰署名，商业展示也必须在数据旁显著标注来源。它是合成指数，只能作为低频外部参照。  
来源：
- https://alternative.me/crypto/fear-and-greed-index/

## 4. 对心理学研究的含义

当前可以把“心理”拆成可观测的行为链，而不是直接猜测恐惧/贪婪：

1. 注意力：搜索量、讨论量、社交传播。
2. 参与：成交笔数、成交量、taker buy/sell。
3. 仓位：OI、账户多空比、头部交易者仓位比、funding。
4. 流动性：订单簿深度与失衡（历史数据缺口明显）。
5. 价格状态：上涨、下跌、震荡、突破、反转。

这些数据仍然不是直接读取人的内心，但比价格OHLC反推心理更接近可观测行为。也要防止反向因果：价格大涨可能引起注意力和追涨，注意力也可能增加参与；必须做严格时间先后和增量检验。

## 5. 建议的数据采集顺序

**第一批（最值得先做）**
- BTCUSDT USD-M Futures 5m metrics：优先核验OI、taker ratio、多空比；
- BTCUSDT USD-M Futures 5m/15m klines：成交量、成交笔数、taker buy volume；
- BTCUSDT fundingRate：按结算时间合并。

**第二批**
- aggTrades：用于对5m taker指标做交叉核验或构建更细的订单流；
- Alternative.me Fear & Greed：低频情绪外部基准；
- Google Trends：仅在获得API访问或可审计历史导出后加入。

**暂缓**
- 三年历史订单簿：当前没有可靠官方归档路径；
- 三年USD-M liquidation：完整性与可访问性未确认；
- 未明确许可与历史回溯能力的社交数据。

## 6. 数据质量闸门（下载后必须通过）

每个数据源在进入模型前必须输出：
- 原始URL、下载日期、文件大小、SHA256；
- 最早/最晚时间戳、时区、时间戳代表区间起点还是终点；
- 预期与实际行数、重复、缺失、时间间隔分布；
- 交易品种、合约类型、字段单位、字段定义；
- 版本/字段变更、异常日期、归档更新说明；
- 与K线的时间对齐规则，确保特征在预测锚点前已可用。

## 7. 本轮结论

心理与行为研究不必停留在OHLC代理层。**优先核验Binance历史metrics归档**，它可能提供最关键的OI、taker flow和多空仓位指标。与此同时，必须保留数据源边界：OI REST只有近月、清算和历史L2有缺口、Google Trends API需申请、Fear & Greed是第三方合成指数。

本轮是文档级数据源审计，没有声称已下载或验证三年原始行为数据。下一步应对BTCUSDT metrics、klines、fundingRate进行小规模真实下载与schema/时间戳审计，再决定是否进入心理代理增量建模。
