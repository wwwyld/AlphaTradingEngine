# 第41轮：BTCUSDT行为数据归档样本审计与下载阻塞记录

日期：2026-12-24  
范围：Binance USD-M BTCUSDT metrics、5m klines、fundingRate。  
结论状态：**数据结构与质量风险已核验；当前执行环境无法完成ZIP下载，未伪称完成样本解析。**

## 1. 本轮实际执行情况

尝试访问以下官方归档样本：
- `data/futures/um/daily/metrics/BTCUSDT/BTCUSDT-metrics-2025-01-01.zip`
- `data/futures/um/daily/klines/BTCUSDT/5m/BTCUSDT-5m-2025-01-01.zip`
- `data/futures/um/daily/fundingRate/BTCUSDT/BTCUSDT-fundingRate-2025-01-01.zip`

当前研究执行环境的DNS解析失败（`Temporary failure in name resolution`）；网页访问工具也不能读取ZIP二进制文件。因此本轮没有得到实际下载文件、文件大小、SHA256或样本行数。不能将这些文件路径的存在当作下载成功。

## 2. 本轮发现的官方归档质量风险

### 2.1 Metrics有缺失和重复时间戳报告

Binance Public Data仓库issue #484记录了BTCUSDT和ETHUSDT 2023–2025 USD-M metrics归档的时间序列缺口与重复：
- BTCUSDT报告期内缺少333个预期5分钟时间戳；
- 存在2个重复时间戳；
- 报告列举的缺口包括2024-02-16一段较长中断，以及2025-07-21/22的若干缺口。

这是公开issue提交者的可复现审计结果，不是Binance官方确认的完整缺陷清单；但足以要求我们逐文件独立检查，不能直接拼接训练。  
来源：https://github.com/binance/binance-public-data/issues/484

### 2.2 Metrics历史文件可能被追溯重发

仓库issue #558记录，2026年12月早期，2025年至2026年4月的一批已发布metrics文件被重新发布；报告观察到多数重发文件大小增加。仓库README也说明归档文件可能因发现问题而更新。  
来源：
- https://github.com/binance/binance-public-data/issues/558
- https://github.com/binance/binance-public-data

因此数据版本必须固定SHA256和下载日期。仅记录“BTCUSDT 2025-01-01”不足以唯一确定研究输入。

### 2.3 Metrics字段语义仍有时间戳/单位疑问

仓库issue #509提出了历史metrics的OI单位、create_time代表的观察区间、与REST接口时间戳关系、历史回填和文件修订溯源问题。该问题仍属于待厘清的公开讨论，不能据此自行推断所有年份的时间戳都应平移5分钟。

**研究规则：保留原始create_time；未得到有效日期范围内的权威定义前，不做时间平移，不把记录自动当作锚点时刻可用。**

来源：https://github.com/binance/binance-public-data/issues/509

### 2.4 历史订单簿不能替代为真实L2

仓库issue #371的维护者回复称，历史L2数据及下载脚本已不再提供，USD-M bookTicker历史也只到2024-03-30。它不支持重建三年连续的真实深度订单簿。  
来源：https://github.com/binance/binance-public-data/issues/371

## 3. K线数据的可用字段

Binance Public Data README说明USD-M Futures Kline归档字段包含：
- open time、OHLC；
- base volume、quote volume；
- close time、number of trades；
- taker buy base volume、taker buy quote volume。

因此5m K线足以先研究成交参与度和主动买入量占比。只有在字段单位核验后，才可以计算：
`主动卖出量近似 = 总成交量 - taker buy量`。

来源：https://github.com/binance/binance-public-data

## 4. 本轮新增的可复现审计工具

脚本：`tools/research/binance_archive_sample_audit41.py`

输入本地ZIP文件后会输出：
- 文件字节数与SHA256；
- ZIP成员名、CSV字段名、行数；
- 时间戳解析失败数、首末时间；
- 重复时间戳行数；
- 时间间隔分布和非5分钟间隔数；
- 对metrics明确提示不擅自平移create_time；
- 对funding明确不把结算事件当成连续5分钟数据。

脚本不会自动去重、插值、平移时间戳或填充缺失。这样做是为了让数据缺陷暴露出来，而不是在预处理阶段被掩盖。

运行示例：

```bash
python tools/research/binance_archive_sample_audit41.py \
  --metrics-zip BTCUSDT-metrics-2025-01-01.zip \
  --klines-zip BTCUSDT-5m-2025-01-01.zip \
  --funding-zip BTCUSDT-fundingRate-2025-01-01.zip \
  --output round41_archive_audit.json
```

## 5. 下一步的数据质量闸门

拿到文件后按以下顺序：
1. 对每个ZIP及官方CHECKSUM做SHA256验证，并保存原始文件，不覆盖旧版本。
2. 单独解析metrics、klines、fundingRate，确认字段、单位和时间戳。
3. 按5分钟网格核验metrics缺失、重复、异常间隔；不得静默修复。
4. 与同一日期5m K线比对边界，明确metrics观测时间和发布时间的区别。
5. Funding按结算时间做as-of对齐，只允许在结算信息真实可用之后进入特征。
6. 只有通过质量闸门的数据才能进入行为模型。

## 6. 结论

当前最重要的不是立刻建心理模型，而是确保行为数据没有时间错位和历史修订污染。Metrics很有研究价值，但公开审计已经提示它存在时间序列完整性与溯源风险。

**本轮没有完成真实下载，这是执行环境网络限制，不是数据源不存在。** 下一步需要在具备外网下载能力的环境取得官方样本，再运行第41轮脚本生成可核验的真实审计结果。

## 7. 关键补充：Metrics create_time 至少出现两次规则切换

继续审阅Binance Public Data issue #491的完整讨论后，发现第41轮原报告对时间戳风险描述还不够具体：

- 2026-06-24及之前：提交者报告的旧规则为区间结束标记；当天文件的标签范围为00:05至次日00:00。
- 2026-06-25起：提交者报告切换为区间开始标记；当天文件标签范围00:00至23:55。存量快照字段与taker flow字段代表的实际窗口也随之变化。
- 2026-11-16起：后续评论又报告切回区间结束标记，但标签范围仍为00:00至23:55，因此仅凭每日首末时间无法识别规则；评论者通过与5m K线taker buy/sell比值交叉匹配发现变化。
- 过渡点可能出现相邻日文件同一00:00标签、但值不同；另有个别时间戳偏离整5分钟网格的报告。

以上均为公开issue贡献者的实测报告和讨论，不是Binance已发布的正式兼容性规范。它们足以证明：不能将一个统一的create_time解释套用到整个历史时期，也不能只凭时间标签推断观测窗口。

来源：https://github.com/binance/binance-public-data/issues/491

### 对研究管线的强制修正

1. 至少把Metrics历史分为2026-06-25前、2026-06-25至2026-11-15、2026-11-16起三个待验证区间。
2. 对每个文件独立保存原始ZIP、SHA256、Last-Modified/下载时间和原始CSV。
3. 用`sum_taker_long_short_vol_ratio`与同区间K线的`taker_buy_volume / (volume - taker_buy_volume)`交叉比对，确定flow窗口；不能仅用create_time标签决定。
4. OI和多空比例属于快照字段，必须独立核验观测时点；不能把taker flow字段的窗口规则直接套到快照字段。
5. 对同标签冲突行保留两条原始记录并标记来源文件，不允许静默去重。
6. 对2026-11-16以后，即使首末标签范围与此前相同，也必须做内容级对照，不得按日期边界自动套用旧规则。

## 8. Funding归档路径与解析方式更正

FundingRate归档应使用月度路径，而不是假设每日ZIP；解析时应保留归档原生表头，不应强制套用无表头的K线列结构。审计脚本已修正为自动识别fundingTime/funding_time/calc_time等可能时间列，并对Metrics和Funding保留原始表头。

## 9. 最终状态

本轮已完成：
- 官方/公开归档结构和风险调查；
- 本地ZIP审计脚本；
- 公开历史缺失/重复、回溯重发和时间标签变更风险记录。

本轮未完成：
- 官方ZIP真实下载；
- 本地SHA256核验；
- 实际样本schema和时间序列统计。

当前网络环境无法DNS解析，故不得声称已完成样本数据审计。下一步需要在有外网的执行环境下载官方ZIP，再逐文件跑审计脚本。