# dsl-call-realtime Specification

## Purpose

让 `dsl_call` 节点的流式输出从「完成后切片回放」变为「**边生成边推**」的真流式 ——
走**既有 provider 侧通路**（provider 的 delta），**不是**把工具侧拉成 pull。

**四条不可省略的边界**：
1. **真流式依赖 LLM 工具提供流式能力** —— 不能提供时 MUST 退化为「一次性交出」（≡ 回放）。
   ⇒ **不得**宣称「`dsl_call` 一定实时」；调用方 MUST 靠**逐次**返回的 `delivery_mode`
   （`kLiveDelta` / `kOneShot`）判断 ⇒ **静态** `supports_streaming()` 不足以回答
   （仓内已实证「**有流接口 ≠ 真流式**」：部分 provider 的 `generate_stream` 是「先取全文再切片」）。
2. **接口扩展不动既有 vtable** —— 流式能力走**两个独立可选接口**
   （`ILLMToolStreaming` / `IToolRegistryStreaming`）⇒ 既有 `ILLMTool` / `IToolRegistry` 的 vtable
   **一个槽位都不动** ⇒ 旧插件零影响（非纯虚方法只保证**源码**兼容，**不**保证 vtable 安全）。
3. **字节契约不变** —— sink 收到的仍是 **JSON 字符串编码**（真流式下为首块带起始引号、末块带结束引号的
   增量分片）⇒ 与回放路径**逐字节一致**。
4. **流终止语义有定义** —— 前导纯空白暂存 / 整份空白**零外发** + 错误关闭 / 失败保留已发部分 +
   `close(error)` / 取消 `close(Cancelled)`；**同一 sink 同时只允许一个活动流**（并行流式节点串行化）。

> 决策来源：change `2026-12-11-dsl-call-realtime-streaming`（归档 2026-12-11）；
> 父决策 ADR-0072 v1.1 amendment §D2-b（明确「走既有 provider 侧通路，而不是把工具侧拉成 pull」）。

## Requirements

### Requirement: LLM 工具 MUST 有流式能力接口，且既有实现 MUST 零改动

`ILLMTool` MUST 提供 `generate_stream(prompt, params, on_chunk)`。
其**默认实现** MUST 为「调用 `generate()` 后**一次性**交出全文」⇒
既有的 LLM 工具实现（`LlamaTool` / examples / 测试 mock）MUST **无需修改**即可编译，
且其行为 MUST 退化为「一次性交出」（**不是**流式）。

`IToolRegistry` MUST 提供 `call_llm_tool_stream(...)`，且该方法 MUST 是**非纯**虚函数
（纯虚会**破坏**既有实现，含独立仓插件）⇒ 默认实现同样为「一次性交出」。

#### Scenario: 既有实现零改动仍可用

- GIVEN 一个只实现了 `generate()` 的既有 LLM 工具
- WHEN 调用 `generate_stream(...)`
- THEN MUST 编译通过，且 `on_chunk` MUST 被调用**恰好一次**、内容为 `generate()` 的全文
- AND `IToolRegistry` 的既有实现 MUST 无需新增任何方法

### Requirement: 支持流式的 LLM 工具 MUST 真流式，且终态文本 MUST 正确

支持流式的 LLM 工具 MUST **边生成边**回调增量块；调用方 MUST 能据此**在生成完成之前**观察到内容。
终态（写入 `output_key` 的文本）MUST 等于**完整**响应 —— 增量累加的结果 MUST 与一次性生成一致。

#### Scenario: 首个块早于终态

- GIVEN 一个分多段生成的 LLM 工具
- WHEN 以流式调用
- THEN 首个 `on_chunk` MUST 在生成完成**之前**被调用（判别力点：与「先拿全文再切片」的区别）

#### Scenario: 累加得正确全文

- GIVEN 一个产出多段增量且总文本为 T 的 LLM 工具
- WHEN 以流式调用并累加增量
- THEN 累加结果 MUST 等于 T（**不得**重复、截断或乱序）

#### Scenario: 回退到一次性交出时语义不变

- GIVEN 一个**不支持**流式的 LLM 工具（默认实现）
- WHEN 以流式调用
- THEN `on_chunk` MUST 只被调用一次，内容为全文 ⇒ 语义**等同**「一次性交出」，
  不得声称「已实时」

### Requirement: `dsl_call` 的流式内容 MUST 过脱敏闸

`dsl_call` 的流式块 MUST 与其他流式内容一样经过脱敏闸（有 redactor 时）。
⚠️ LLM 工具**不携带** `ToolMetadata` ⇒ 该路径**不适用**「敏感 ⇒ 不产流」，
但 MUST 施加基础凭证扫描。

#### Scenario: 标记串被脱敏

- GIVEN 一个产出含标记串 `LEAK-<uuid>` 的 LLM 工具，且注入了 redactor
- WHEN 以流式调用
- THEN sink MUST NOT 收到该标记串

### Requirement: 契约 MUST 写明真流式的**能力依赖**

契约 MUST 写明：`dsl_call` 的流式是**真流式**，但**依赖 LLM 工具提供流式能力**；
不支持时退化为「一次性交出」（≡ 回放语义）。MUST NOT 宣称 `dsl_call` 一定实时。
调用方 MUST 能**区分**该 LLM 工具是真流式还是一次性。

#### Scenario: 文档不夸大

- GIVEN 阅读 `docs/specs/dsl.md` 的 `dsl_call` 流式说明
- WHEN 查找「实时」相关表述
- THEN MUST 同时读到「依赖 LLM 工具能力」与「否则退化为一次性交出」两条限定
