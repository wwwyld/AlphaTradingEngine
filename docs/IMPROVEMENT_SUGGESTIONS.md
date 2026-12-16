# AlphaTradingEngine 完善建议（可执行版）

> 目标：将当前“可运行骨架”逐步升级为“可回测、可观测、可风控、可稳定运行”的交易系统。

## P0（优先级最高：先保证安全与稳定）

### 1) 风控前置与硬限制
- 在 `RiskManager` 增加**全局熔断器**：当日最大亏损、连续亏损次数、单策略最大回撤达到阈值即停止下单。
- 增加**仓位与杠杆上限**：按账户净值动态计算最大名义仓位，禁止超限委托。
- 增加**订单频率限制**：按策略、按交易对分别做每分钟下单上限，避免异常循环下单。

### 2) 订单状态机与幂等
- 为 `Execution` 层建立完整状态机：`NEW -> PARTIALLY_FILLED -> FILLED/CANCELED/REJECTED`。
- 使用 `clientOrderId` 做幂等，重试时确保不会产生重复下单。
- 对“网络超时但交易所已成交”场景做补偿查询（轮询 + websocket 对账）。

### 3) 配置与密钥治理
- 将 API Key 改为环境变量或密钥管理（禁止硬编码）。
- 建立统一配置结构（YAML/JSON），支持：策略参数、风控阈值、交易对名单、日志级别。
- 启动时校验关键配置缺失并快速失败（fail-fast）。

## P1（第二阶段：提升可维护与可验证）

### 4) 数据与事件总线增强
- 为 `EventBus` 增加主题/类型路由与背压保护，避免单个慢消费者阻塞全局。
- 对 MarketData 事件添加时间戳来源（交易所时间、接收时间、处理时间），便于延迟诊断。

### 5) 回测与仿真执行器
- 增加 `PaperExecution` / `BacktestExecution`，与实盘执行接口保持一致。
- 建立统一成交模型（滑点、手续费、最小成交量、最小价格步进）。
- 做“同一策略参数在回测与仿真结果一致性”校验。

### 6) 测试体系
- 单元测试：`Signal`、`RiskManager`、`Signer`、时间与精度处理。
- 集成测试：从行情输入到下单输出的端到端流程。
- 回归测试：固定历史样本 + 期望 PnL/交易次数区间。

## P2（第三阶段：工程化与运营能力）

### 7) 可观测性（Observability）
- 结构化日志（JSON）：每条订单、风控决策、策略信号都带 traceId。
- 指标监控：下单成功率、成交延迟、拒单率、策略收益曲线、最大回撤。
- 告警：风控触发、连接中断、数据延迟超阈值、异常重启。

### 8) 异常恢复与高可用
- 连接管理：断线重连、指数退避、心跳与会话健康检查。
- 本地持久化关键状态（未完成订单、持仓快照、策略状态），重启后自动恢复。
- 增加“安全停机”流程：先撤单、再落盘、最后退出。

### 9) 代码结构演进
- 将 `exchange` 适配层抽象为通用接口，为多交易所扩展预留能力。
- 拆分 `Strategy` 生命周期：`onStart/onMarketData/onTimer/onStop`，增强可测试性。
- 引入 `Result<T, Error>` 风格返回（或统一错误码），减少隐式失败。

## 里程碑建议（6 周）
- 第 1-2 周：P0 全部完成（风控硬限制 + 订单幂等 + 配置治理）。
- 第 3-4 周：P1 完成（回测/仿真执行器 + 基础测试覆盖）。
- 第 5 周：可观测性与告警。
- 第 6 周：异常恢复与一次全链路压测。

## 验收标准（Definition of Done）
- 连续运行 7 天无人工干预崩溃。
- 任意网络抖动下不出现重复下单。
- 风控阈值触发后 1 秒内停止新开仓。
- 回测与仿真关键指标偏差在预设阈值内。
- 关键指标与告警全部可视化。


## 当前进展（截至 2026-04-27）
- ✅ 已落地：`RiskManager` 增加订单频率限制（每分钟上限）。
- ✅ 已落地：`RiskManager` 增加连续亏损 / 日亏损熔断（circuit breaker）。
- ✅ 已落地：新增对应单元测试，覆盖风控阈值、熔断触发与重置。
- ✅ 已落地：`Execution` 输出真实成交回报（realizedPnL），并驱动风控记账。
- ✅ 已落地：风控阈值支持从 `config/risk.conf` 文件加载。
- ✅ 已落地：订单状态机（NEW/PARTIALLY_FILLED/FILLED）。
- ✅ 已落地：执行层状态快照持久化与重启恢复。
- ✅ 已落地：撤单 / 拒单状态（CANCELED / REJECTED）。
- ✅ 已落地：执行层与交易所成交回报对账（reconciliation）。
- ✅ 已落地：接入交易所 websocket 订单回报处理链路。
- ✅ 已落地：幂等重放保护（重复回报自动跳过）。
- ✅ 已落地：listenKey 自动续期机制。
- ✅ 已落地：连接陈旧检测与断线重连调度。
- ✅ 已落地：真实 websocket 连接器（CurlWebSocketConnector）。
- ✅ 已落地：断线后自动重连并重订阅用户流。
- ✅ 已落地：listenKey 失败后自动重新申请并无损切换。
- ✅ 已落地：切换期间缓冲队列与按序回放。
- ⏭️ 下一步建议：为回放链路增加容量告警和落盘持久化。



## Shared trend-grid execution note

Funding settlements that occur inside a 1-minute candle are applied at the next executable 1-minute open. Events earlier than the execution window or with no subsequent executable bar are rejected. Historical funding remains charged; this only resolves timestamp granularity.


## Grid-only OOS isolation

The shared tournament now adds G3_grid_only: it replays the same OOS minute bars, causal regime timeline, dynamic H1 range plans, funding events, fees, slippage and shared execution constraints, but suppresses trend-sleeve signals. This isolates the grid sleeve's standalone contribution and removes trend-sleeve competition for the shared risk budget. It is diagnostic only; it does not change G0/G1/G2.


Grid-only OOS report contract: G3_grid_only_trades.csv and G3_grid_only_folds.csv are required artifacts alongside G0-G2. The summary report must include G3 final equity, net return, drawdown, PF, costs, and consecutive losses.
