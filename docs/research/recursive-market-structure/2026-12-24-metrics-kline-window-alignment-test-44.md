# Round 44 — Binance Metrics 与 Kline 五分钟窗口对齐审计

日期：2026-12-24  
分支：`research/recursive-market-structure`  
执行：GitHub Actions run [51469763709](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51469763709)  
执行结论：success

## 1. 研究问题

Round 40–43 已确认 Binance USD-M Futures 官方归档可下载，且 Metrics 文件包含 `sum_taker_long_short_vol_ratio`，5m Kline 文件包含总成交量和 taker buy base volume。

在把这些字段接入三年行为研究前，必须先回答：Metrics 的 `create_time` 与 Kline 的 `open_time` 是否代表同一个五分钟窗口？如果直接按相同时间戳 join，会错配窗口。

## 2. 数据与可复现性

从 Binance 官方归档下载 6 天 BTCUSDT 样本：
- 2026-06-24、06-25、06-26
- 2026-11-15、11-16、11-17

每一天各下载一个 Metrics ZIP 和一个 5m Kline ZIP，共12个数据文件；每个文件的官方 `.CHECKSUM` 均下载并通过 SHA256 校验。每个 Metrics 文件288行，每个 Kline 文件288根有效K线。

工作流、分析脚本和Artifact：
- Workflow: `.github/workflows/round44-metrics-kline-alignment.yml`
- Script: `tools/research/metrics_kline_window_alignment44.py`
- Artifact: [round44-metrics-kline-alignment-51469763709](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51469763709/artifacts/17720038818)

## 3. 对齐实验

对每个 Metrics 时间戳，分别尝试匹配 Kline 的 `open_time` 偏移：
- -600000 ms
- -300000 ms
- 0 ms
- +300000 ms
- +600000 ms

Kline 派生比率：
`taker_buy_base_volume / (total_base_volume - taker_buy_base_volume)`

比较时对两个比率取自然对数，再计算 Pearson 相关系数和平均绝对对数误差。该实验是字段/时间戳对齐检查，不是预测实验。

## 4. 结果

六个抽样日期都出现相同模式：

| 对齐方式（Kline open_time 相对 Metrics create_time） | 对数比率相关系数 | 平均绝对对数误差 |
|---|---:|---:|
| -300000 ms（前移5分钟） | 0.9997085–0.9999493 | 0.001548–0.002467 |
| 0 ms（同时间戳） | 0.0443–0.1726 | 0.4231–0.5472 |

在 -300000 ms 对齐时，六天的相关系数都接近1，误差非常小；同时间戳匹配则明显不吻合。相邻的其他偏移也没有呈现同样的一致匹配。

## 5. 当前可以得出的结论

1. 对这六个样本日，Metrics 的 `create_time` 与 Kline 的 `open_time` 存在稳定的5分钟时间标签偏移：Metrics 时间戳对应的比率，和 `open_time = create_time - 5 minutes` 的K线派生买卖比率高度一致。
2. 不能直接用相同时间戳连接 Metrics 与 Kline；这样会错配五分钟窗口。
3. 该结果为后续构建主动买卖压力/成交参与特征提供了可复核的窗口映射候选。

## 6. 限制与下一步

- 目前只审计了6个抽样日期，不能自动推广到所有年份、所有归档版本。
- 这验证的是数值和时间标签的对应关系，不等于完整确认 Binance 对 `create_time` 的官方业务语义。
- Metrics 字段不是交易者心理测量；taker flow 是实际成交行为代理，但仍不能单独识别恐惧、贪婪或羊群心理。
- 下一轮应跨月份、跨年份抽样复验，并核对官方字段说明/边界日期；通过后再考虑批量获取历史 Metrics，不能先把数据直接灌入模型。

**结论等级：** 六个抽样日期上的强一致时间对齐证据；尚不是全历史范围的schema语义认证，也不是因果或交易信号证据。
