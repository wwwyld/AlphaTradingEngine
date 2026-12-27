# 第42轮：远程样本下载通道搭建与执行状态审计

日期：2026-12-24  
项目：AlphaTradingEngine / recursive-market-structure  
目标：绕过当前研究容器的DNS限制，通过GitHub Actions下载少量官方BTCUSDT USD-M样本，并回传可校验的artifact。

## 1. 本轮实际完成

新增远程下载工作流：
`.github/workflows/round41-binance-sample.yml`

新增远程样本审计脚本：
`tools/research/remote_binance_sample_audit41.py`

工作流拟下载的样本：
- Metrics：2026-06-24/25/26、2026-11-15/16/17；
- 5m Klines：与上述日期对应；
- FundingRate：2026-01月度文件；
- 每个ZIP同时下载官方`.CHECKSUM`并执行SHA256验证；
- 生成下载ledger、ZIP成员、CSV schema、行数、首末时间、重复时间戳和间隔分布；
- 以GitHub Actions artifact保存样本及审计结果，避免将行情原始文件直接提交到Git。

本轮脚本只使用Python标准库，减少runner依赖。

## 2. 本轮执行状态：工作流已入库，但尚无运行结果

工作流文件已在研究分支创建，GitHub API返回该workflow状态为active。
但是，针对工作流提交SHA查询到的push workflow runs为空；当前尚未观察到对应GitHub Actions run，也没有artifact ID。

因此：
- 不能声称GitHub runner已成功下载；
- 不能声称官方CHECKSUM验证通过；
- 不能声称metrics/kline/funding样本已被解析；
- 本轮没有生成任何伪造的数据质量数字。

工作流存在不等于工作流已执行。下一步需要确认该分支的Actions push触发是否实际启动；若未启动，需要通过仓库默认分支/PR流程启用工作流，或由有Actions运行权限的仓库维护者手动触发。

## 3. 为什么选这些日期

2026-06-24/25/26用于检查公开issue #491报告的Metrics时间窗口标记切换边界。
2026-11-15/16/17用于检查该issue后续报告的第二次切换边界。
每个日期同时取5m K线，以便将taker buy量重建的买卖比与Metrics的`sum_taker_long_short_vol_ratio`作窗口匹配。
2026-01 FundingRate月度样本用于确认原始归档字段和结算时间格式。

这组样本是边界诊断样本，不代表三年全量数据质量结论。

## 4. 已知数据治理风险

1. Binance Public Data issue #491报告Metrics在2026-06-25从结束标签变为开始标签，2026-11-16又被报告变回结束标签；不能按一个固定offset合并。
2. issue #484报告BTCUSDT 2023–2025 metrics存在缺失和重复时间戳；该issue提交者报告BTC缺333个预期时间戳和2个重复时间戳。
3. issue #558报告2026年12月部分2025年至2026年4月历史metrics文件重新发布，文件大小发生变化。
4. 官方README说明每个ZIP有对应`.CHECKSUM`，且归档可能因发现问题被更新。因此本项目必须保留下载时间、URL、官方checksum和实际SHA256。
5. Checksum只能证明下载文件与当时发布的checksum一致，不能证明数据完整、时间语义正确或历史信息在当时已可用。

## 5. 研究约束

- 不将Metrics行的create_time自动平移；
- 不静默去重或填补缺失；
- 不将FundingRate结算事件扩展为连续5m观测；
- 不把OI快照字段与taker flow字段假定为相同时间窗口；
- 不在文件级时间语义和point-in-time availability确认前运行行为增量模型；
- 远程下载artifact应保存为研究证据，不覆盖原始历史版本。

## 6. 下一步验收条件

只有满足以下条件才进入第43轮：
1. GitHub Actions出现真实成功或失败run ID；
2. 成功run产生artifact ID；
3. 下载artifact并核验所有ZIP及官方CHECKSUM；
4. 审计报告给出每个样本文件的真实schema、字节数、SHA256、行数和时间戳诊断；
5. 用K线主动买卖比对Metrics flow字段，分别验证2026-06和2026-11两段窗口；
6. Funding样本确认原生字段和calc_time语义。

**本轮结论：远程下载与审计执行路径已经写入仓库，但Actions尚未真正运行；数据样本审计仍处于阻塞状态。**
