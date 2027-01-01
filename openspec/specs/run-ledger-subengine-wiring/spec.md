# run-ledger-subengine-wiring Specification

## Purpose
TBD - created by archiving change run-ledger-subengine-wiring. Update Purpose after archive.

## Requirements

### Requirement: RunLedger 接线面 MUST 覆盖子引擎 / generate_subgraph / ProviderLLMTool（非流式 + 流式）

挂载 run ledger 的 run 内，每次真实 provider 响应 MUST 只记一次账（同一 run ledger，`issue_call_id()` 签发 + `submit` 幂等）；子引擎（`loop/meta_loop` / `loop/run` / `loop/execute_plan`）、`generate_subgraph`、`ProviderLLMTool`（非流式 + 流式）MUST 经 `RunLedger::admit`/`submit` 入账。

#### Scenario: 混合 run 内层调用入账

- **WHEN** harness turn 调 `loop/meta_loop` → `generate_subgraph` → 内层 provider 响应
- **THEN** 账本新增 1 条且 `sum(provider_usage) == run_ledger == 投影`（token 维）

### Requirement: `admit` 与 `submit` 之间的早退路径 MUST 调 `release`

`admit` 与 `submit` 之间的失败/取消/异常早退 MUST 调 `release`；已 `submit` 后 MUST NOT `release`；早退后 `inflight_calls()` 归零。

#### Scenario: ExtensionDenied 早退不泄漏

- **WHEN** harness 在 `admit` 后因 `ExtensionDenied` 早退（`agent_harness.cpp:560-568`）
- **THEN** 预留被 `release`，`inflight_calls()` 归零

### Requirement: 账本投影 MUST 只读账本且 MUST NOT 与本地计数双计

`HarnessRunResult` / `ChatResult` / `projected_tokens_consumed()` 等投影 MUST 只读 `run_ledger`；MUST NOT 与 `CostTracker` / `ToolRegistry::cost_callback_` / `TrackingStream` 双计。

#### Scenario: 同一响应只计一次

- **WHEN** 一次 provider 响应经 `CostTrackingDecorator` 与 `RunLedger::submit`
- **THEN** `entry_count() == 1 && commit_count() == 1`；重复 `submit(same_call_id)` 仍为 1

### Requirement: 未挂账本路径行为 MUST 逐字不变

未挂 run ledger 的路径（legacy / 无 ledger）行为 MUST 逐字不变。

#### Scenario: 未挂账本回归

- **WHEN** 未挂 ledger 的既有用例运行
- **THEN** 行为与改动前逐字一致
