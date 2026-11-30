# Spec — deferred 工具按需激活（1.4b1）

## ADDED Requirements

### Requirement: deferred 工具的可发现性

未激活的 deferred 工具 MUST 以「名字 + 一行描述」的形式出现在 provider 请求的 system 消息中，
且 MUST NOT 出现在 provider 的 `tools` 字段里。

#### Scenario: 激活前的可见形态

- **GIVEN** 一个 `kDeferred` 工具与一个 `kDirect` 工具
- **WHEN** 第一次向 provider 发请求
- **THEN** `tools` 数组 MUST 只含 `kDirect` 工具
- **AND** system 消息 MUST 含 deferred 工具的 name 与 description
- **AND** system 消息 MUST NOT 含该工具的 `input_schema`

#### Scenario: 无 deferred 时不注入索引

- **GIVEN** 全部工具都是 `kDirect`
- **WHEN** 组装请求消息
- **THEN** MUST NOT 出现 `[available tools]` 段落

### Requirement: 按需激活

模型按名调用一个「当前只在索引里」的工具时，MUST 激活该工具并执行该次调用。

#### Scenario: 首次按名调用即激活并执行

- **GIVEN** 一个 `kDeferred` 工具 `T`
- **WHEN** 模型在首轮响应里按名调用 `T`
- **THEN** 该次调用 MUST 执行成功（不得被当作「未注册」拒绝）
- **AND** `T` MUST 被记入会话级激活集

#### Scenario: 激活后的下一轮带完整 schema

- **GIVEN** 上一轮已激活 `T`
- **WHEN** 下一轮请求组装声明集
- **THEN** `tools` 数组 MUST 含 `T`
- **AND** `T` 的 `input_schema` MUST 为完整对象（不得是降级的空 schema）
- **AND** `T` MUST NOT 再出现在 deferred 索引里

#### Scenario: 激活状态是会话级

- **GIVEN** 同一 harness 的第一次 run 已激活 `T`
- **WHEN** 同一 harness 的第二次 run 发出首个请求
- **THEN** 该请求的 `tools` 数组 MUST 已含 `T`

#### Scenario: 未知工具不被激活

- **GIVEN** 一个既不在声明集、也不在 deferred 索引里的工具名 `X`
- **WHEN** 模型按名调用 `X`
- **THEN** 该次调用 MUST 被拒绝（`ErrorCode::ToolNotRegistered`）
- **AND** `X` MUST NOT 进入激活集

### Requirement: 可见性计数随激活变化

每轮的 turn 事件 MUST 携带**该轮重算后**的三个计数。

#### Scenario: 激活前后计数变化

- **GIVEN** 1 个 direct + 1 个 deferred 工具
- **WHEN** 第一轮发出 turn 事件
- **THEN** `tools_declared` MUST 为 1 且 `tools_deferred` MUST 为 1
- **WHEN** deferred 工具被激活后发出下一轮的 turn 事件
- **THEN** `tools_declared` MUST 为 2 且 `tools_deferred` MUST 为 0
