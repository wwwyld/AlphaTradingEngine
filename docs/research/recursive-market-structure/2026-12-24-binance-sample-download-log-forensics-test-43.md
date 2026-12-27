# 第43轮：Binance 样本下载日志取证与审计器修正

日期：2026-12-24  
项目：AlphaTradingEngine / recursive-market-structure  
范围：GitHub Actions run 51467827427、51467930695；第二次运行 head SHA `5e1b82b8bdd9aac15664c5956c369277ad9261fa`

## 1. 本轮纠正了什么

第42轮报告曾写“没有观察到 Actions run”。该结论不准确。重新查询完整 Actions runs 后，确认下载工作流实际运行了两次，均进入下载步骤并完成所有样本下载及官方 SHA256 校验；两次失败发生在审计步骤末尾，而不是网络下载阶段。

最近一次：
- Run: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51467930695
- Job: `download-and-audit`
- Job ID: `159049480138`
- 下载步骤：success
- 审计步骤：failure
- Artifact 上传：skipped

失败根因是 workflow 执行了：
`cp /tmp/round41-data/download-ledger.tsv /tmp/round41-data/`
源文件与目标文件相同，`cp` 返回 exit code 1。审计脚本此前已完成运行并打印了审计JSON。该失败属于工作流脚本错误，不是 Binance 下载失败。

## 2. 实际下载与校验结果

共下载 13 个官方 ZIP：6 个 Metrics 日文件、6 个 5m Kline 日文件、1 个 FundingRate 月文件。日志显示每个 ZIP 均取得 HTTP 200，配套 `.CHECKSUM` 均存在，`sha256sum -c` 均返回 OK。

### Metrics

六个日期：2026-06-24/25/26、2026-11-15/16/17。
- 每日 288 行；
- schema：
  `create_time, symbol, sum_open_interest, sum_open_interest_value, count_toptrader_long_short_ratio, sum_toptrader_long_short_ratio, count_long_short_ratio, sum_taker_long_short_vol_ratio`
- 六个文件均为 0 时间戳解析失败、0 重复时间戳；
- 首末时间均为当天 00:00 至 23:55 UTC，间隔均为 300 秒；
- 样本没有出现缺失5分钟槽位。

这确认归档包含 OI、名义OI、账户/大户多空比例及 taker long/short volume ratio 字段。字段名可用于描述其发布内容，但尚不能单凭字段名确认每一列的精确统计窗口和可用时刻。

### 5m Klines

六个日期与 Metrics 对齐。
- 六个 ZIP 均 HTTP 200，官方 checksum 校验成功；
- 原始 CSV 每文件 289 行；审计日志出现 1 个时间戳解析失败，且有效时间戳覆盖当天 00:00 至 23:55 UTC。
- 取证显示该解析失败来自 CSV 表头被旧审计器当成数据行；因此原先报告的“1 duplicate”是旧代码把解析失败行也计入重复数造成的假象，不应解释为真实重复K线。
- 已修正审计器：识别 `open_time` 表头并排除表头行；重复数现在只对成功解析的时间戳计算。
- 这项修正已经提交并回读，但尚未在新的 Actions run 中重新执行。

Kline 字段按标准12列结构读取，包含成交量、成交笔数、taker buy base volume、taker buy quote volume。下一步需要实际逐行比较 Kline taker-buy 推导值与 Metrics ratio，不能仅凭字段相似认定时间窗口相同。

### FundingRate

官方月文件：
`BTCUSDT-fundingRate-2026-01.zip`
- HTTP 200；ZIP 965 bytes；
- SHA256：`fcdc796484f395830d418588a34a26baed8849dbef0ff2b56173247e493ff51f`
- 官方 checksum 匹配；
- 93条数据；
- schema：`calc_time, funding_interval_hours, last_funding_rate`
- 时间戳解析失败0、重复0；
- 首末时间：2026-01-01 00:00:00.008 UTC 至 2026-01-31 16:00:00.009 UTC。

注意：本次真实归档字段是 `calc_time`，不是此前假设的 `fundingTime`。在核对官方字段语义前，不把 calc_time 直接称为结算时刻，也不把 funding rate 扩展成连续5分钟变量。

## 3. 工作流和审计器修复

- Workflow 已删除导致失败的 self-copy 命令，提交：`0bbc6a730445c993b9f199cbd9efb163709c8ac1`。
- 审计器已修复 Kline 表头处理和重复计数，提交：`b7aa09838b5c68b11b77171b3b1e8858d9cf5e27`。
- 两个文件均已通过 GitHub fetch 回读确认。
- 由于本次 GitHub 文件提交后的 push 没有产生新的 workflow run（该连接未提供 workflow_dispatch 写动作），修复后的工作流与审计器仍待重新执行。
- 失败 run 没有上传 artifact；目前只有 Actions 日志保留了审计输出，没有可下载的原始 ZIP artifact。

## 4. 重要结论与限制

1. 网络下载能力已被真实验证，不再是当前阻塞点。
2. 13个 ZIP 的官方 checksum 全部通过，足以证明下载文件与当时配套 checksum 一致；不代表数据语义正确或历史版本不可变。
3. Metrics 六个日样本的时间戳连续，但“连续”不能证明标签是窗口开始还是窗口结束。必须通过同时间段 Kline 主动买卖数据做内容级匹配，并分别检查两个边界。
4. Funding 文件的真实字段是 calc_time，需查证语义。
5. 未取得 artifact，未完成逐行 Metrics/Kline 对齐，未做行为增量预测测试；本轮不能宣称心理状态或行为变量已被验证为价格状态转移原因。

## 5. 下一步验收

- 由有 Actions 手动运行权限的仓库维护者在 Actions 页面手动运行 `Round 41 Binance archive sample download` 工作流，分支选择 `research/recursive-market-structure`；
- 验证修复后 run 成功并产生 artifact；
- 下载 artifact，复核 ZIP SHA256、CSV 表头、行数、时间戳；
- 对 Metrics `sum_taker_long_short_vol_ratio` 与 Kline `taker_buy_base_asset_volume` / 总成交量构造的比值进行同窗口与相邻窗口匹配；
- 只有窗口语义通过后，才建立 as-of 合并数据集并进入下一轮前向增量测试。
