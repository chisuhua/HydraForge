# coding-agent-toolcall-streaming Specification

## Purpose
TBD - created by archiving change coding-agent-toolcall-streaming. Update Purpose after archive.

## Requirements

### Requirement: 工具轮流式能力 MUST 由独立能力位驱动且请求前判定

`ILLMProvider::ModelCapability` MUST 提供独立能力位 `ToolUseStreaming`（不得复用 `ToolUse`），
并 MUST 通过 `native_tool_streaming_capability(models)` 从能力表投影。
`TurnProviderAdapter` MUST 在构造期读取并缓存该能力位。
请求带 tools 且能力位为 false 时，adapter MUST 在发起流式请求之前回落 `generate()`。

#### Scenario: 能力位为 false 时零流式请求

- GIVEN 一个不宣告 `ToolUseStreaming` 的 provider（或能力表过滤装饰器剔除该位）
- WHEN 以带 tools 的请求调用 `TurnProviderAdapter::generate_stream`
- THEN HttpMockServer MUST 收到 0 次 `"stream":true` 请求、1 次 `"stream":false` 请求
- AND 返回结果 `ok == true` 且 `tool_calls` 非空

#### Scenario: 同一 adapter 只读取一次能力表

- GIVEN `TurnProviderAdapter` 构造完成
- WHEN 连续执行 N 轮请求
- THEN `available_models()` 调用次数 MUST 等于 1

### Requirement: 装饰器链 MUST 条件转发 tool_call 片段接口

L1 私有可选接口 `IToolCallChunkStream` MUST 为两件套：`next_chunk()` 与 `supports_tool_call_chunks() const`。
`CostTrackingDecorator::TrackingStream`、`ComplianceDecorator::ComplianceStream`、
`RateLimitDecorator::RateLimitStream` MUST 实现该接口并对其 `inner_` **条件转发**（递归查询）。
取流后的运行时探测 MUST 要求 `dynamic_cast<IToolCallChunkStream*>` 成功且
`supports_tool_call_chunks() == true`；否则 MUST 视为链断并回落 `generate()`，
不得静默丢 `tool_calls`。

#### Scenario: 链中间断链可在最外层判出并回落

- GIVEN 在 `CloudLLMAdapter` 与 `CostTrackingDecorator` 之间注入一个不转发 SPI 的包装流
- WHEN 以带 tools 的请求走流式
- THEN 最外层 `supports_tool_call_chunks()` MUST 返回 false
- AND adapter MUST 回落 `generate()`：`ok == true`、`tool_calls` 与直接 `generate()` 逐字相等、
  `harness.token.delta` 计数为 0
- AND 预算记录 MUST 出现恰好 1 次 `max_tokens` 兜底扣费

#### Scenario: 真实装饰链不断链

- GIVEN 经 `DSLEngine::decorate_provider` 装配的真实装饰链
- WHEN 以带 tools 的混合轮走流式
- THEN `dynamic_cast<IToolCallChunkStream*>` MUST 命中且 `supports_tool_call_chunks() == true`
- AND 首个 `harness.token.delta` MUST 早于整轮完成

### Requirement: provider 层 MUST 解析聚合 `delta.tool_calls` 并保真协议错误

cloud SSE 解析 MUST 覆盖：`arguments` 跨事件、`index` 交错/乱序/缺失、`id` 与 `name` 仅首片或非首片、
空 arguments、`content` 与 `tool_calls` 同事件或混排；`finish_reason` 尾块与 usage-only 尾块 MUST 不丢；
`data: {"error": ...}` 与 `!is_available()` 空流 MUST 置错误且 `ok=false`；
协议完整性失败（聚合为空 / 缺 id 或 name / arguments 非法 JSON / index 冲突）MUST 置 `ok=false` 且不执行工具。

#### Scenario: 交错 index 聚合逐字相等

- GIVEN 两个 tool_call 的 `index` 以 0,1,0,1 交错到达且 `arguments` 分片
- WHEN 走完流并聚合
- THEN 聚合结果的 `id` / `name` / `arguments` MUST 与期望逐字相等

#### Scenario: 协议完整性失败不静默当 respond

- GIVEN `finish_reason == "tool_calls"` 但聚合结果为空（或其他三种失败形态之一）
- WHEN adapter 返回 `TurnResponse`
- THEN `ok` MUST 为 false 且工具 MUST 未被执行

### Requirement: harness 取消终态与截断语义 MUST 可机判

流式读取被 `stop_token` 中断时，harness MUST 映射为 `stop_reason == "cancelled"`
（或 `harness.run.error.error_code == "Cancelled"`，非 `ProviderError`），且工具执行次数 MUST 为 0。
`finish_reason == "length"` 的截断判定 MUST 前移到 assistant 消息构造之前（扩展门控之后），
截断轮 MUST 不执行工具且 assistant 消息 MUST 不带 `tool_calls`（无悬挂 tool_calls）。

#### Scenario: 取消后不再执行工具

- GIVEN 一个在途的流式读取
- WHEN `stop_token.request_stop()` 被调用
- THEN `stop_reason` MUST 为 `"cancelled"` 或 error_code 为 `"Cancelled"`
- AND 工具执行次数 MUST 为 0

#### Scenario: 截断工具轮不执行工具

- GIVEN 一个 `finish_reason == "length"` 且含部分 `tool_calls` 的工具轮（流式与非流式各一例）
- WHEN harness 处理该轮
- THEN 工具执行次数 MUST 为 0、`stop_reason == "length"`
- AND conversation 与导出 messages 中 MUST 无悬挂 `tool_calls`

### Requirement: 生产接线 MUST 可达且流式路径 MUST 被真实走到

demo MUST 提供显式 opt-in 开关（默认关）；e2e MUST 以 `enable_streaming=true` + 带 tools 的 turn
经过 `DSLEngine::decorate_provider` 真实装饰链；用例 MUST 断言 `"stream":true` 请求数 ≥ 1
且 `harness.token.delta` 计数 > 0。非流式路径行为 MUST 逐字不变。

#### Scenario: e2e 走真实装饰链且非空流式断言

- GIVEN demo 显式开启流式且 provider 宣告 `ToolUseStreaming`
- WHEN 执行带 tools 的 turn
- THEN HttpMockServer MUST 收到至少 1 次 `"stream":true` 请求
- AND 该轮 `harness.token.delta` 计数 MUST 大于 0
