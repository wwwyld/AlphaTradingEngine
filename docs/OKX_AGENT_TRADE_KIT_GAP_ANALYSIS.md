# AlphaTradingEngine vs OKX Agent Trade Kit 对比与迁移计划

> 参考仓库：`https://github.com/okx/agent-trade-kit`
> 目标：先做差异评估，明确“能借鉴什么、如何落地到当前 C++ 交易引擎”。

## 1. 定位差异（先统一预期）

- **AlphaTradingEngine**：C++ 交易引擎骨架，当前重心在“策略执行链路 + 风控 + Binance 永续接入”。
- **OKX Agent Trade Kit**：TypeScript 工具套件，重心在“AI Agent 可调用交易能力（MCP + CLI）”，覆盖面非常广（market/spot/swap/futures/option/account/earn/bot/news/smartmoney）。

结论：两者不是同类产品；前者是“撮合下单执行内核”，后者是“面向 AI 的交易接口层”。最佳方案不是照搬，而是**吸收其工具化能力、配置体系、可观测性和安全控制设计**。

---

## 2. 架构对比

## 2.1 AlphaTradingEngine（当前）

主链路：

`MarketData -> Strategy -> Signal -> Risk -> Execution`

当前代码结构（摘要）：
- `include/core` / `src/core`：事件总线、引擎、风控、执行等核心能力。
- `include/exchange` / `src/exchange`：Binance client、futures API、user stream、websocket 连接。
- `include/strategies` / `src/strategies`：策略实现（如 FundingRateStrategy）。

## 2.2 OKX Agent Trade Kit（参考仓库）

核心结构：
- `packages/core`：共享 client 与工具基座。
- `packages/mcp`：MCP server，对 AI 暴露工具。
- `packages/cli`：命令行入口与子命令体系。
- `skills/`：预置 agent skill 指令集。

关键特征：
- 模块化工具注册与命名约定。
- CLI 与 MCP 同源能力映射。
- read-only 模式、模块过滤、诊断命令、审计/错误可观测。

---

## 3. 能直接借鉴的能力（高价值）

## 3.1 统一“能力面”描述（Discoverability）

参考仓库将交易能力拆成可发现模块（market/swap/account...），并提供清晰帮助体系。

建议在 AlphaTradingEngine 增加：
- **能力清单注册表**（策略、数据源、执行器、风控规则）。
- `--help` / `--list-*` 风格输出（哪怕先是本地 CLI 工具）。
- 统一命名规范（如 `risk.max_daily_loss`, `exec.place_order`）。

## 3.2 安全控制分层

参考仓库支持 `--read-only` 和模块级开关。

建议落地：
- 新增**运行模式**：`paper`, `shadow`, `live_readonly`, `live_trade`。
- 在 Execution 前再加一层 `TradePermissionGate`：
  - 非 `live_trade` 全部拒绝写操作。
  - 记录拒绝原因和 traceId。

## 3.3 配置治理（多 profile）

参考仓库有 profile 配置与 init 体验。

建议落地：
- 配置拆分为：`config/{profile}/engine.conf`、`risk.conf`、`exchange.conf`。
- 支持 `--profile dev|paper|live`。
- 启动校验配置完整性（缺失即 fail-fast）。

## 3.4 可观测与诊断

参考仓库在测试和 diagnose 方向做得很完整。

建议落地：
- 新增 `diagnose` 子命令：
  - API key/权限检查
  - 时钟偏移检查
  - websocket 连通性检查
  - 下单最小单位/步进校验
- 统一错误结构体：`code`, `message`, `endpoint`, `traceId`, `timestamp`, `retryable`。

## 3.5 测试策略

参考仓库具备大量命令/路由/契约测试。

建议落地：
- 补齐“事件契约测试”：保证 `MarketDataEvent -> Signal -> OrderIntent` 字段稳定。
- 补齐“命令语义测试”：例如撤单、重试、幂等 key 逻辑。
- 增加 `smoke` 场景脚本（paper mode）。

---

## 4. 不建议直接照搬的部分

- **MCP server 全量实现**：当前阶段会稀释引擎稳定性建设；建议放在 P2/P3。
- **跨 10+ 业务模块覆盖**：当前引擎聚焦 Binance Futures，先纵深做稳，再横向扩展。
- **TypeScript 工程组织方式**：可借鉴思想，但无需机械映射到 C++ 目录。

---

## 5. 建议迁移路线（分阶段）

## Phase 0（1~2 周）：接口与配置治理

1. 引入 `profile` 概念与配置加载器升级。  
2. 增加运行模式（paper/shadow/live_readonly/live_trade）。  
3. 在 Execution 前增加写权限闸门。  

**验收**：非 `live_trade` 下任意下单请求被拒绝并产生日志。

## Phase 1（2~3 周）：诊断与可观测

1. 增加 `diagnose` 命令（连通性、权限、参数合法性）。  
2. 错误模型标准化（含 traceId 与 retryable）。  
3. 指标埋点：下单延迟、拒单率、风控触发次数。  

**验收**：故障定位可在 5 分钟内完成“定位到模块 + 原因类别”。

## Phase 2（2~4 周）：能力发现与自动化测试

1. 增加能力注册表与 `list capabilities`。  
2. 契约测试 + smoke test + 回归样例。  
3. 形成最小运维手册（启动/回放/恢复）。  

**验收**：核心流程变更不再破坏既有策略输入输出契约。

## Phase 3（可选）：Agent 接口层

1. 在引擎外侧封装轻量 CLI（先只读命令）。  
2. 再评估 MCP 适配（优先 market/account/risk 查询）。  

**验收**：AI 可安全调用只读工具，不触发真实交易写操作。

---

## 6. 立即可执行的任务清单（建议本周）

- [ ] 定义 `RunMode` 枚举并接入 `Engine` 启动参数。  
- [ ] 增加 `TradePermissionGate` 并挂到 `Execution` 前。  
- [ ] 扩展 `RiskConfigLoader` 支持 profile 路径。  
- [ ] 新建 `diagnose` 框架（先做 websocket + key 权限两个检查）。  
- [ ] 统一错误对象与日志字段（至少包含 traceId）。

---

## 7. 总结

这次参考的正确姿势是：
- **保留 AlphaTradingEngine 的执行内核定位**；
- **吸收 OKX Agent Trade Kit 的“工具化、安全闸门、诊断、配置 profile、测试契约”方法论**；
- 按分阶段路线落地，先安全稳定，再 agent 化扩展。

