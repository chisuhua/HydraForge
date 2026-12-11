## MODIFIED Requirements

### Requirement: 2 类节点 (tool_call / dsl_call) 运行时流式触发 (scope 收缩 per Oracle B1, push 语义 per Oracle M2)

The system SHALL enable `tool_call` and `dsl_call` nodes to emit streaming chunks at runtime when `Node::metadata["stream"] == true` (per ADR-0072 D1 阶段 A parser 字段). Scope: ONLY 2 类已存在节点; `shell_exec` NodeType 不存在 (per `node.h:22-34`, `dsl.md:929` 自标 "🔮 Planned"), W5 parser 提案交付.

**tool_call 的 V1 诚实化语义不变 (per Oracle B3)**: 节点仍走同步执行路径 (tool_call 调 `call_tool` 同步返回完整 ToolResult); 流式触发指完成后将 ToolResult 切片为 N 个 chunk 通过 **producer 侧 `sink_->push(chunk)`** 写入 (per Oracle M2 修复, 不调用 `next()`). Consumer 通过 pull 侧 `next(token)` 消费.

**dsl_call 的 V2 真流式语义（2026-12-11，change `2026-12-11-dsl-call-realtime-streaming`）**: 当该 LLM 工具**提供**流式能力时，
`dsl_call` **边生成边推** provider 的 delta（走 `ILLMToolStreaming` / `IToolRegistryStreaming` 两个**独立可选接口**，
既有 `IToolRegistry` / `ILLMTool` 的 vtable 零变化）⇒ **不再是**「同步拿全文再切片」。
⚠️ **真流式依赖 LLM 工具提供流式能力**：不能提供时 MUST 退化为「一次性交出全文」（≡ V1 切片回放语义）⇒
**不得**宣称「`dsl_call` 一定实时」；调用方 MUST 靠**逐次**返回的 `delivery_mode`
（`kLiveDelta` = 本次真流式 / `kOneShot` = 本次一次性）判断 ⇒ **静态** `supports_streaming()` 不足以回答
（仓内已实证「**有流接口 ≠ 真流式**」：部分 provider 的 `generate_stream` 是「先取全文再切片」）。

**切片源 (per Oracle 非阻塞建议)**: tool_call 切片 `tool_result.data.dump()` (JSON 序列化); dsl_call 切片产出值 (result Context delta), 非整 Context 避免泄漏其他 key.
⚠️ `dsl_call` 的**字节契约不变**：sink 收到的仍是 **JSON 字符串编码**（真流式下为首块带起始引号、
末块带结束引号的增量分片）⇒ 与回放路径**逐字节一致**。

**流终止语义（2026-12-11）**: 前导纯空白 MUST 先暂存、遇首个非空白再按原顺序释放；整份纯空白 ⇒
**零 chunk 外发** + `close(error)`；失败 ⇒ 已发部分**保留** + `close(error)`；取消 ⇒ `close(Cancelled)`；
成功 ⇒ `close(nullopt)`。**同一 sink 同时只允许一个活动流**（并行流式节点串行化）。

#### Scenario: tool_call 节点 stream: true 触发切片回放
- **WHEN** `execute_tool_call(node, ctx)` is called AND `node->metadata["stream"]` is JSON boolean `true` AND `stream_sink_` is set
- **THEN** system executes synchronously (call_tool), then slices `tool_result.data.dump()` text into N chunks (N = ceil(text.size() / 64)) and **writes via `sink_->push(chunk)`** one-by-one (per M2); finally calls `sink_->close(std::nullopt)` for normal EOF

#### Scenario: tool_call 节点 stream 缺省走非流式路径
- **WHEN** `execute_tool_call(node, ctx)` is called AND `node->metadata` has no `"stream"` key OR `metadata["stream"] == false` OR non-boolean
- **THEN** system MUST execute synchronously (existing behavior unchanged), no sink interaction

#### Scenario: dsl_call 节点 stream: true 触发 Context 切片回放
- **WHEN** `execute_dsl_node(node, ctx)` is called AND `node->metadata["stream"]` is JSON boolean `true` AND `stream_sink_` is set AND the LLM tool **provides** streaming support
- **THEN** system MUST **push each provider delta as it arrives**（不等全文生成完）⇒ 首个 chunk MUST 早于流结束
- AND（不支持流式时）MUST 退化为「一次性交出 + 切片回放」—— 见下一 Scenario
- AND 终态（写入 `output_key` 的文本）MUST 等于**完整**响应
- AND sink 收到的字节拼起来 MUST 等于 `nlohmann::json(full_text).dump()`（逐字节，JSON 字符串编码）

#### Scenario: dsl_call 节点 stream: true 在**不支持流式**时退化为一次性交出
- **WHEN** `execute_dsl_node(node, ctx)` is called AND `node->metadata["stream"]` is JSON boolean `true` AND `stream_sink_` is set AND the LLM tool does **NOT** provide streaming support
- **THEN** system MUST fall back to the existing one-shot path（`call_llm_tool` + 切片回放），行为与改动前一致
- AND 本次调用的 `delivery_mode` MUST 为 `kOneShot`（**不得**被记为真流式）

#### Scenario: stream_sink_ 未设置走非流式路径
- **WHEN** `metadata["stream"] == true` BUT `stream_sink_ == nullptr`
- **THEN** system MUST execute synchronously and emit a stderr warning `[WARN] stream:true ignored: no sink registered`; behavior consistent with non-stream path
