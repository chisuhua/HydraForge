# behavioral-regression-suite Specification

## Purpose
TBD - created by archiving change 2026-08-24-adr-0061-02-behavioral-regression. Update Purpose after archive.
## Requirements
### Requirement: 三值 Verdict 决策

The system MUST provide a three-valued verdict (Pass/Fail/Inconclusive) for behavioral regression testing between two agent versions.

#### Scenario: 同 fingerprint 返回 Pass

- **GIVEN** 两个 `BehaviorFingerprint` 的 4 维 features 完全相同
- **WHEN** 调用 `hotelling_t2_test(fp_a, fp_b, budget)`
- **THEN** 返回 `Verdict::Pass`

#### Scenario: 大距离 fingerprint 返回 Fail

- **GIVEN** 两个 fingerprint 的 T² 距离 ≥ `2 × confidence_threshold`
- **WHEN** 调用 `hotelling_t2_test(...)`
- **THEN** 返回 `Verdict::Fail`

#### Scenario: 边界带 fingerprint 返回 Inconclusive

- **GIVEN** 两个 fingerprint 的 T² 距离在 `[confidence_threshold, 2 × confidence_threshold)` 区间
- **WHEN** 调用 `hotelling_t2_test(...)`
- **THEN** 返回 `Verdict::Inconclusive`

### Requirement: Hotelling T² 统计量计算

The system MUST provide a pure-function API to compute the Hotelling T² statistic for behavioral fingerprint comparison.

#### Scenario: 单位协方差退化为欧氏距离平方

- **GIVEN** `pooled_cov = I`（4×4 单位矩阵）
- **WHEN** 调用 `hotelling_t2_statistic(mean_a, mean_b, I)`
- **THEN** 返回值 = `Σᵢ (mean_a[i] - mean_b[i])²`（欧氏距离平方）

#### Scenario: 已知解析解对比

- **GIVEN** 3 组已知解析解数据（手工构造 `(μ₁, μ₂, S)` 验证 T²）
- **WHEN** 调用 `hotelling_t2_statistic`
- **THEN** 返回值与解析解误差 < 1e-9

### Requirement: BehaviorFingerprint 提取

The system MUST extract a 4-dimensional `BehaviorFingerprint` from a sequence of `ToolResult`.

#### Scenario: 多结果聚合

- **GIVEN** `std::vector<ToolResult>` 包含 N 个执行结果（成功/失败 + latency + tokens）
- **WHEN** 调用 `compute_fingerprint(results)`
- **THEN** 返回的 `BehaviorFingerprint.features` 包含 `[success_rate, avg_latency_ms, avg_tokens, error_rate]`

#### Scenario: 空结果容错

- **GIVEN** 空 `std::vector<ToolResult>`
- **WHEN** 调用 `compute_fingerprint({})`
- **THEN** 返回的 `BehaviorFingerprint.features` 为全零（不抛异常）

### Requirement: RegressionBudget 配置

The system MUST accept a `RegressionBudget` struct to configure adaptive testing parameters.

#### Scenario: 默认值

- **GIVEN** 用户不指定 budget
- **WHEN** 调用 `hotelling_t2_test(fp_a, fp_b, RegressionBudget{})`
- **THEN** 使用默认值 `max_tokens=10000, adaptive_test_count=50, confidence_threshold=0.95, max_wallclock_ms=60000`

