# Spec — `model_only` 档与审批门控（1.4b3）

## ADDED Requirements

### Requirement: model_only 工具的可见性与门控

`kModelOnly` 工具 MUST 出现在 provider 的声明集里（含完整 schema），但 MUST 在执行前通过审批门。

#### Scenario: model_only 工具对模型可见

- **GIVEN** 一个 `kModelOnly` 工具
- **WHEN** 组装 provider 请求
- **THEN** `tools` 数组 MUST 含该工具
- **AND** 其 `input_schema` MUST 为完整对象

#### Scenario: 未注入审批门 ⇒ 默认拒绝

- **GIVEN** 未注入审批门
- **WHEN** 模型调用一个 `kModelOnly` 工具
- **THEN** 结果 `ok` MUST 为 `false`
- **AND** `error_code` MUST 为 `ErrorCode::PermissionDenied`
- **AND** `tool.execution.end` MUST 仍然发出

#### Scenario: 注入审批门 ⇒ 由门决定

- **GIVEN** 注入了一个审批门
- **WHEN** 模型调用一个 `kModelOnly` 工具
- **THEN** 审批门 MUST 被调用**恰好一次**
- **AND** 门返回 true ⇒ 工具 MUST 执行成功
- **AND** 门返回 false ⇒ 结果 MUST 为 `ok=false` + `ErrorCode::PermissionDenied`

### Requirement: 可见性计数

每轮的 turn 事件 MUST 携带该轮声明集里 `model_only` 工具的数量。

#### Scenario: model_only 计数

- **GIVEN** 一个 `kModelOnly` 工具与一个 `kDirect` 工具
- **WHEN** 发出 `harness.turn.start`
- **THEN** payload MUST 含 `tools_model_only == 1`
