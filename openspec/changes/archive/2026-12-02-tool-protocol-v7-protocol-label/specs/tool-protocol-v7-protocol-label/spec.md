# Spec — V7：协议标注键

## ADDED Requirements

### Requirement: 执行回路 MUST 在收尾处统一打协议标注

`execute_tool_calls` MUST 接受一个协议参数，并在**收尾处**（结果产出之后、截断之前）
把标注写入 `ToolResult.meta["protocol"]`。标注 MUST 覆盖**成功、失败与本地拒绝**
（未注册 / 审批拒绝 / hidden）全部路径，且 MUST 只被打一次。

标注值域 MUST 为 `{"native_tool_call", "free_text"}`，MUST NOT 混用。

#### Scenario: native 路径的成功与本地拒绝都被标注

- GIVEN 一个 registry 含可执行工具、未注册名、`kModelOnly` 工具与 `kHidden` 工具
- AND 执行回路以 native 协议执行这四种调用
- THEN 四条结果的 `meta["protocol"]` MUST 均为 `native_tool_call`
- AND 标注 MUST NOT 覆盖既有 meta 字段（如 `error_code`）

### Requirement: 回路之外产生的结果 MUST 不带协议键

执行回路的协议参数 MUST 有「不适用」的默认值；取该默认值时，结果 MUST **不带**
`protocol` 键。消费者 MUST 把键缺席读作「不适用」，MUST NOT 读作 native。

#### Scenario: 未指定协议的调用结果没有 protocol 键

- GIVEN 一个不带协议参数的执行回路调用
- WHEN 结果产出
- THEN 结果的 meta MUST NOT 含 `protocol` 键

### Requirement: provider 支持但调用失败时 MUST 不得降级为自由文本

能力位为 true 时，provider 返回错误 MUST 照原样上报，MUST NOT 触发自由文本解析。

#### Scenario: provider 报错时不触碰自由文本解析器

- GIVEN 一个能力位为 true 的装配
- AND provider 返回 `InvalidRequest` 错误
- WHEN harness 跑一次 run
- THEN 结果 MUST 为失败且错误信息 MUST 含 `InvalidRequest`
- AND 自由文本解析器的调用计数 MUST 不变

### Requirement: 阶段 F 的协议键 MUST NOT 与 protocol 键并存

阶段 F（临时形态）的退出条件是阶段 A 落地；阶段 A 落地后 MUST NOT 再产出
`protocol_stage` 键，结果 MUST NOT 同时含 `protocol` 与 `protocol_stage`。

#### Scenario: 阶段 F 不适用

- GIVEN 阶段 A 已落地
- WHEN 执行回路产出结果
- THEN 结果 MUST NOT 含 `protocol_stage` 键
