# 第36轮：G40原始行情文件字段与行为研究数据可用性审计

日期：2026-12-24  
输入：`/tmp/round28/G40_price_bars_1m.csv`  
状态：已实际读取CSV并统计；仅做字段审计，不做行为因果推断。

## 1. 文件规模与时间范围

- 行数：1,578,240
- 列数：14
- 首条时间：2023-12-01 00:00:00 UTC
- 末条时间：2026-11-30 23:59:00 UTC
- `timestamp_ms`：1,578,240个唯一值，无空值；覆盖连续的分钟时间索引。
- 文件大小约180MB。

## 2. 实际字段

```text
timestamp_ms
trade_open, trade_high, trade_low, trade_close
mark_open, mark_high, mark_low, mark_close
mark_price_available
equity
liquidation_price
in_position
liquidation_triggered
```

字段解释必须遵循数据来源语义：
- trade_*：交易价格OHLC。
- mark_*：标记价格OHLC。
- mark_price_available：标记价格是否可用。
- equity、liquidation_price、in_position、liquidation_triggered：文件中的账户/模拟状态字段；不能将其解释为全市场参与者账户、真实市场持仓或全市场强平数据。

## 3. 实际缺失与取值审计

- `timestamp_ms`、trade OHLC、mark OHLC及上述状态字段均无空值（mark缺失由可用标志表达）。
- `mark_price_available=0`：2行；=1：1,578,238行。
- `in_position=0`：1,213,721行；=1：364,519行。
- `liquidation_triggered=0`：1,578,240行；该字段在本文件中没有正例。
- `equity`范围：105.323670044104 至 10,787.0213294207。
- `liquidation_price`范围：0 至 137,975.710386782。

## 4. 对行为金融研究的直接影响

当前文件没有以下字段：
- 成交量或成交笔数；
- taker buy/sell volume、主动买卖方向；
- OI、资金费率；
- 全市场/交易所强平量；
- order book深度或盘口失衡；
- 社交媒体、搜索注意力、情绪时间序列；
- 交易者身份或真实持仓成本。

因此：
1. 可用trade OHLC构造假设入场价队列，研究纯价格路径层面的成本区附近反应。
2. 不可将等权bar队列解释成真实持仓成本、真实被套人数或真实卖压。
3. 不可把文件中的`in_position`或`liquidation_price`解释成全市场持仓。
4. 不可用全程为0的`liquidation_triggered`研究市场强平。
5. H5注意力反馈需要额外获取并对齐外部数据；当前CSV无法识别注意力冲击或情绪传染。

## 5. 下一步约束

- 先以trade OHLC建立极简合成队列基线，明确每根bar等权只是分析约定。
- 队列特征必须在锚点时刻可计算；未来结果窗口不得回流到特征。
- 必须比较“距离/波动/趋势”基线与“加入合成队列密度”模型，按事件和时间块处理重叠。
- 若合成队列不能在时间外样本稳定提供增量解释，则停止该代理路线。
- 同时单独评估外部成交方向、OI/资金费率、强平、订单簿和注意力数据的获取可行性；不能以现有模拟账户字段代替。

## 6. 本轮结论

原始数据适合开展OHLC层面的合成成本队列探索，但不包含可直接观测的市场群体心理和真实持仓数据。研究设计必须保持这一边界。
