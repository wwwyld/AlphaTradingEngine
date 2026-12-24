# G29 设计门禁：G26 + 递归状态 + 群体结构

状态：设计已建立；群体数据的严格 point-in-time（PIT）资格尚未通过，禁止将未验证字段接入交易决策或三年正式打擂。

## 1. A/B/C 实验定义

- A：G26 原版。
- B：G26 + G28 递归状态算法。
- C：G26 + G28 递归状态算法 + G29 群体结构算法。

G29 必须以 G28 的信号和执行结果为基线，只允许在既定接口上提供额外的风险状态/风险倍率信息。不得重写 G26 入场、止损、止盈、网格、仓位或撮合逻辑；不得增加杠杆或风险预算。

## 2. “群体结构”的当前研究定义

本分支将“群体结构”暂按交易者群体持仓构成及群体间分歧定义，而不是价格K线的父子级分形结构。候选观测量来自 Binance USDⓈ-M Metrics：

1. 全体交易者多空账户比（global account ratio）：按账户数量统计。
2. 顶级交易者多空账户比（top-trader account ratio）：按账户数量统计，官方定义的人群为按保证金余额排序的前20%。
3. 顶级交易者多空持仓比（top-trader position ratio）：按持仓数量统计，同属顶级交易者人群。

账户比与持仓比不是同一个量。比值大于1只表示分子侧大于分母侧，不是百分比，也不直接代表买卖订单流、净敞口、交易意图或心理状态。

## 3. 当前数据审计结论与阻断项

研究目录 Round 61–73 已经区分了指标语义、字段映射、时间戳、数据可用时间和行为关系。当前可确认的边界：

- 官方文档能够解释三类 endpoint 的统计口径。
- 三个 Metrics 历史归档列与 REST 字段的一一对应关系尚未完成逐行核验。
- 历史归档时间戳是否始终表示同一5分钟区间结束时刻，尚未完全认证。
- 每条历史观测在当时最早何时公开可用（availability time）尚未认证。
- Round 73 的 pre-transition lead/placebo 检验仍标记为待执行。
- 既有账户/持仓比差异研究属于描述性研究，不能推出因果、心理或交易优势。

因此，当前不能把这些指标回填到三年历史回测的同一时间戳后就视为当时可见。也不能用 archive 的 candle timestamp 代替真实 availability timestamp。

**硬门禁：在字段映射、时间语义、历史可用时间和原始数据完整性全部通过前，G29 群体特征必须关闭；C组不得发布正式收益结果。** 可先做无交易影响的影子计算/数据审计，但不能将其伪装成有效策略实验。

## 4. 数据契约

每条观测至少包含：

- symbol
- metric_kind（global_account / top_account / top_position）
- ratio
- period_start / period_end
- observed_at
- available_at
- source_endpoint
- archive_object_id / archive_sha256
- mapping_validation_status
- availability_validation_status

在决策时刻 t，特征构建器只能返回满足 available_at <= t 且两项验证状态均为 PASS 的观测。三类指标必须使用相同的 period_end；不得把不同5分钟区间的最新值拼成一条群体分歧特征。若最新区间不完整，只能回退到仍在显式 max-age 范围内的最近一个完整共同区间。缺失、过期、来源不明或验证失败时必须返回 unavailable，不得前向填充未知时长，不得回看修正值。

## 5. G29 算法假设（预注册，待数据门禁通过后验证）

G29 不预设“多数人做多就做空”，也不把某一群体称为聪明钱。先检验群体构成是否对 G28 已识别的状态转移风险提供增量信息。

候选特征只从已验证观测生成：

- 各群体 log-ratio：log(ratio)；
- 群体间分歧：顶级账户与全体账户、顶级持仓与顶级账户之间的差；
- 群体变化速度：仅使用已完成区间的差分；
- 分歧持续性：固定窗口内的持续时间/变化方向，不使用未来确认；
- 数据新鲜度：观测可用时间距决策时刻的时长。

首轮不搜索大量阈值，不使用复杂高维模型。先建立简单、可解释、按时间滚动训练的群体状态分类器，并比较：

1. 只用 G28；
2. G28 + 全体账户结构；
3. G28 + 顶级账户/持仓结构；
4. G28 + 群体间分歧。

必须采用严格滚动时间外验证、按事件/时间块处理重叠样本，并报告每折样本数、校准、AUC/PR-AUC及增量指标。若只有排序能力而无校准，输出不得称为概率。

## 6. 与 G28 的组合接口

组合顺序固定：

1. G26 生成原始交易信号。
2. G28 生成递归状态风险判断。
3. G29 读取同一决策时刻可用的群体结构特征，并评估其对 G28 风险判断的增量。
4. 最终 overlay 只能维持、降低风险或拒绝新增趋势风险；不得反向开仓，不得提高 G28/G26 风险，不得修改网格机制。
5. G29 数据不可用或模型未训练成功时，严格回退到 G28，保持 G28 的 allow/riskMultiplier 原值，记录 fallback 计数。G29 不得修复、重解释或放大 G28 的风险输入。

首轮组合实验建议采用嵌套消融：A、B、C。C 与 B 的唯一差异必须是 G29 overlay。所有组共享相同的1m执行数据、15m决策边界、资金费、手续费、滑点、初始资金、风险与杠杆约束。

## 7. 通过门禁后的验收

- 数据：逐行 REST/归档核验、官方 checksum、时间戳语义、availability contract。
- 因果性：每个特征记录最大输入时间；断言不得晚于决策时刻。
- 回退：缺数据/过期/映射失败/指标区间错位时，G29 overlay 必须原样返回 G28 的 allow 与 riskMultiplier；正式回测要求 B/C 逐笔账本一致（包括网格、止盈止损和执行成本）。
- 影子验证：G29 先输出状态和建议风险倍率，但不影响订单；审计信号覆盖率、状态分布和时间外稳定性。
- 正式打擂：只有数据门禁和影子验证通过后，才运行三年30折 A/B/C。报告总收益、最大回撤、PF、交易数、胜率、费用、滑点、资金费、风险拦截/降风险次数、每折增量及行情状态分层。
- 负结果保留，不允许按测试期表现反向挑阈值。

## 8. 已实现的 C++17 安全接口

- `CrowdStructureFeatureBuilder.h`：只接受通过字段映射与可用时间验证的观测；要求三类指标具有共同 period_end；按显式 max-age 选择最新完整共同区间。
- `CrowdStructureRiskOverlay.h`：G29 只能保持、降低或否决 G28 的趋势风险；数据无效、模型无效或建议风险倍率超出 [0,1] 时，原样回退 G28 的 allow/riskMultiplier。
- 对应测试覆盖未来数据、未验证字段、过期数据、无效比值、哈希错误、symbol 混用、区间错位、最新共同区间回退，以及风险上限/精确回退。
- 当前仍是接口与门禁，不代表真实群体预测模型已训练或 C 组已开始交易回测。

## 9. 当前决策

G29 分支先落地数据契约、因果性门禁和回退测试，再实现交易 overlay。现阶段不把未经验证的 Metrics 历史字段接入 C 组正式回测。若群体指标最终无法证明 point-in-time 可用，则 C 组应判定为不可进行严格历史比较，而不是通过猜测时间戳强行跑出一个数字。


## Round 73/74 research consequence

The selected 72-date lead/placebo study found elevated absolute pre-onset path movement in the composite ratio feature, but its endpoint net-change statistic was inconclusive. A secondary signed-direction diagnostic on the same 82 matched pairs found 44/82 direction hits (53.7%, Wilson 95% CI 42.9%–64.0%), versus 50/82 (61.0%) in matched controls; paired exact McNemar p=0.441. This is not evidence of directional edge. Yearly direction accuracy also fell from 69.2% in 2024 to 46.2% in 2025 and 46.7% in 2026.

**Design decision:** do not use the current composite G feature to choose long versus short. At most, test absolute path/disagreement as a non-directional transition-instability or risk-context feature, and only after PIT data validation plus independent rolling OOS validation. This evidence is selected-sample exploratory research, not a production threshold or a profitable overlay.


## Round 75 — non-directional risk-context test

A frozen-threshold time split was run on the same 82 Round73/74 matched pairs: 2024 (26 pairs / 15 dates) selected the threshold; 2025–2026 (56 pairs / 32 dates) were held out. Absolute path variation of G over the 30m-to-5m pre-onset window achieved OOS AUC 0.670 (date-bootstrap 95% CI 0.562–0.776) and balanced accuracy 64.3% (95% CI 55.7%–72.7%). The simpler endpoint absolute net change achieved AUC 0.580 (95% CI 0.467–0.691) and balanced accuracy 51.8% (95% CI 42.1%–61.6%). Year split: 2025 path AUC 0.599 / balanced accuracy 55.8%; 2026 AUC 0.701 / balanced accuracy 71.7%.

This is a modest non-directional separation result, not a tradable alert or return. It reuses the same selected events/controls, and 2025 is weak. The threshold training sample is small. It is not independent validation. Do not activate it in G29. Carry forward only as an exploratory transition-instability/risk-context candidate, pending fresh continuous data, rolling year splits, a new event census, PIT field/availability certification, and G28-vs-G29 ablation. Reproduction: workflow [51617544080](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51617544080), artifact 17781391276.


## Round 76 — component decomposition

The same 82 matched pairs were decomposed into seven candidate component paths. Thresholds were fitted on 2024 only (26 pairs) and frozen for 2025–2026 (56 pairs / 32 dates). The strongest point estimate was the absolute path of the top-trader position/account gap: OOS AUC 0.690 (date-bootstrap 95% CI 0.583–0.790), balanced accuracy 65.2% (95% CI 56.5%–73.8%). The cohort-disagreement norm was AUC 0.686; composite G was AUC 0.670. The year split remains uneven: position/account gap AUC/BAcc was 0.623/55.8% in 2025 and 0.708/73.3% in 2026.

This decomposition is exploratory and has seven-way multiple-comparison risk; the selected 82 events are the same sample as prior rounds, and the 2024 threshold training set is small. No feature is promoted to production. Carry the position/account gap path as a leading hypothesis only, pending fresh continuous data, rolling splits, multiple-comparison control, PIT certification, and an ablation against G28. Reproduction: workflow [51618172015](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51618172015), artifact 17781670804.


## Official USDⓈ-M API semantic constraints

Binance's official USDⓈ-M Futures Market Data documentation defines the candidate series as follows (documentation reviewed 2026-12-24):

- `globalLongShortAccountRatio`: account-count long/short ratio for all traders.
- `topLongShortAccountRatio`: account-count ratio for top traders; Binance defines this cohort as the top 20% of users by margin balance, with each account counted once.
- `topLongShortPositionRatio`: long/short position-size ratio for that same top-trader cohort, not an account count.
- The response `timestamp` is the end time of the measurement period.
- The three endpoints expose only the latest 30 days. The two top-trader endpoints require an `X-MBX-APIKEY` header.

Official source: https://developers.binance.info/en/docs/catalog/core-trading-derivatives-trading-usd-s-m-futures/api/rest-api/market-data

**Implication:** a full 2024–2026 row-by-row REST reconciliation is not available through these current endpoints. A recent-window comparison can check the archive column-to-endpoint mapping only for recent observations. It cannot prove historical publication time or whether an observation was available to a strategy at its historical decision timestamp. PIT certification therefore needs separate publication-time evidence (for example, contemporaneous official snapshots or verifiable archive publication metadata), and must not infer availability from `create_time` alone.


## Round 77 — continuous-census decision

The 2024-01-01 to 2026-12-17 continuous archive census downloaded all 1,082 daily Metrics/5m-kline pairs and verified 2,164 publisher checksums. It produced 311,400 aligned rows, 3,825 confirmed price-state transitions, and 1,337 matched event/control pairs across 787 dates. Matching scales and feature thresholds were frozen on 2024; 2025–2026 supplied 901 OOS matched pairs across 529 dates.

OOS AUC was only 0.625 for the position/account gap, 0.626 for composite G, and 0.627 for the cohort-disagreement norm. Balanced accuracy was 57.3%, 57.7%, and 58.2%, respectively. The position/account gap threshold had only 30.2% sensitivity; the norm reached 61.0% sensitivity but specificity fell to 55.3%. This is materially weaker than the 72-selected-date Round76 result and shows that the selected-date estimate was optimistic.

**Decision:** do not activate G29 and do not integrate these crowd features as an independent G28 risk gate. Retain them only as low-priority research covariates. The current evidence does not establish useful incremental trading value, and PIT eligibility is still unproven. Full report: `docs/research/crowd-structure/round77-continuous-census.md`; workflow [51619028793](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51619028793), artifact 17782195898.


Round77 matched-sample caveat: of 1,337 pairs, 672 were range→up, 663 range→down, only 2 up→range, and 0 down→range. The strict same-day stable-control rule left trend-to-range transitions almost entirely unmatched. Thus the reported OOS AUCs mainly describe range-breakout windows, not all three-state transitions. Do not generalize the weak signal to trend exhaustion or all state changes.


## Round 78 — high-sensitivity threshold sweep

A 2024-fitted threshold sweep targeted 60%, 70%, 80%, and 90% training sensitivity, then tested the frozen thresholds on 2025–2026. The best balanced accuracy for position/account gap was only 59.2% (at 80% target sensitivity); sensitivity reached 72.0% but specificity fell to 46.3%. Across position/account gap, composite G, and cohort-disagreement norm, no tested operating point exceeded 59.2% balanced accuracy. Raising sensitivity mainly increased false positives.

**Decision reaffirmed:** no standalone G29 transition-risk gate and no strategy integration. Full report: `docs/research/crowd-structure/round78-operating-points.md`; workflow [51619786823](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51619786823), artifact 17780989232.


## Candidate next-step data: taker flow and open interest

Binance's official USDⓈ-M market-data documentation also defines two useful non-ratio fields:
- `takerlongshortRatio`: taker buy/sell volume ratio with `buyVol` and `sellVol`; its REST `timestamp` is the **start** of the period.
- `openInterestHist`: `sumOpenInterest` and `sumOpenInterestValue`; its REST `timestamp` is the **end** of the period. Only the latest month is exposed, and periods with no trades can be omitted.

Official source: https://developers.binance.info/en/docs/catalog/core-trading-derivatives-trading-usd-s-m-f-futures/api/rest-api/market-data

These fields could represent aggressive flow and aggregate position build-up, but their timestamp conventions differ. Any future feature pack must model field-specific period boundaries and availability rather than joining all columns on a single `create_time` without proof. No such features have been integrated or tested yet.
