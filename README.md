# AlphaTradingEngine

面向 Binance USDT-M Futures 的模块化 C++17 交易引擎。当前重点是先完成安全、可验证的模拟交易闭环；**默认不进行真实下单**。

## 项目目标

- 标的：BTCUSDT
- 初始模拟权益：100 USDT
- 单笔风险预算：账户权益的 1%（目标值；动态仓位计算尚待完成并验收）
- 最大杠杆：1x（目标约束；需在账户/订单层完成统一校验）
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

**当前 PAPER 模式已接入 Binance 公共 REST 行情，但尚未达到可无人值守、可跨重启恢复的模拟实盘标准。**

1. PAPER 模式每 10 秒轮询 Binance 公共接口，获取 BTCUSDT 的 15m / 1h / 4h K 线和 mark price；按 Binance serverTime 排除尚未收盘的 K 线，并检查数据新鲜度。
2. 多周期趋势回调与突破策略已接入 PAPER 主循环；交易所 LOT_SIZE 的 minQty / stepSize 用于定仓。仓位计算按 1% 风险预算、1x 名义价值上限，并计入配置的手续费和滑点估算。
3. PAPER 成交由本地模拟 Broker 生成，默认 taker fee 5 bps、滑点 2 bps；它不是 Binance 撮合成交，也不包含真实盘口深度、资金费率和跳空损失。
4. 账户权益、现金、保证金、可用余额、已实现/未实现盈亏和手续费会输出到事件日志。
5. **账户账本和止损/止盈保护状态尚未持久化。** 为避免重启后把旧持仓误当成新开仓，程序发现已有 `runtime/paper_execution_state.csv` 时会拒绝启动 PAPER 循环；必须先人工核对并恢复/归档旧状态，不能直接删除文件掩盖未平仓风险。
6. 10 秒 REST 轮询并非 WebSocket 逐笔行情；止损/止盈由轮询时的 mark price 触发，快速跳价可能造成模拟成交偏差。
7. 当前尚未完成长时间运行、断网恢复、历史回测和真实网络环境下的端到端运行验收。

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
- PAPER 模式每 10 秒更新一次行情，按 Ctrl+C 停止；模拟成交只写入本地 PAPER 状态文件，不向交易所提交订单。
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

1. 实现 PAPER 账户账本、仓位、保护性止损/止盈和最后处理 K 线时间的原子持久化与重启恢复。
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

**验收状态：**以上代码已提交。当前 GitHub API 尚未返回该提交对应的 Actions 运行记录，因此不能宣称完整 CI 通过；定仓模块也尚未接入策略信号到模拟下单的完整链路。账户目前仍缺少手续费、资金费率、保证金占用和完整权益持久化闭环。

