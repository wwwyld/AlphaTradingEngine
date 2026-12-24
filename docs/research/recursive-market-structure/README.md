# 递归行情结构研究入口

本目录记录 AlphaTradingEngine 的 BTCUSDT 多周期行情结构研究。研究阶段仅分析历史价格结构，不修改策略实现，不代表交易信号。

## 接手顺序

1. 阅读 [初始研究记录](./2026-12-24-initial-findings.md)。
2. 阅读 [阈值敏感性实验](./2026-12-24-threshold-sensitivity.md)。
3. 阅读 [多层嵌套实验](./2026-12-24-multilevel-nesting.md)。
4. 阅读 [结构挑战风险前瞻检验](./2026-12-24-forward-test-02-structure-risk.md)。
5. 阅读 [H1：父级结构压力](./2026-12-24-hypothesis-test-01-parent-pressure.md)。
6. 阅读 [H2：挑战后的路径分类](./2026-12-24-hypothesis-test-02-path-classification.md)。
7. 阅读 [H1/H2事件对账与首次触碰设计](./2026-12-24-h1-h2-event-reconciliation-and-first-passage-design.md)，先复核定义、事件ID、时间边界和样本数，再继续实验。

## 当前研究状态

- 数据：2023-12-01 至 2026-11-30，1,578,240 根 BTCUSDT 1m OHLC。
- 初始递归基线：日线10%→4h 3%；进一步扩展4h 3%→1h 1.5%→15m 0.75%。
- 多层嵌套的父级同向子级绝对位移份额中位数约64%–66%；属于描述性观察，尚未证明严格分形。
- 直接预测未来24h涨跌的简单4h Logistic基线在2026时间外AUC约0.483，没有方向预测优势。
- 预测未来24h内发生反方向局部结构挑战，close标签时间外AUC约0.746，wick标签约0.781；这是结构风险区分，不是涨跌预测。
- H1初步支持：4h局部结构挑战时，价格越靠近日线反向边界，未来7天越容易收盘穿越该固定边界。但样本少、边界定义人为，尚未确认。
- H2第一轮未能可靠预测完整路径类别：2026多分类accuracy 42.4%、balanced accuracy 32.4%、macro F1 0.301；训练期多数类accuracy基准30.3%。这只是轻微提升，不能视为有效路径预测。
- H2二分类父级边界突破：父级距离单特征2026 AUC约0.821，六特征组合约0.698；加入更多简单特征没有改善。
- 期限研究显示：2026年24h内15/33次挑战先收回局部结构，但7天窗口内最终只有9/33归为局部收回；父级边界突破从24h的6次增至7天的12次。短期收回不能等同于父级结构安全。
- H1与H2是不同事件队列：H1使用shift(2)得到103个去重事件，H2实际标签使用shift(3)得到102个事件；不可混合。原始1m数据已恢复，H2事件ID已重新复现。
- H2最终优先级标签会抹去局部收回、趋势恢复、父级突破的先后顺序；原始1m数据已恢复，首次触碰与时间变化风险分析已完成，后续继续采用状态转移/landmark设计。

## 研究纪律

- 不从单一阈值挑选最有利结果；探索性阈值必须标记。
- 不将事后确认的ZigZag pivot当作实时信号。
- 不把子波段方向交替（算法属性）误当作市场发现。
- 不把子级同向绝对位移份额误读成时间占比或胜率。
- 不把结构挑战风险概率误读成未来涨跌概率。
- 不把固定父级边界被穿越直接等同于趋势反转。
- 不把结构统计直接解释成策略收益或盈利能力。
- 对前瞻结论必须严格时间切分、控制重叠样本，并报告负结果。
- 每轮实验保留独立记录；先复核数据与事件清单，再开展新模型。


## 方法修正（2026-12-24）

首次触碰研究采用多状态/时间变化状态框架，而不是把局部收回、趋势恢复、深度回撤和父级突破一律视为互斥终点。前三者可以先后发生，父级突破仍可能随后出现。标准竞争风险CIF只适用于真正互斥且会终止后续观察的终末事件。详见 [H1/H2事件对账与首次触碰研究设计](./2026-12-24-h1-h2-event-reconciliation-and-first-passage-design.md)。


- [H2标签逻辑审计](./2026-12-24-h2-label-logic-audit.md)：说明局部收回与趋势恢复是嵌套门槛，旧的互斥最终标签不能替代首次触碰时间序列。

- [首次触碰复算结果与H1/H2对账](./2026-12-24-first-passage-reconstruction-results.md)：恢复原始artifact后，统一103事件队列，发现H2旧标签存在一日父级边界偏移，并完成24h landmark分析。
- 可复现脚本：[`rebuild_first_passage.py`](../../../tools/research/rebuild_first_passage.py)，从1m OHLC重建事件与首次触碰时间。

- [日线→周线递归试验](./2026-12-24-daily-weekly-recursion-pilot.md)：42日冷却后仅17个独立挑战事件，样本不足以建立可靠预测模型。

- [H1/H2事件对账与首次触碰实算](./2026-12-24-h1-h2-reconciliation-first-passage-results.md)：复现314/320候选差异、shift(2)/shift(3)事件队列差异，并报告102个H2事件的首次触碰与24h landmark结果。

- [多周期结构传递检验 01](./2026-12-24-multiscale-propagation-test-01.md)：检查15m、1h、4h、日线、周线的反向结构变化是否按固定顺序传递，并做24h/7d landmark与时间外敏感性检查。

- [时间变化多周期风险检验 02](./2026-12-24-time-varying-multiscale-risk-test-02.md)：将15m/1h/4h/日线/周线信号拆为current与ever状态，按0–24h、24–72h、72h–7d、7–30d、30–90d区间检验父级突破条件风险，并做2026时间外检查。


- [父级突破逐事件对账与周/月级确认检验](./2026-12-24-parent-break-audit-and-slow-timeframes.md)：统一期限bar索引，分析4h信号观察暴露偏差，并检验周线4/8/13周、月线3/6/12个月结构确认。


- [4h信号持续性与7天landmark检验 03](./2026-12-24-4h-signal-persistence-landmark-test-03.md)：在96个完整90天事件中建立65个7天landmark风险集，分析4h反向信号的触发bar数、episode数、持续时间与第7至30天父级突破。未调整的反向关联在按父级距离分层后不再稳定，当前没有证据证明信号持续/反复次数提供独立增量。

- [方向分层、父级连续距离与信号增量检验 04](./2026-12-24-directional-distance-incremental-test-04.md)：在65个7天landmark风险样本中，上行/下行挑战均出现父级距离越近、后续突破风险越高的梯度；4h episode数量在控制距离后未显示可靠增量，2026时间外测试也未改善距离基线AUC。

- [父级距离路径与条件突破风险检验 05](./2026-12-24-parent-distance-trajectory-test-05.md)：在严格的65个7天landmark风险集里比较第1/3/5/7天距离和四类路径；持续净靠近组突破14/20，先远离后靠近组1/10，但路径特征未改善2026时间外AUC，仍属探索性现象。

- [父级距离多状态转移检验 06](./2026-12-24-multistate-distance-transition-test-06.md)：固定四状态（靠近、远离、附近、稳定）分析前7天状态占用与切换；NEAR停留时间有样本内关联，但状态变量未改善2026时间外AUC，暂不作为预测信号。

- [逐日首次突破风险与ATR标准化父级距离检验 07](./2026-12-24-daily-hazard-atr-distance-test-07.md)：90个H2事件的逐日首次close穿越风险集；ATR标准化距离呈单调风险梯度，2026时间外AUC约0.926，但事件样本仅23个且不代表方向预测。

- [突破标签与ATR计算敏感性检验 08](./2026-12-24-break-label-and-atr-sensitivity-test-08.md)：对比Wilder/SMA ATR、影线触碰、单根收盘穿越和连续两根收盘确认；ATR标准化距离的时间外排序梯度在三种标签下均保留。

- [H2事件与未筛选时间点对照检验 09](./2026-12-24-h2-vs-unfiltered-control-test-09.md)：按年份和动量方向匹配90个未筛选风险事件；ATR距离梯度在对照组复现，2026测试AUC约0.934，与H2组0.932接近，说明该排序关系并非H2事件筛选所独有。

- [未筛选对照组20种随机抽样复验 10](./2026-12-24-control-resampling-20-seeds-test-10.md)：20个随机种子重复抽取匹配对照组，ATR距离模型2026测试AUC均值0.941、中位数0.940、范围0.893–0.972，百分比距离模型均值0.660；不是独立外部验证。


- [ATR距离严格时间隔离与概率校准检验 11](./2026-12-24-strict-time-purge-calibration-test-11.md)（复算脚本：[strict_time_calibration11.py](../../../tools/research/strict_time_calibration11.py)；输入为第09轮生成的1m价格数据与事件面板）：三个带30天purge的90天时间外窗口共45个测试事件；ATR距离模型合并逐日条件风险AUC 0.913，百分比距离0.661，事件簇bootstrap差值95%区间[0.153,0.353]。整体平均预测与实际比例接近，但分窗口存在低估/高估，尚不能把输出当作稳定绝对概率；transition仅5个事件。


- [ATR距离匹配对照与增量价值检验 12](./2026-12-24-atr-distance-matched-incremental-test-12.md)（复算脚本：[atr_match_incremental12.py](../../../tools/research/atr_match_incremental12.py)）：在匹配原始距离、事件年龄、方向、来源与前一根已完成日线阶段后，严格匹配共同支持不足；加入ATR距离未稳定提升三个时间外窗口的AUC（宏平均0.9046 vs 0.9089），但Brier/LogLoss略有改善。结论是ATR边际风险刻度有用，其独立排序增量尚未得到支持。


## Round 13 — Distance × volatility response surface

- Report: [2026-12-24 distance-volatility response surface test 13](./2026-12-24-distance-volatility-response-surface-test-13.md)
- Reproduction script: [response_surface13.py](../../../tools/research/response_surface13.py)
- Tests the two-dimensional interaction between percentage distance to the fixed parent boundary and 4h Wilder ATR%.
- Uses the round-09 H2/control event panel, lagged prior-completed-day regime, event-cluster bootstrap intervals, and chronological 30-day-purged OOT folds.
- Main result: distance remains the dominant response dimension; ATR refinement is non-monotonic and no stable OOT interaction is established.


## Round 14 — Distance gradient by regime, direction, and event age

- Report: [2026-12-24 distance-gradient regime/direction/age test 14](./2026-12-24-distance-gradient-regime-direction-age-test-14.md)
- Reproduction script: [stratified_distance14.py](../../../tools/research/stratified_distance14.py)
- Tests whether the round-13 distance gradient survives lagged bull/bear/transition regime, event momentum direction, and event age.
- Uses event-cluster bootstrap intervals and the same chronological 30-day-purged OOT folds.
- Main result: distance gradient persists across strata; no interaction improves macro AUC consistently. Regime interaction slightly improves calibration metrics but is not stable enough to claim portable incremental ranking value.


## Round 15 — Calendar-year and cohort stability

- Report: [2026-12-24 calendar/cohort distance stability test 15](./2026-12-24-calendar-cohort-distance-stability-test-15.md)
- Reproduction script: [calendar_cohort15.py](../../../tools/research/calendar_cohort15.py)
- Tests whether the distance gradient is stable across event-start calendar years and separately in H2/control cohorts.
- Uses fixed percentage-distance bands and whole-event cluster bootstrap intervals.
- Main result: distance ranking persists in 2024–2026 and both cohorts, but absolute risk levels change substantially by year; do not use the pooled rate as a stationary probability.


## Round 16 — Forward-year calibration and nonlinear distance response

- Report: [2026-12-24 forward-year risk calibration test 16](./2026-12-24-forward-year-risk-calibration-test-16.md)
- Scripts: [temporal_calibration16.py](../../../tools/research/temporal_calibration16.py) and [temporal_calibration16_models.py](../../../tools/research/temporal_calibration16_models.py)
- Tests 2025 and 2026 forward-year probability calibration with chronological 30-day event-start purging.
- Compares continuous distance, fixed distance bands, and training-fold spline distance models.
- Main result: forward-year ranking remains strong, but mean risk is overpredicted and calibration differs sharply by distance band; spline shape helps in 2025 but does not transport cleanly into 2026.


## Round 17 — Forward calibration transfer

- Report: [2026-12-24 forward calibration transfer test 17](./2026-12-24-forward-calibration-transfer-test-17.md)
- Reproduction script: [forward_calibration17.py](../../../tools/research/forward_calibration17.py)
- Generates prior-year quarterly forward/OOF daily-hazard predictions with 30-day event-start purging, then tests intercept-only and Platt calibration on the next calendar year.
- Uses whole-event cluster bootstrap for changes in Brier and LogLoss.
- Main result: Platt calibration improves LogLoss in both test years but Brier improvement does not transfer consistently; global calibration still fails to correct distance-conditional errors.


## Round 18 — Distance-conditional probability calibration

- Report: [distance-conditional calibration test 18](./2026-12-24-distance-conditional-calibration-test-18.md)
- Reproduction: [distance_calibration18.py](../../../tools/research/distance_calibration18.py)
- Learns distance-band residual logit shifts from prior-year quarterly forward/OOF predictions and shrinks them toward a global intercept.
- Whole-event bootstrap indicates LogLoss improvement in both forward years; Brier improvement is less certain in 2026.

## Round 19 — Calibration bin and shrinkage sensitivity

- Report: [calibration bin sensitivity test 19](./2026-12-24-calibration-bin-sensitivity-test-19.md)
- Reproduction: [calibration_sensitivity19.py](../../../tools/research/calibration_sensitivity19.py)
- Compares 2-, 3-, and 5-band distance corrections with k=10/20/40 shrinkage.
- Main result: coarse distance-conditional calibration improves forward-year LogLoss without relying on five bins; no single binning or k is universally best, and 2026 Brier intervals still include zero.


## Round 20 — H2/control calibration transfer

- Report: [H2-control calibration transfer test 20](./2026-12-24-h2-control-calibration-transfer-test-20.md)
- Reproduction: [cohort_transfer20.py](../../../tools/research/cohort_transfer20.py)
- Learns the three-band distance correction from pooled, H2-only, or control-only prior-year OOF predictions, then tests on pooled and separate forward-year cohorts.
- Main result: H2-derived calibration transfers to ordinary controls in both years; control-derived calibration is less reliable when transferred to H2 in 2026. Pooled calibration remains the safer baseline.


## Round 21 — H2/control calibration-transfer estimand audit

- Report: [2026-12-24 cohort exposure and calibration audit 21](./2026-12-24-cohort-exposure-calibration-audit-test-21.md)
- Diagnostic script: [cohort_exposure_audit21.py](../../../tools/research/cohort_exposure_audit21.py)
- Audits whether Round-20 transfer asymmetry is sensitive to event-duration/exposure weighting. Daily-row weighting estimates per-at-risk-day hazard; equal-event summaries answer a different event-level question.
- Code review finding: Round-20 calibration offsets are row-weighted; event-cluster bootstrap preserves dependence but does not change that estimand. The 100-replicate diagnostic bootstrap is too small for fine-grained uncertainty claims.
- No new numeric transfer result is claimed until the exact generated Round-09 panel is rerun through the audit. The result is therefore a methodological correction, not a new market statistic.

- Provenance correction: the raw G40 artifact was re-downloaded and inspected; it does not contain the generated Round-09 `control_sample09_panel.csv`. The exact control sampling script is also absent from the branch. Round-21 is therefore a code/estimand audit only; it does not claim a numeric re-run. A fresh control draw must be labelled a new replication, not an exact reproduction.


## Round 22 — temporal leakage audit of cohort calibration transfer

- Report: [2026-12-24 calibration transfer temporal leakage audit 22](./2026-12-24-calibration-transfer-temporal-leakage-audit-test-22.md)
- Corrected implementation: [cohort_transfer22.py](../../../tools/research/cohort_transfer22.py)
- Finding: Round-20 quarter-wise OOF calibration predictions were chronologically generated, but the concatenated calibration rows were not filtered for full 30-day label maturity before the following test-year boundary. Late prior-year events could therefore contribute labels observed during the test year.
- Correction: require `event_start + 30 days < test_start - 30 days` before fitting calibration offsets; retain the base-model 30-day event-start purge; emit an explicit timestamp audit; default whole-event paired bootstrap to 2,000 repetitions.
- Evidence status: Round-20 transfer metrics are exploratory only until rerun. No new numeric result is claimed because the exact Round-09 daily panel is not yet recovered. A fresh panel must be labelled a new replication.


## Round 23 — fresh H2/control cohort replication

- Report: [2026-12-24 fresh cohort replication 23](./2026-12-24-fresh-cohort-replication-test-23.md)
- Reproduction script: [fresh_cohort_replication23.py](../../../tools/research/fresh_cohort_replication23.py)
- Rebuilt a fresh control cohort from the 1m G40 bars and committed H2 event manifest because the original Round-09 daily control panel is absent. This is explicitly not the original Round-09 sample.
- 93 eligible H2 events; 93 controls in canonical seed 240624. Distance-to-parent-boundary hazard gradient appears in both cohorts.
- 20 deterministic control seeds and 2,000 stratified event-cluster bootstrap replicates were run. Seeds are sensitivity draws from one candidate universe, not independent replications.
- Critical limitation: nearest control/H2 start gap is 4 hours; a strict 31-day H2 purge leaves zero candidates in every year × direction stratum. Cohort differences cannot establish H2 incremental value.


## Round 24 — non-overlap control feasibility

- Report: [2026-12-24 control purge feasibility 24](./2026-12-24-control-purge-feasibility-test-24.md)
- Script: [control_purge_feasibility24.py](../../../tools/research/control_purge_feasibility24.py)
- Candidate controls after H2 start exclusion: 5,966 at 0d; 5,065 at 1d; 2,919 at 3d; 573 at 7d; 74 at 14d; 4 at 21d; 0 at 30d.
- With 7-day spacing among controls, 20-seed draws selected 93/93 controls under a 3d H2 purge, but only 19–22 under 7d, 3–4 under 14d, and 0 under 30d.
- Conclusion: a strict 30-day non-overlap H2/control comparison is infeasible under the current event strata and candidate definition. Next validation should focus on forward-time H2-only risk calibration rather than weakening the purge.


## 2026-12-24 — Round 25: H2 forward-time risk ranking

- Report: [H2 event-level forward risk validation](2026-12-24-h2-forward-risk-validation-test-25.md)
- Reproduction script: [round25_h2_forward_validation.py](../../../tools/research/round25_h2_forward_validation.py)
- Result: 93 H2 events, 54 positive. Initial boundary distance alone achieved event-level forward AUC 0.873 on 2025 (31 test events) and 0.751 on 2026 (26 test events). Direction/regime/ATR did not show stable incremental value; predicted probabilities remained overconfident.
- Interpretation: candidate risk-ranking signal only, not a calibrated probability or trading signal. Small test samples, overlapping event windows, and event-level dependence remain material limitations.


## 2026-12-24 — Round 26: recursive state-transition test

- Report: [Cross-timeframe recursive state transition test](2026-12-24-recursive-state-transition-test-26.md)
- Script: [recursive_state_transition26.py](../../../tools/research/recursive_state_transition26.py)
- Main finding: 15m→1h shows a short-horizon conditional transition difference under both EMA20/50 and EMA10/30 definitions. 1h→4h evidence is weaker. 4h→1d is parameter-sensitive and reverses under EMA10/30. No universal scale-invariant propagation rule is established.
- Method: parent state is sampled only from a parent candle completed strictly before the child signal; stable child-state controls are thinned by 7-day blocks and compared within year/direction/parent-pre-state strata. This is predictive association, not causal inference or a trading signal.


## 2026-12-24 — Round 27: joint multi-timeframe state and path memory

- Report: [Joint state and path-memory forward validation](./2026-12-24-joint-state-path-validation-test-27.md)
- Reproduction script: [joint_state_path_validation27.py](../../../tools/research/joint_state_path_validation27.py)
- Result: adding all timeframe states and one-bar path memory reduced forward LogLoss in both 2025 and 2026; classification metrics were mixed. This is preliminary evidence for path dependence, not proof of a Markov model, Bellman optimality, causality, or trading edge.


## 2026-12-24 — Round 28: path-memory ablation and non-overlap sensitivity

- Report: [Path-memory ablation and non-overlap sensitivity test 28](./2026-12-24-path-memory-ablation-test-28.md)
- Reproduction script: [path_memory_ablation28.py](../../../tools/research/path_memory_ablation28.py)
- Main finding: the 4h previous-bar state is the largest and most consistent single path-memory contribution. 15m previous state adds almost nothing; 1d previous state is unstable.
- Six phase-offset 24h-spaced samples retain average LogLoss improvement over all-current features in both forward years, but not in every phase. Monthly gains also vary, with reversals late in each test period.
- Interpretation: preliminary evidence for 4h path dependence, not proof of Markov sufficiency, Bellman optimality, causal propagation, or trading edge.


## 2026-12-24 — Round 29: 4h transition versus state duration

- Report: [4h state-transition and duration decomposition test 29](./2026-12-24-state-dynamics-decomposition-test-29.md)
- Reproduction script: [state_dynamics_decomposition29.py](../../../tools/research/state_dynamics_decomposition29.py)
- Main finding: previous 4h state / transition information improves forward LogLoss in both years and in 6/6 non-overlap phases in 2025, 5/6 in 2026. Current-state duration alone does not improve LogLoss; adding duration to previous state does not provide reliable extra value.
- Interpretation: the current evidence favors state "came-from" information over simple dwell time. This remains a state-classification association, not proof of Markov dynamics, causal propagation, or trading edge.


## 2026-12-24 — Round 30: 4h state-history depth

- Report: [4h state-history depth test](./2026-12-24-state-history-depth-test-30.md)
- Reproduction script: [state_history_depth30.py](../../../tools/research/state_history_depth30.py)
- Tests 1–6 completed 4h state lags, sparse lag combinations, and ordered joint-history categories under the same 2025/2026 forward-year splits as Rounds 27–29.
- Main result: 2–3 prior bars improve 2025 forward LogLoss most consistently; 2026 continues to benefit through six lags. In 24h-spaced phase checks, lag-2 improves all six 2025 phases and five of six 2026 phases; lag-6 is unstable in 2025 but improves five of six 2026 phases.
- Interpretation: useful memory depth appears regime/year-dependent; no fixed minimal sufficient state has been established. This is future-state classification, not a price-direction or trading-edge result.


## 2026-12-24 — Round 31: compressed 4h path state

- Report: [4h state compression test](./2026-12-24-state-compression-test-31.md)
- Reproduction script: [state_compression31.py](../../../tools/research/state_compression31.py)
- Compares full six-bar 4h lag history with low-dimensional summaries: bull/bear/neutral counts, transition count, current run length, and combinations.
- Main result: in 2026, six-bar state counts outperform the full ordered lag representation (LogLoss 0.556632 vs 0.560632) and improve all six 24h-spaced phase samples. In 2025, counts add almost nothing (0.646851 vs 0.647953 baseline), while ordered history performs better (0.639192).
- Transition count and run length alone do not provide stable incremental value. Interpretation: state composition can be a useful compression in some periods, while order still matters in others. No universal minimal sufficient state is established.


## 2026-12-24 — Round 32: state-definition sensitivity

- Report: [Path-memory compression state-definition sensitivity](./2026-12-24-state-definition-sensitivity-test-32.md)
- Reproduction script: [state_definition_sensitivity32.py](../../../tools/research/state_definition_sensitivity32.py)
- Rebuilds all timeframe states from raw 1m close using EMA10/EMA30, then repeats the same forward comparison of lag history, six-bar state counts, and ordered sequence.
- Main result: the Round-31 counts6 compression does not robustly transfer. It worsens 2025 LogLoss and has near-zero average non-overlap improvement in 2026 despite a better full-year score. Full six-lag history also fails the 2026 phase checks.
- Interpretation: memory-feature value depends on both market period and state-definition parameters. No universal compressed state has been established.


## 2026-12-24 — Round 33: paired EMA state-definition comparison

- Report: [Paired EMA state-definition comparison](./2026-12-24-paired-state-definition-test-33.md)
- Reproduction script: [paired_state_definition33.py](../../../tools/research/paired_state_definition33.py)
- Rebuilds EMA20/EMA50 and EMA10/EMA30 states from raw 1m bars, aligns both definitions to the exact same 6,271 anchor timestamps, and compares target/state agreement plus forward memory models.
- Main result: future 24h target labels agree only 79.22% across the two EMA definitions; daily current-state agreement falls to 67.58% in 2026. EMA20/50 counts6 improves all six 2026 non-overlap phases, while EMA10/30 counts6 has near-zero average phase improvement and full six-lag history degrades all six phases.
- Interpretation: path-memory and compression findings are materially state-definition-dependent. Do not claim a universal recursive state representation or minimal sufficient state.


## 2026-12-24 — Round 34: ATR-normalized state definition

- Report: [ATR-normalized trend-position state test](./2026-12-24-atr-normalized-state-test-34.md)
- Reproduction script: [atr_normalized_state34.py](../../../tools/research/atr_normalized_state34.py)
- Rebuilds 15m/1h/4h/1d states from OHLC using distance from EMA50 normalized by Wilder ATR14; tests ±0.5 ATR and ±1.0 ATR neutral bands.
- Main result: wider bands increase neutral-state share from about 17% to 34%. Forward-year memory models often improve full-year LogLoss, but phase-offset non-overlap checks are inconsistent; only the ±1 ATR 2026 counts/sequence summaries improve 5/6 phases.
- Interpretation: ATR-normalized position is a candidate state representation, not a validated universal state machine. Next test should map threshold response and stability before adding more memory features.


## 2026-12-24 — Round 35: behavioral finance and synthetic cost-cohort research design

- Report: [Behavioral cost-cohort research design and identifiability audit](./2026-12-24-behavioral-cost-cohort-research-design-test-35.md)
- Scope: research design only; no new empirical metrics are claimed and no strategy code is changed.
- Main finding: OHLC bars cannot reveal actual holder identities, account cost bases, taker direction, liquidations, or crowd sentiment. A bar-equal-weight hypothetical entry cohort can be constructed as a price-path exposure proxy, but it is not actual position distribution and must never be labelled as such.
- Proposed first hypothesis: test whether price reactions differ near dense regions of this synthetic cost cohort, after controlling for distance, volatility, trend state, event age, and overlap. If it does not add stable out-of-time value over simple baselines, stop this proxy route.
- Attention-feedback research requires timestamp-aligned external data: taker buy/sell volume, open interest, funding, liquidations, order-book depth, and social/search attention. Price-only data cannot identify the attention → participation → order-flow feedback loop.


## 2026-12-24 — Round 36: G40 behavioral-data schema audit

- Report: [G40 behavioral research data-schema audit](./2026-12-24-g40-behavioral-data-schema-audit-test-36.md)
- The local CSV was actually read: 1,578,240 rows × 14 columns, 2023-12-01 00:00 through 2026-11-30 23:59 UTC; timestamp_ms is unique on every row.
- Fields include trade OHLC, mark OHLC, mark availability, and account/simulation fields (equity, liquidation_price, in_position, liquidation_triggered). Two rows have mark_price_available=0; liquidation_triggered is zero for every row.
- No volume, taker direction, OI, funding, market liquidation volume, order-book depth, trader identity, or attention/sentiment series is present.
- Critical interpretation: account/simulation fields are not market-wide positioning or liquidation observations. The current data supports only a price-path synthetic cohort proxy, not direct measurement of crowd psychology or actual trapped holders.


## 2026-12-24 — Round 37: synthetic cost-density volatility pilot

- Report: [Synthetic cost-density and future 24h volatility pilot](./2026-12-24-synthetic-cost-density-volatility-pilot-test-37.md)
- Builds a bar-equal-weight 30-day historical close-density proxy: fraction of the prior 180 completed 4h closes within ±0.5 current Wilder ATR of the current close. It is not actual holder cost basis or trapped supply.
- Across 2024–2026, higher density is descriptively associated with lower next-24h range in all three years. Pooled controlled HAC regression coefficient is -1.592 (SE 0.439, p=0.000289), but year-specific coefficient is significant only in 2025; 2024 and 2026 are not significant.
- Six 24h-spaced phase samples preserve the negative high-vs-low density range difference, but phases are sensitivity samples from the same history, not independent replications.
- Interpretation: exploratory price-path association only. Next step is to test volatility persistence, matching/stratification, non-overlap OOT, and block-permutation placebos before considering any psychological interpretation.


## 2026-12-24 — Round 38: OHLC-derived behavioral-exposure proxies in state transitions

- Report: [Behavioral proxy state-transition test](./2026-12-24-behavioral-proxy-state-transition-test-38.md)
- Reproduction: [behavioral_proxy_state_transition38.py](../../../tools/research/behavioral_proxy_state_transition38.py)
- Tests whether seven OHLC-derived proxies (30d underwater-share proxy, near-cost density, 30d drawdown/rebound, 1d/30d volatility ratio, 1d/7d return) add to the prior multi-timeframe + 4h lag1–6 forward state model.
- 2025 LogLoss improves 0.638712→0.631188, but balanced accuracy slightly declines and only 4/6 non-overlap phases improve (mean phase delta -0.000743).
- 2026 LogLoss improves 0.559962→0.540937, balanced accuracy improves 0.622157→0.629299, and 5/6 phases improve (mean phase delta -0.014096).
- These are price-derived proxies, not observed psychology or actual holder positions. The result is year-dependent and the proxy group has not yet been ablated. Round 39 must isolate momentum/drawdown, volatility, and synthetic cost-cohort features before attributing any incremental information to a behavioral mechanism.


## 2026-12-24 — Round 39: behavioral-proxy group ablation

- Report: [OHLC behavioral-proxy ablation](./2026-12-24-behavioral-proxy-ablation-test-39.md)
- Reproduction: [behavioral_proxy_ablation39.py](../../../tools/research/behavioral_proxy_ablation39.py)
- Splits Round-38 proxies into momentum/drawdown, volatility, and synthetic cost-cohort groups on the same complete-case sample and forward-time protocol.
- 2026: momentum/drawdown improves LogLoss 0.559962→0.537653 (6/6 non-overlap phases); momentum+volatility reaches 0.535940. Cost-cohort-only reaches 0.556954 but improves only 2/6 phases.
- 2025 is weaker and more phase-sensitive: momentum/drawdown improves 4/6 phases; cost-cohort-only improves 5/6, but its average phase gain is small.
- Interpretation: current evidence points mainly to price momentum/drawdown and volatility context, not an independently validated psychological cost-cohort effect. Do not label OHLC-derived proxies as measured investor psychology. Next step is an external behavioral-data availability/schema audit.


## 2026-12-24 — Round 40: external behavioral-data availability audit

- Report: [External behavioral and market-participation data audit](./2026-12-24-external-behavioral-data-availability-audit-test-40.md)
- Finds a practical route beyond OHLC proxies: Binance USD-M Futures klines (volume, trade count, taker-buy volume), daily metrics archives (OI, long/short positioning and taker buy/sell ratio), and funding-rate history.
- Important limits: the OI REST history endpoint exposes only the latest month; daily metrics archives require raw-file timestamp/schema validation; USD-M liquidation history and historical order-book depth are not established; Google Trends API alpha requires access approval; Fear & Greed is a third-party composite index with attribution requirements.
- This is a documentation/source-availability audit only. No full historical dataset was downloaded or certified in this round. Next step: download a small BTCUSDT sample of metrics, klines and funding files; verify hashes, schema, coverage, timestamp semantics, duplicates and missing intervals before any model use.


## 2026-12-24 — Round 41: Binance behavioral archive sample audit

- Report: [Binance behavioral archive audit](./2026-12-24-binance-behavioral-archive-audit-test-41.md)
- Reproduction: [binance_archive_sample_audit41.py](../../../tools/research/binance_archive_sample_audit41.py)
- Attempted official BTCUSDT USD-M daily metrics, 5m klines and fundingRate sample ZIP access. The execution environment failed DNS resolution and the web reader cannot inspect ZIP binaries; therefore no download, checksum, file-size or row-count success is claimed.
- Public archive quality warnings were recorded: issue #484 reports missing/duplicate BTCUSDT metrics timestamps in 2023–2025; issue #558 reports historical metrics files being republished in Dec 2026; issue #509 raises unresolved historical metrics timestamp/unit/provenance questions; issue #371 says historical L2 archives are no longer provided and USD-M bookTicker history ends 2024-03-30.
- Added a local ZIP audit utility to capture SHA256, schema, row counts, timestamp parse failures, duplicates and interval gaps without silently shifting, deduplicating or filling source data.
- Next gate: run the utility against downloaded official sample ZIPs in an internet-enabled environment, preserve original files and checksums, then decide whether the metrics timestamp semantics are safe for causal/as-of alignment.


### Round 41 addendum — critical Metrics timestamp regime changes

- Public issue #491 reports USD-M metrics `create_time` changed from end-of-period to start-of-period on 2026-06-25, then a later comment reports a switch back to end-of-period from 2026-11-16. The latter regime cannot be identified from daily first/last labels alone.
- The same issue reports duplicate midnight labels across adjacent files with different values and isolated off-grid timestamps. These are contributor findings, not a formal Binance compatibility specification.
- Round-41 audit script was corrected: FundingRate is treated as a monthly, header-bearing archive; metrics/funding native headers are preserved. Metrics are never shifted or deduplicated automatically.
- Required before modeling: file-level provenance + SHA256, separate validation of snapshot fields vs 5m flow fields, and content cross-check against same-window kline taker-buy/taker-sell ratios. No single global timestamp offset may be applied.


## 2026-12-24 — Round 42: remote Binance sample pipeline

- Report: [Remote Binance sample pipeline test](./2026-12-24-remote-binance-sample-pipeline-test-42.md)
- Workflow: [round41-binance-sample.yml](../../../.github/workflows/round41-binance-sample.yml)
- Runner audit: [remote_binance_sample_audit41.py](../../../tools/research/remote_binance_sample_audit41.py)
- Added a GitHub Actions workflow intended to fetch six Metrics + matching 5m Kline boundary dates around the reported 2026-06-25 and 2026-11-16 convention changes, plus one monthly FundingRate sample. It downloads official .CHECKSUM files, verifies ZIP hashes, audits schema/time continuity, and uploads an artifact rather than committing raw market data.
- Two real workflow runs were found after a broader Actions query. Both downloaded 13 official ZIPs and passed all paired SHA256 checks; both failed only after the audit JSON was printed because a self-copy command attempted to copy the download ledger onto itself.
- Round 43 corrected the inaccurate “no run” statement, recorded the observed schemas and timestamps, removed the self-copy command, and fixed Kline header handling / false duplicate counting. The patched workflow and audit script were read back from GitHub. A fresh run and artifact are still pending; the failed runs skipped artifact upload.


## 2026-12-24 — Round 43: Binance sample download log forensics

- Report: [Binance sample download log forensics](./2026-12-24-binance-sample-download-log-forensics-test-43.md)
- Confirmed 13 ZIP downloads (6 Metrics, 6 Klines, 1 FundingRate) returned HTTP 200 and passed their paired official SHA256 checks in Actions logs.
- Metrics samples each contain 288 rows with 5-minute timestamps and the expected OI / long-short / taker-ratio columns. FundingRate archive has 93 rows and the observed schema is `calc_time, funding_interval_hours, last_funding_rate`; do not assume calc_time is fundingTime until its semantics are confirmed.
- Workflow failed after audit due to a self-copy command; no artifact was uploaded. The command and Kline header/duplicate accounting were corrected, but the patched workflow still needs a fresh manual run.


## 2026-12-24 — Round 61: long/short ratio field semantics

- Report: [Long/short ratio semantics audit](./2026-12-24-long-short-ratio-semantics-audit-test-61.md)
- Separates the three candidate fields into top-trader account ratio, top-trader position ratio, and all-trader account ratio using the official USDⓈ-M endpoint definitions.
- Confirms that the two top-trader endpoints refer to the top 20% by margin balance; account counts and position amounts are different measures.
- Critical boundary: these are endpoint semantics, not proof of exact archive-column mapping. Direct REST-to-archive reconciliation, historical timestamp consistency, and earliest public availability remain unverified because the official REST retrieval path was blocked in prior probes.
- Decision: keep all three fields out of strict point-in-time features until row-level official reconciliation and version-aware availability validation pass.


## 2026-12-24 — Round 62: global account ratio archive audit

- Report: [Global account ratio archive audit](./2026-12-24-global-account-ratio-archive-audit-test-62.md)
- Official Metrics object for 2026-12-22 passed publisher SHA256 verification. The candidate `count_long_short_ratio` column contains 288/288 valid positive values, no duplicate timestamps, and a complete 5-minute grid.
- Archive ratio range: 1.9309–3.1611; median 2.5085. Implied long-account share 65.88%–75.97% is algebraically derived from the candidate ratio and is not independently observed.
- GitHub Actions runner's official REST query returned HTTP 451 (restricted-location eligibility). Thus archive-to-REST matched rows = 0; no timestamp offset or mapping is certified.
- Separately, five recent live public REST rows fetched through the web path passed internal component arithmetic (`longAccount + shortAccount = 1`; ratio agrees with long/short share quotient within 0.00004674 absolute error). This is not a historical archive comparison.
- Decision: archive integrity/grid passes for one object; exact archive mapping, historical time semantics, and earliest availability remain unverified. Keep the field out of strict point-in-time features.
- Workflow run: [Round 62 Actions](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51511714503), artifact ID `17737786928`.


## Round 63 — Long/short ratio disagreement audit

- Report: [Long/short ratio disagreement audit 63](./2026-12-24-long-short-ratio-disagreement-audit-test-63.md)
- Script: [long_short_disagreement63.py](../../../tools/research/long_short_disagreement63.py)
- Executed on three checksum-verified daily samples (2026-06-24, 2026-11-15, 2026-12-22; 864 joint rows). All three candidate ratios stayed >1, so no absolute-side disagreement appeared. First differences showed global-account vs top-trader-account correlation 0.921–0.992, while correlations involving top-trader position ratio ranged -0.765 to -0.148; this suggests a distinct position-weight component, not a verified behavioral mechanism. Three days are exploratory only; mappings, timestamp semantics, and point-in-time availability remain uncertified. See the report and artifact link there.


## Round 64 — 36-month monthly-sampled long/short ratio disagreement

- Report: [36-month monthly-sampled long/short ratio disagreement 64](./2026-12-24-monthly-long-short-ratio-disagreement-test-64.md)
- Script: [long_short_monthly_audit64.py](../../../tools/research/long_short_monthly_audit64.py)
- One checksum-verified day (the 15th) per month across 2024–2026: 36 dates, 10,363 valid joint rows. Absolute-side disagreement appeared in 26.95% of sampled rows; the most common pattern was global account S / top-trader account S / top-trader position L (18.28%). Daily first-difference correlations showed account-count measures co-moving (median 0.945), while position-ratio changes had weak and unstable relationships with account ratios. Fixed-date, non-random sample; candidate field mappings and time semantics remain uncertified.


## Round 65 — Seeded random-day monthly replication

- Report: [Random-day monthly long/short ratio replication 65](./2026-12-24-random-monthly-long-short-ratio-replication-test-65.md)
- Script: [long_short_random_monthly_audit65.py](../../../tools/research/long_short_random_monthly_audit65.py)
- A seeded alternative date (seed 20261224) was sampled in each of the same 36 months. All 36 Metrics/Kline pairs passed publisher SHA256 and yielded 10,368 valid joint rows. Absolute-side disagreement was 28.17%, close to Round 64's 26.95%; S/S/L remained 17.51% vs 18.28%. This supports robustness to fixed day-of-month selection, while year-level composition remains heterogeneous. Candidate field mappings and time semantics remain uncertified.


## Round 66 — Account-position gap context audit

- Report: [Account-position gap versus OI, taker flow and price context 66](./2026-12-24-account-position-gap-context-audit-test-66.md)
- Script: [account_position_gap_context66.py](../../../tools/research/account_position_gap_context66.py)
- 72 dates (the union of fixed-15th and seeded-random monthly samples), 144 Metrics/Kline ZIP objects; all publisher SHA256 checks passed. Median daily correlations of the account-position log-ratio gap with OI change, taker log ratio, absolute 1h return and 1h realized volatility were respectively 0.013, -0.021, 0.014 and 0.007 at zero offset. Associations remained near zero under ±5m joins. This does not support using the gap as a proxy for immediate OI/flow/volatility pressure. Candidate field mappings and availability-time semantics remain uncertified.


## Round 66 — Account-position gap context audit

- Report: [Account-position gap versus OI, taker flow, and price context 66](./2026-12-24-account-position-gap-context-test-66.md)
- Script: [account_position_gap_context66.py](../../../tools/research/account_position_gap_context66.py)
- 72 checksum-verified daily samples (two dates per month across 2024–2026), 20,704 valid joint ratio/auxiliary rows. The top position/account gap had near-zero median daily correlations with OI change (0.013), taker ratio (-0.026), absolute 1h return (0.008), and 1h realized volatility (0.012). Its median daily level shifted from -0.172 in 2024 to +0.397 in 2025 and -0.167 in 2026, with similar values across coarse up/down/range states within each year. This is descriptive only; candidate field semantics and point-in-time availability remain uncertified.


## Round 67 — Ratio-gap event study around price-state transitions

- Report: [Round 67 event study and control-matching audit](./2026-12-24-ratio-gap-transition-event-study-test-67.md)
- Script: [ratio_gap_transition_event_study67.py](../../../tools/research/ratio_gap_transition_event_study67.py)
- First-pass event/control contrast looked positive, but code review found control reuse and overlapping control windows. The original output is retained as an uncorrected baseline and is not treated as a valid matched estimate.

## Round 68 — One-to-one non-overlapping matched transition study

- Script: [ratio_gap_transition_event_study68.py](../../../tools/research/ratio_gap_transition_event_study68.py)
- Workflow run: [Round 68 CI and research job](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51516791336); artifact ID `17740151956`.
- All 72 sampled dates were processed. At the ±0.50% threshold and zero offset, 312 confirmed transitions produced 195 matched pairs (62.5% coverage); control reuse and overlapping control windows were both zero.
- Across 62 dates with matched pairs, the median daily event-minus-control absolute gap-change difference was +0.00218 before transitions (bootstrap 95% CI [-0.00100, 0.00413]) and +0.00872 after transitions (95% CI [0.00630, 0.01427]). This is descriptive and the matched subset may be selected.

## Round 69 — Price-state threshold sensitivity and transition-type decomposition

- Report: [Threshold sensitivity and transition-type decomposition](./2026-12-24-price-state-threshold-sensitivity-test-69.md)
- Re-analyzed the exact 72 checksum-verified daily ZIP pairs embedded in the Round 68 artifact at ±0.30%, ±0.50%, and ±0.75% trailing-1h return thresholds.
- The post-window median daily event-minus-control difference remained positive at all thresholds and all three timestamp offsets. Pre-window results were weaker and threshold-sensitive.
- Important qualification: at ±0.50%, 183/195 matched pairs (93.8%) were range→directional transitions. The strongest evidence is therefore about exits from range, not all state transitions. At ±0.75%, only range→directional transitions obtained matched controls.
- Match coverage varied from 38% to 68%, so unmatched events may differ systematically. No causal, predictive, psychological, or trading-edge claim is justified. Candidate Metrics field mappings and earliest availability remain uncertified.

## Round 70 — Joint pre-event volatility and absolute-return matching

- Report: [Joint volatility and absolute-return matching](./2026-12-24-joint-volatility-return-matching-test-70.md)
- Script: [ratio_gap_transition_event_study70.py](../../../tools/research/ratio_gap_transition_event_study70.py)
- Adds a second pre-event matching covariate: absolute trailing-1h return, alongside trailing realized volatility. Matching remains same-day, same prior state, without replacement, and with non-overlapping windows.
- Offline replication on the Round 68 artifact produced 197 matched pairs from 312 confirmed transitions across 62 valid dates. The median daily matched event-control difference was +0.00181 before the transition (bootstrap 95% CI [-0.00123, 0.00416]) and +0.01043 after (95% CI [0.00481, 0.01421]).
- This is an exploratory local re-analysis pending the GitHub Actions artifact check. It still primarily matches range→directional events; no causal or predictive inference is justified.


## Round 71 — Transition-type stratification

- Report: [2026-12-24 transition-type stratified test 71](./2026-12-24-transition-type-stratified-test-71.md)
- Script: [ratio_gap_transition_type_stratified71.py](../../../tools/research/ratio_gap_transition_type_stratified71.py)
- Workflow: [round71-transition-type-stratified.yml](../../../.github/workflows/round71-transition-type-stratified.yml)
- Separates range→up, range→down, up→range, and down→range after Round 70's joint pre-event volatility/absolute-return matching. It reports unmatched events and match coverage, and performs inference across dates rather than treating 5-minute events as independent. GitHub Actions run [51518132840](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51518132840) passed; artifact `17740027496` verified. Results: range→down 87/99 matched (87.9%), date-level median +0.01176 [0.00516, 0.01853]; range→up 98/116 (84.5%), +0.00851 [0.00559, 0.01223]. Trend→range classes have only 5–7 matches and 10–15% coverage; their negative medians are inconclusive. See report for full limits.


## Round 72 — Persistence horizons

- Report: [2026-12-24 ratio-gap persistence horizons test 72](./2026-12-24-ratio-gap-persistence-horizons-test-72.md)
- Script: [ratio_gap_persistence_horizons72.py](../../../tools/research/ratio_gap_persistence_horizons72.py)
- Workflow: [round72-persistence-horizons.yml](../../../.github/workflows/round72-persistence-horizons.yml)
- Tests post-confirmation windows +5–30m, +30–60m, and +60–120m, separating net displacement from cumulative path variation. GitHub Actions run [51518801936](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51518801936) passed; artifact `17740761782` verified (144/144 publisher SHA256 checks). Zero-offset result: 217 confirmed transitions, 82 matched (37.8%) across 47 dates; no control reuse or overlapping event/control windows. Overall net-displacement medians were 0.00859, 0.00482, and 0.00701 across the three horizons, with date-bootstrap 95% CIs above zero. Path-variation medians were 0.01463, 0.00979, and 0.02129, also with CIs above zero. Only range→directional transitions matched; strict trend→range stable controls yielded 0 matches, so those classes remain unestimated. These are descriptive matched differences, not causal or predictive evidence; see the report for type-stratified results and limitations.

## Round 73 — Pre-transition lead/placebo test

- Report: [Pre-transition lead/placebo test 73](./2026-12-24-pretransition-lead-placebo-test-73.md)
- Script: [ratio_gap_pretransition_placebo73.py](../../../tools/research/ratio_gap_pretransition_placebo73.py)
- Workflow: [round73-pretransition-placebo.yml](../../../.github/workflows/round73-pretransition-placebo.yml)
- Tests whether G movement is already elevated in the 30m-to-5m window before price-state transition onset, using the Round 72 event definition and joint volatility/absolute-return matched stable controls. This is a lead/placebo diagnostic: a positive pre-transition contrast would weaken the claim that the G response emerges after the price transition. Execution pending.


## Recursive algorithm integration and baseline duel

- Design: [Recursive market-state algorithm and A/B/C baseline duel](./recursive-state-algorithm-and-baseline-duel-spec.md)
- C++17 adaptive-memory model: `include/research/AdaptiveMemoryTransitionModel.h` and `src/research/AdaptiveMemoryTransitionModel.cpp`.
- Completed-bar multi-timeframe encoder: `include/research/RecursiveStateFeatureEncoder.h` and `src/research/RecursiveStateFeatureEncoder.cpp`; 15m/1h/4h/1d states, 12-bar 4h path, training-only volatility quantile buckets.
- Signal overlay: `RecursiveStateSignalOverlay`, fail-open and disabled by default until thresholds are calibrated.
- Unit tests: `tests/recursive_state_tests.cpp` and `tests/recursive_feature_encoder_tests.cpp`.
- Implementation PR: [#34](https://github.com/yuanlongdong/AlphaTradingEngine/pull/34)
- Strict behavioral feature gate: account/position ratio fields and earliest API availability are not fully certified; the three-year primary duel must exclude them until a continuous point-in-time panel is validated.
