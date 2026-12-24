# AlphaTradingEngine

面向 Binance USDT-M Futures 的模块化 C++17 交易引擎。当前重点是先完成安全、可验证的模拟交易闭环；**默认不进行真实下单**。

## 项目目标

- 标的：BTCUSDT
- 初始模拟权益：100 USDT
- 单笔风险预算：账户权益的 1%（动态仓位计算已接入 PAPER 策略执行链路）
- 最大杠杆：1x（定仓和 PAPER Broker 均执行名义价值约束）
- 策略方向：多周期趋势过滤 + 回调 + 突破
- 周期：15m / 1h / 4h
- 语言与标准：C++17

## 当前架构

`Market Data → Strategy → Signal → Risk → Execution → Account / Events`

主要模块：
- `core/`：引擎、运行模式、风险管理、订单执行、事件总线
- `exchange/`：Binance Futures REST / WebSocket 适配
- `strategies/`：现有资金费率策略
- `research/`：多周期趋势回调与突破研究策略、回测相关组件
- `account/`：账户事件与账户状态管理
- `tests/`：核心、账户、执行及策略测试

## 已实现（代码层面）

以下项目已在代码中找到对应实现；这不代表本次已完成编译或运行验收：

- C++17 / CMake 构建配置
- PAPER、SHADOW、LIVE_READONLY、LIVE_TRADE 运行模式及写权限门禁
- 风险管理基础功能：持仓数量上限、订单名义价值上限、每分钟订单数限制、连续亏损及日亏损熔断
- 风险参数从 `config/risk.conf` 读取
- 订单状态与部分成交处理、撤单/拒单、状态文件恢复及交易所回报对账
- Binance 用户数据流相关组件：listenKey 续期、断线重连及回报重放保护
- 多周期趋势回调与突破策略的研究实现
- 多个独立测试目标已写入 CMake

## 当前限制与未验收事项

**当前 PAPER 模式已接入 Binance 公共 REST 行情，并实现账户检查点与执行日志恢复；但尚未达到可无人值守的模拟实盘验收标准。**

1. PAPER 模式每 10 秒轮询 Binance 公共接口，获取 BTCUSDT 的 15m / 1h / 4h K 线和 mark price；按 Binance serverTime 排除尚未收盘的 K 线，并检查数据新鲜度。
2. 多周期趋势回调与突破策略已接入 PAPER 主循环；交易所 LOT_SIZE 的 minQty / stepSize 用于定仓。仓位计算按 1% 风险预算、1x 名义价值上限，并计入配置的手续费和滑点估算。
3. PAPER 成交由本地模拟 Broker 生成，默认 taker fee 5 bps、滑点 2 bps；它不是 Binance 撮合成交，也不包含真实盘口深度、资金费率和跳空损失。
4. 账户权益、现金、保证金、可用余额、已实现/未实现盈亏和手续费会输出到事件日志。
5. 账户现金、权益、保证金、可用余额、持仓均价/数量、已实现/未实现盈亏、手续费、止损/止盈保护位、最后处理的 15m 信号时间和最后 mark price 已写入带版本号与校验和的 PAPER 检查点；检查点采用原子替换。执行日志也采用临时文件 + 原子替换，并在启动时校验记录。恢复前会核对检查点与执行日志中的仓位/均价；文件损坏、缺失或不一致时拒绝启动，不允许删除状态文件绕过核对。
6. 10 秒 REST 轮询并非 WebSocket 逐笔行情；止损/止盈由轮询时的 mark price 触发，快速跳价可能造成模拟成交偏差。
7. PAPER 已支持 Ctrl+C / SIGTERM 优雅退出及行情失败后的 10–60 秒有界退避重试；仍未完成 24 小时连续运行、真实网络环境端到端验收、故障注入和历史/样本外回测。

## 运行模式与安全说明

程序入口支持以下参数：

```bash
./binance_trader --run-mode=paper
./binance_trader --run-mode=shadow
./binance_trader --run-mode=live_readonly
./binance_trader --run-mode=live_trade
./binance_trader --diagnose
```

- 默认运行模式为 `paper`；现在会持续读取 Binance 公共行情，不需要 API Key/Secret。
- PAPER 模式每 10 秒更新一次行情；Ctrl+C / SIGTERM 会结束循环。行情失败采用有界退避重试。模拟成交只写入本地 PAPER 状态文件，不向交易所提交订单。
- `shadow` / `live_readonly` 不允许交易写操作。
- `live_trade` 具有真实交易写权限，**当前不要启用**；本阶段没有进行真实下单授权。
- API 凭证通过环境变量 `BINANCE_API_KEY`、`BINANCE_API_SECRET` 提供；禁止将密钥提交到仓库。
- 上述命令仅说明入口参数，不代表当前 PAPER 模式已经完成真实行情模拟或通过验收。

## 构建与测试

项目使用 CMake，并依赖 CURL、OpenSSL 和 Threads。常规构建流程：

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

是否构建成功、测试通过，应以实际 CI 或本地执行结果为准；当前文档不预先宣称通过。

## 下一阶段开发顺序

1. PAPER 账户账本、仓位、保护性止损/止盈、信号去重状态的原子持久化与重启恢复已实现并通过 CI；后续需补充真实进程重启和故障注入验收。
2. 增加 WebSocket 行情订阅，并以 REST K 线定期校准；完善断线、限频和时钟偏差处理。
3. 完成 24 小时以上 PAPER 连续运行、断网恢复、异常行情和订单状态故障注入测试。
4. 增加历史数据回测、样本外验证、手续费/滑点敏感性和策略风险报告。
5. 通过独立审计和测试网验收后，再评估是否开放真实交易；当前不启用真实下单。

## 文档

- 改进路线图：`docs/IMPROVEMENT_SUGGESTIONS.md`

## Disclaimer

仅用于研究、开发与教育目的。加密资产及衍生品交易存在重大风险。任何真实资金交易都必须经过独立审计、充分测试和明确授权。


## 最新开发进展（2026-12-14）

- 新增 `include/core/PositionSizer.h`：按权益、入场价和止损价计算仓位，执行 1% 风险预算、最大 1x 杠杆和数量步长向下取整。交易所 `stepSize/minQty` 必须显式配置，未配置时拒绝计算。
- PAPER 账户初始资金改为 100 USDT，并将账户事件处理器订阅到主事件总线。
- 修复成交事件桥接：能够识别 `BUY|id=...` 形式的执行事件，避免买单被误判为空头成交。
- 增加 100 USDT 账户及成交桥接测试用例。
- 新增 GitHub Actions C++ 构建与测试工作流（`.github/workflows/ci.yml`）。

**验收状态（2026-12-14）：**PAPER 实时行情接入、100 USDT 账户、1% 风险定仓、1x 上限、模拟成交、账户/保护状态检查点和执行日志恢复已接入。最近一轮 GitHub Actions 已完成主程序及 4 个测试目标的构建，CTest 4/4 通过。该结果是 CI 自动化验证，不等同于本地真实网络运行或 24 小时模拟实盘验收。当前仍不模拟真实盘口深度、资金费率和跳空损失；WebSocket 行情订阅、长时间运行、故障注入及历史样本外回测仍待完成。



## Round 44 — Metrics/Kline 五分钟窗口对齐
- 6个样本日、12个官方ZIP文件全部下载成功，SHA256校验通过。
- Metrics `create_time` 与 Kline `open_time` 同时间戳匹配明显错位；Kline时间戳前移5分钟后，六天的对数taker buy/sell ratio相关系数为0.9997085–0.9999493，MAE为0.001548–0.002467。
- 这只是六天样本的窗口对齐证据，不代表官方字段语义已全面认证；下一步跨年份扩样复验。
- 报告：`docs/research/recursive-market-structure/2026-12-24-metrics-kline-window-alignment-test-44.md`
- 脚本：`tools/research/metrics_kline_window_alignment44.py`
- Workflow：`.github/workflows/round44-metrics-kline-alignment.yml`


## Round 45 — Cross-year Metrics/Kline 对齐复验
- 2024/2025/2026各抽取两个日期，共6天、12个官方ZIP；全部下载且SHA256校验通过。
- 每天288条Metrics与288根5m K线；K线open_time前移5分钟后，每天287个配对点。
- 六天相关系数0.998837–0.999963，平均0.999492；对数比率MAE均值0.007866。相同时间戳匹配显著更差。
- 2025-09与2026-03 MAE偏高，需进一步审计残差，不能只看相关系数。
- 报告：`docs/research/recursive-market-structure/2026-12-24-cross-year-metrics-kline-alignment-test-45.md`
- 脚本：`tools/research/cross_year_metrics_kline_alignment45.py`
- Workflow：`.github/workflows/round45-cross-year-alignment.yml`


## Round 46 — 对齐比率残差审计
- 六天样本每一天287个配对点，按Metrics create_time与K线open_time前移5分钟匹配。
- 四天均值log偏差接近0；2025-09-15偏差-0.01932、2026-03-15偏差-0.00526，且尾部误差更大。
- 结论：时间对齐有强证据，但Metrics与K线base-volume ratio尚不能视为数值完全等价；下一轮对比K线base与quote volume两种买卖比率。
- 报告：`docs/research/recursive-market-structure/2026-12-24-alignment-residual-diagnostics-test-46.md`
- 脚本：`tools/research/alignment_residual_diagnostics46.py`
- Workflow：`.github/workflows/round46-alignment-residuals.yml`


## Round 47 — K线base/quote成交量口径比较
- 六个跨年日期均按-5分钟窗口对齐，每天287个有效配对点。
- 对比K线base volume与quote volume的taker buy/sell ratio；两者MAE几乎一致，2025-09与2026-03的偏差没有消失。
- 因此异常不是简单的base/quote成交量口径选择造成；下一步应检查Metrics字段定义、聚合方式和逐行残差结构。
- 报告：`docs/research/recursive-market-structure/2026-12-24-base-quote-taker-ratio-test-47.md`
- 脚本：`tools/research/compare_base_quote_taker_ratio47.py`
- Workflow：`.github/workflows/round47-base-quote-ratio.yml`


## Round 48 — 2026年11月Metrics时间语义的aggTrades独立核验
- 下载2026-11-15/16/17的Metrics、5m K线、aggTrades共9个官方ZIP，SHA256全部通过。
- 从aggTrades独立重建五分钟主动买卖量比，三天均最佳匹配-5分钟，相关系数0.999755–0.999927。
- 这与Binance public-data Issue #491中“11月15日匹配0偏移”的评论不一致；当前归档对象及checksum尚无法解释历史对象是否被替换，故保留冲突，不采用未经验证的日历规则。
- 报告：`docs/research/recursive-market-structure/2026-12-24-november-metrics-aggtrades-crosscheck-test-48.md`
- 脚本：`tools/research/november_metrics_aggtrades_crosscheck48.py`
- Workflow：`.github/workflows/round48-aggtrades-crosscheck.yml`


## Round 49 — 2026年6月Metrics时间语义的aggTrades独立核验
- 对2026-06-24/25/26下载Metrics、5m K线和aggTrades共9个官方ZIP，全部SHA256通过。
- 使用aggTrades独立重建五分钟taker buy/sell ratio，三天均匹配-5分钟窗口，相关系数0.999708–0.999934。
- 这与公开Issue #491所报告的6月25日切换为0偏移不一致；当前下载对象没有复现该切换，历史版本是否被替换仍未知。
- Round49首次工作流脚本路径错误，虽然shell状态为success但没有有效计算；已修复路径并以第二次运行51470974860为准。
- 报告：`docs/research/recursive-market-structure/2026-12-24-june-metrics-aggtrades-crosscheck-test-49.md`
- 脚本：`tools/research/june_transition_metrics_aggtrades49.py`
- Workflow：`.github/workflows/round49-june-aggtrades-audit.yml`


## Round 50 — 按文件检测Metrics五分钟窗口标签
- 13个跨年/边界日期样本，每天Metrics 288行、时间戳唯一、无重复、无非5分钟网格值；13天aggTrades均重建出288个五分钟桶。
- 每个Metrics文件与aggTrades独立重建比率比较-10/-5/0/+5/+10分钟偏移，13/13个文件最佳匹配均为-5分钟，相关系数0.998837–0.999960。
- 当前校验下载对象未复现Issue #491报告的2026年6月/11月时间规则变化。可能是历史归档对象后来被替换，但缺少历史checksum，不能定论。
- 工程决策：禁止硬编码日期规则；保留原始create_time和checksum，入库时按文件独立检测，模糊文件隔离，不改写原始时间戳。
- 报告：`docs/research/recursive-market-structure/2026-12-24-per-file-metrics-time-detector-test-50.md`
- 脚本：`tools/research/per_file_metrics_time_detector50.py`
- Workflow：`.github/workflows/round50-per-file-time-detector.yml`


## Round 51 — Metrics日文件午夜边界审计
- 检查6/24-6/26和11/15-11/17四组相邻日文件，官方ZIP及SHA256均通过；相邻文件create_time标签无重叠。
- 每组前一日23:55行匹配[23:50,23:55) aggTrades；下一日00:00行匹配前一日[23:55,00:00) aggTrades，而非同标签00:00开始的窗口。
- 当前归档文件按标签日期分区，但首行成交窗口跨到前一自然日；create_time应解释为窗口结束时刻。若当作窗口开始时刻使用，可能引入5分钟未来数据泄漏。
- 工程建议：原始时间戳不改写，另存window_start=create_time-5m与window_end=create_time，并且只有窗口结束后才能供决策使用。
- 报告：`docs/research/recursive-market-structure/2026-12-24-metrics-daily-boundary-seam-test-51.md`
- 脚本：`tools/research/daily_metrics_boundary_seam_audit51.py`
- Workflow：`.github/workflows/round51-daily-seam-audit.yml`


## Round 52 — Metrics六字段REST语义核验（受阻）
- 目标：把六个Metrics字段分别与官方Futures REST历史端点逐项对齐。
- Metrics 2026-12-20归档下载及SHA256校验成功，但GitHub Actions runner访问 `fapi.binance.com` 收到HTTP 451，未取得REST响应，因此没有任何字段映射结论。
- 首次workflow未启用pipefail，Python失败被tee掩盖；已修复为 `set -euo pipefail`，纠正运行51472654591明确失败。
- 不能从taker ratio验证结果推断其他五个字段的时间语义。官方REST文档描述timestamp为周期结束时间，但直接数据核验仍待可访问环境。
- 报告：`docs/research/recursive-market-structure/2026-12-24-six-field-metrics-rest-audit-blocked-test-52.md`
- 脚本：`tools/research/metrics_rest_six_field_semantics52.py`
- Workflow：`.github/workflows/round52-rest-six-field-audit.yml`


## Round 56 — Metrics历史归档重发布与时间契约修正
- Round53当前下载版本：8个日期的taker ratio均匹配aggTrades前一五分钟窗口；六组相邻日边界比较中，每组前日23:55和次日00:00六字段均0/6完全相等。这只描述2026-12-24当前文件对象，不代表历史版本。
- Round54 HTTP Last-Modified：2026-06-23至26对象于12月11–12日更新；2026-11-14/15对象于12月22日更新；11-16/17对象仍为11月17/18日。全部8个当前对象SHA256校验通过。
- Round55月度抽样：2025-01至2026-11的23个历史样本Last-Modified均落在2026-11-26至12-22；2026-12-15样本Last-Modified为12-16。24/24 SHA256通过。与公开Issue #558的分阶段历史归档重发布现象吻合。
- 这解释了为何当前下载的6/25和11/15文件与Issue #491在旧对象版本上的观察不同；没有旧对象bytes/checksum，不能复原旧内容或断言具体数值改动。
- 官方USD-M REST文档本身也有字段差异：openInterestHist、globalLongShortAccountRatio、topLongShortAccountRatio、topLongShortPositionRatio标记周期结束时间；takerlongshortRatio标记周期开始时间。Metrics六字段必须按字段和对象版本分别验证，不能套用统一create_time语义。
- 研究工程决策：保存URL、下载UTC、Last-Modified、ETag、publisher checksum、local SHA256；保留所有历史对象版本；区分观察时间、聚合窗口、API可用时间、归档发布/重发布时刻；无点时可用性证据的特征不得进入严格前向回测。
- 报告：`docs/research/recursive-market-structure/2026-12-24-metrics-archive-republication-temporal-contract-correction-test-56.md`
- 脚本：`tools/research/metrics_archive_revision_seam_audit53.py`、`tools/research/metrics_archive_http_provenance54.py`、`tools/research/monthly_metrics_archive_republication55.py`
- Workflows：`round53-archive-revision-audit.yml`、`round54-http-provenance.yml`、`round55-monthly-republication.yml`


## Round 57 — OI估值时间与Mark Price K线独立交叉核验
- 对当前Metrics五日期对象（6/24、6/25、11/15、11/16、9/28），用sum_open_interest_value/sum_open_interest反推估值价格，与官方5m markPriceKlines比较。
- 287个可比样本/日。五天的隐含价格均与标签T时刻的前一根K线收盘价高度一致；11/15、11/16、9/28每一天287/287在1bp以内。与T+5分钟对应K线收盘价的误差明显更大。
- 这支持当前版本OI字段在create_time=T时的估值时点是T；但不是REST直接核验，也不证明API可用时间，更不能外推至旧归档版本或其他五个指标。
- 报告：`docs/research/recursive-market-structure/2026-12-24-metrics-open-interest-markprice-timestamp-test-57.md`
- 脚本：`tools/research/oi_valuation_vs_markprice_alignment57.py`
- Workflow：`.github/workflows/round57-oi-markprice-alignment.yml`


## Round 58 — 跨年OI估值时间复验
- 选取2023–2026年12个日期，每日下载Metrics与5m markPriceKlines，共24个官方ZIP，全部SHA256通过。
- 每日287个可比样本，总计3444。sum_open_interest_value/sum_open_interest与标签T时刻前一根mark-price K线收盘价比较：3397/3444（98.64%）在1bp内，3442/3444（99.94%）在5bp内；12日的T时刻中位绝对log误差均接近0。对比T+5m收盘价误差明显更大。
- 强烈支持当前BTCUSDT Metrics版本的OI数量/估值字段对应T时刻估值，而非T+5m。它是mark price独立交叉核验，不是REST直接比对，不代表API最早可用时间，也不能外推到旧归档字节或所有symbol。
- 报告：`docs/research/recursive-market-structure/2026-12-24-cross-year-open-interest-markprice-audit-test-58.md`
- 脚本：`tools/research/cross_year_oi_markprice_alignment58.py`
- Workflow：`.github/workflows/round58-cross-year-oi-alignment.yml`


## Round 59 — Binance Futures REST主机回退探测
- 对openInterestHist、globalLongShortAccountRatio、topLongShortPositionRatio、takerlongshortRatio四个公开端点，分别探测fapi.binance.com、fapi1、fapi2、fapi3。
- fapi.binance.com四个端点均HTTP451，返回Binance eligibility restricted-location信息；fapi1/2/3均HTTP202但只有空HTML，无JSON响应。
- 没有获取到任何REST数据；不能把202空响应当作成功，也不使用非官方代理。REST直接对照仍受限。
- 报告：`docs/research/recursive-market-structure/2026-12-24-binance-futures-rest-host-fallback-probe-test-59.md`
- 脚本：`tools/research/binance_futures_rest_host_fallback_probe59.py`
- Workflow：`.github/workflows/round59-rest-host-probe.yml`


## Round 60 — Metrics字段级时间契约 v0.1
- 将六个CSV字段拆成独立时间语义：OI数量/估值字段当前BTCUSDT版本T时刻得到mark-price验证；taker ratio当前版本匹配[T-5m,T)，但旧版本存在反向规则；三个账户/大户比率字段仍未完成直接验证。
- 区分观察时刻、聚合窗口、公开可用时刻、归档对象版本时刻。create_time不能代表全部四种时间。
- 提出字段级存储记录：raw_create_time、observation_at、window_start/end、available_at、Last-Modified、ETag、publisher/local SHA256、retrieved_at、semantic_rule_id和validation_status。
- 任何归档更新都创建新版本，不覆盖旧字节；严格前向回测只使用决策时刻前已公开的对象版本。未知可用时间的字段排除或做保守延迟敏感性分析。
- 报告：docs/research/recursive-market-structure/2026-12-24-metrics-field-level-temporal-contract-v0.1-test-60.md
