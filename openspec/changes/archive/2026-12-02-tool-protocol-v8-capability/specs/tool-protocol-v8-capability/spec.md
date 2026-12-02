# Spec — V8：能力表驱动的 fallback（装配期能力位）

## ADDED Requirements

### Requirement: 能力位必须以装配期布尔进入 harness

`HarnessConfig` MUST 携带 `std::optional<bool> supports_native_tool_calls`，
`ChatSession` MUST 提供公开入口 `set_model_capabilities(std::optional<bool>)`，
`AgentHarness` MUST 提供 `set_model_capabilities(std::optional<bool>)`。

宿主 MUST 在**持有 `ILLMProvider` 的装配点**读取 `available_models()` 并把结论传给该入口。
能力位 MUST NOT 从配置文件或环境变量直填。

#### Scenario: capable provider 装配后声明集非空

- GIVEN 一个 `available_models()` 宣告 `ToolUse` 的 provider
- AND 宿主调用 `ChatSession::set_model_capabilities(true)`
- WHEN harness 发起一次 turn
- THEN `TurnRequest.tools` MUST 非空
- AND 其条目 MUST 含被点名的工具

#### Scenario: 能力位是能力表的唯一投影

- GIVEN 能力表为空
- WHEN 宿主据此装配能力位
- THEN 能力位 MUST 为 `false`
- AND GIVEN 能力表只宣告 `Chat`（llama / 本地口径）
- THEN 能力位 MUST 为 `false`
- AND GIVEN 能力表宣告 `ToolUse`
- THEN 能力位 MUST 为 `true`

### Requirement: 能力位未填必须在 run 启动即 fail-fast

能力位为 `nullopt` 时，`AgentHarness::run()` MUST 在**任何 provider 调用之前**失败：
`ok` MUST 为 false、`stop_reason` MUST 为 `error`、错误信息 MUST 含 `available_models` 字样，
并 MUST 发出 `harness.run.error`（`error_code == "CapabilityUnknown"`）。

#### Scenario: 未装配能力位时 run 立即失败

- GIVEN 一个 harness，其配置未填能力位
- WHEN 调用 `run()`
- THEN 结果 MUST 为 `ok == false` 且 `stop_reason == "error"`
- AND 错误信息 MUST 含 `available_models`
- AND provider MUST 未被调用
- AND MUST 发出 `harness.run.error` 且其 `error_code` MUST 为 `CapabilityUnknown`

### Requirement: 不支持原生协议时必须走自由文本 fallback 且保持正向可用

能力位为 `false` 时，harness MUST NOT 下发 `tools` 字段（`TurnRequest.tools` MUST 为空），
MUST 通过 system 消息告知可调用的工具名，MUST 能从自由文本中还原出工具调用并执行它
（结果回填进下一轮上下文）。

解析器 MUST 是**公共单一实现**，插件与 harness MUST 共用同一份代码。

#### Scenario: incapable provider 下模型仍能成功调用一次工具

- GIVEN 一个 `available_models()` 不宣告 `ToolUse` 的 provider
- AND 宿主调用 `ChatSession::set_model_capabilities(false)`
- WHEN 模型以自由文本（`{"name": ..., "arguments": {...}}`）指定一次工具调用
- THEN `TurnRequest.tools` MUST 为空
- AND 该工具 MUST 被真实执行一次
- AND 其结果 MUST 以 `role:"tool"` 回填进下一轮请求
- AND system 消息 MUST 列出可调用的工具名

#### Scenario: 原生路径不得调用自由文本解析器

- GIVEN 能力位为 `true`
- WHEN harness 处理一次 provider 响应
- THEN 自由文本解析器 MUST NOT 被调用
- AND 协议选择 MUST NOT 随模型输出形态变化
