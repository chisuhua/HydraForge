# loop-subengine-policy-audit-v2-v4-closure Specification

## Purpose
记录 ADR-0097 V2/V3/V4 的子引擎安全闭环契约（as-built）：子引擎失败的错误码必须端到端保真（`loop/run` / `loop/execute_plan` 不得把 `ExecutionResult.error_code` 折叠为 `Unknown`），父子引擎的审批拒绝必须逐层传播且逐层可辨来源，审批去重必须只问一次只审计一次，实际 loop 路径的审计记录必须对父侧可断言（无 bus 仍审计、五字段齐备、审计写失败 fail-closed）。

## Requirements

### Requirement: 子引擎错误码 MUST 端到端保真

`loop/run` 与 `loop/execute_plan` 的子引擎失败 MUST 透传子引擎 `ExecutionResult.error_code`，MUST NOT 折叠为 `Unknown`（仅 `error_code` 缺失时保留 `Unknown`）；错误码 MUST 同时出现在 loop 工具返回 JSON 的 top-level `error_code`、`ToolResult.meta.error_code`、`tool.execution.end` 的 `args.error_code` 与 `tool.audit.completed` 的 `args.error_code` / `meta.error_code`

#### Scenario: 子引擎失败错误码全链保真

- **WHEN** `loop/run` 或 `loop/execute_plan` 的子引擎返回 `PermissionDenied` 或 `ToolNotRegistered`
- **THEN** 工具消息、harness meta、`tool.execution.end`、`tool.audit.completed` 四处错误码均为同一精确码，MUST NOT 为 `Unknown`

### Requirement: 父子引擎审批拒绝 MUST 逐层传播

测试 MUST 构造真实父子引擎嵌套链（父引擎 → 子引擎携带父策略与共享 transport）验证父拒绝 ⇒ 子拒绝，并逐层保留 `caller_source`；本 change MUST NOT 为生产 `loop/*` 新增宿主 → 工具策略透传通道

#### Scenario: 父拒绝传播到子引擎

- **WHEN** 父引擎对需审批调用作出拒绝判定且子引擎继承同一策略
- **THEN** 子引擎调用同样被拒绝且审计记录中 `caller_source` 可辨来源层级

### Requirement: 审批去重 MUST 只问一次且只审计一次

并行审批 MUST 使用确定性 barrier 与显式短超时（≤200ms）并满足总耗时上限（<5s），MUST NOT 以 `sleep` 轮询；同一 `tool_call_id` MUST 只触发一次审批询问与一次审计记录

#### Scenario: 并行审批只问一次只审计一次

- **WHEN** 两条并发路径同时触发同一需审批调用
- **THEN** 审批询问与审计各发生一次、总耗时在上限内且无死锁

### Requirement: 实际 loop 路径审计 MUST 对父侧可断言

`apply_loop_subengine_contract` 创建的 `InMemoryAuditSink` MUST 由父侧以 `shared_ptr` 持有并按 invocation 隔离；审计记录 MUST 含 caller/source、tool、policy_result、trace_id、tool_call_id 五字段；审计明细 MUST NOT 进入模型可见 JSON

#### Scenario: 无 bus 时父侧仍可读审计记录

- **WHEN** 子引擎在无 `IInteractionBus` 的实际 loop 路径触发危险或被拒绝调用
- **THEN** 父侧读到五字段齐备的审计记录且工具返回 JSON 不含审计明细
