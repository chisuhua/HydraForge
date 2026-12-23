# ADR-0096 Loop Execution Scope Authority 实施范围审计

> **生成时间**: 2026-12-23 (docs_drift_audit Scenario 4 修正)
> **关联 ADR**: [adr-0096-loop-execution-scope-authority.md](adr-0096-loop-execution-scope-authority.md)
> **状态**: ✅ Approved（ADR 已签批）；E1/E1.5/E2 已归档，V2/V5/V6 有显式残留（见 ADR 正文）

## Drift 摘要

`docs_drift_audit.py` Scenario 4：ADR 声称 ✅ Approved，但 1/6 个描述的类未在 `src/include` 中找到。

## 原始描述 vs 实际实施

| ADR 描述的类/结构 | 实际状态 | 实际位置 | 备注 |
|-------------------|---------|----------|------|
| `HarnessRunResult` | ✅ 已实现（不在 `src/include`） | `pdk/chat_session/src/agent_harness.h` | PDK harness 内部结构；通过 `ChatSession`/harness 接口使用 |
| `ToolCallContext` | ✅ 已实现 | `src/common/policy/execution_policy.h` | 含 `run_scope`/`run_ledger` 等字段 |
| `RunScope` | ✅ 已实现 | `src/common/policy/execution_policy.h` | provider resolver + cancel token |
| `RunLedger` | ✅ 已实现（内部头） | `src/common/runtime/run_ledger.h` | 不进 PDK 发布面（design 决策） |
| `BudgetController` | ✅ 已实现 | `src/modules/budget/budget_controller.h` | set_run_ledger() / projected_tokens_consumed() |
| `ChatResult` | ✅ 已实现 | `include/agenticdsl/pdk/chat_session.h` | PDK 发布面 |

## 分类详情

- `HarnessRunResult`：实现位于 PDK 内部头（`pdk/chat_session/src/agent_harness.h`），非 `src/include` 公共头；这是有意的模块边界（harness 内部类型），非缺失实现。
- 其余类均已在对应层落地；ADR-0096 V2/V5/V6 仍有显式残留子项（见 ADR Verification/残留子项归属），不影响“已实现定位”。
