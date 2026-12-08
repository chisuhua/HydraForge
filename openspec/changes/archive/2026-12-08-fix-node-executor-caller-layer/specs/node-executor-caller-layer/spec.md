# Spec — `node_executor` 的 `caller_layer` 缺失修复

## ADDED Requirements

### Requirement: DSL 工具分发 MUST 携带合法的 `caller_layer`

`NodeExecutor::dispatch_to_tool` 构造 `ToolCallContext` 时 MUST 设置 `caller_layer`，
其值 MUST 为 `"workflow"`（ADR-0004 五层模型里的 **L2 workflow 编排层**）。
MUST NOT 留空 —— 空值会让 `ToolCoordinator::execute` 的层级检查抛异常，
使「DSL `tool_call` 节点 + 裸 `ToolCoordinator`」这条路径恒失败。

#### Scenario: coordinator 路径上工具真的被调用

- GIVEN 一个 `NodeExecutor`，且注入了 `ToolCoordinator`
- AND 注册表里有一个 `ReadOnly` 且 `requires_approval_in_agent=false` 的工具
- WHEN 分发该工具的 `tool_call` 节点
- THEN 分发 MUST 成功（`ok == true`）
- AND 工具的 handler MUST 被调用**恰好一次**
- AND 错误码 MUST NOT 为 `Unknown`

#### Scenario: `caller_layer` 的值 MUST 是 `workflow`

- GIVEN 同上的场景
- WHEN 分发完成
- THEN `tool.audit.invoked` 事件的 `meta.caller_layer` MUST 等于 `"workflow"`
- AND 该值 MUST NOT 为空串

#### Scenario: 层级检查 MUST NOT 取代审批判定

- GIVEN 一个注入了 `ToolCoordinator` 的 `NodeExecutor`
- AND 注册表里有一个 `force_approval_always=true` 的工具
- WHEN 分发该工具
- THEN 审批回调 MUST 被调用
- AND 当审批回调拒绝时，该工具 MUST NOT 被执行
- AND 返回的错误码 MUST 为 `PermissionDenied`（MUST NOT 为 `Unknown` —— 后者意味着
  失败发生在审批判定**之前**）

### Requirement: `caller_layer` 缺失 MUST 保持可读的失败（不得消费侧默认化）

`parse_layer` MUST NOT 对空串或未知层名返回默认值。
`caller_layer` 缺失 MUST 仍以可读错误失败（`ErrorCode::Unknown` + 点明层名），
MUST NOT 被静默当作某个层放行。

#### Scenario: 生产侧遗漏仍是响亮失败

- GIVEN 一个 `ToolCallContext`，其 `caller_layer` 为空串
- WHEN 它被交给 `ToolCoordinator::execute`
- THEN MUST 返回 `ErrorCode::Unknown`
- AND 错误信息 MUST 点名 `caller_layer`（可读，不是空串或泛化文案）

### Requirement: 注册表元数据 MUST 在 coordinator 路径上可见

`NodeExecutor` 经 `ToolCoordinator` 分发工具时，传给策略的元数据 MUST 来自注册表
（MUST NOT 在调用点现造）—— 注册表声明的 `force_approval_always` /
`requires_approval_in_agent` MUST 决定审批结果。

#### Scenario: 注册表说免审批 ⇒ 放行

- GIVEN 注册表里一个 `ReadOnly` 且 `requires_approval_in_agent=false` 的工具
- WHEN 经 coordinator 路径分发
- THEN 该工具 MUST 被执行

#### Scenario: 注册表说强制审批 ⇒ 拦截

- GIVEN 注册表里一个 `force_approval_always=true` 的工具
- WHEN 经 coordinator 路径分发
- THEN 审批 MUST 发生（回调被调用）
- AND 审批被拒时该工具 MUST NOT 被执行
