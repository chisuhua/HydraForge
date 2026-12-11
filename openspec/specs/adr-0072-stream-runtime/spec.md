# adr-0072-stream-runtime Specification

## Purpose
TBD - created by archiving change adr-0072-d1-stream-runtime-semantics. Update Purpose after archive.

## Requirements

### Requirement: IStreamHandle 契约层抽象 (含 producer 侧 push/close — per Oracle M1 修复)

The system SHALL provide an `IStreamHandle` interface in `include/agenticdsl/contract/i_stream_handle.h` as a uniform abstraction for runtime streaming callbacks from NodeExecutor to consumers. `IStreamHandle` MUST be independent of `IGenerationStream` (per ADR-0001) and MUST support **5 虚函数** (consumer 侧 3 + producer 侧 2):

**Consumer 侧 (pull-based):**
- `std::optional<std::string> next(std::stop_token token)` — pull-based chunk retrieval, returning `std::nullopt` when stream ends
- `bool is_active() const` — returns true until `next()` returns `std::nullopt` or `stop_token` triggered
- `std::optional<LLMError> error() const` — returns error if stream aborted (after is_active() == false); `nullopt` = 正常 EOF

**Producer 侧 (per Oracle M1 修复, 避免 NodeExecutor 持有 IStreamHandle* 但无写入通道):**
- `virtual void push(std::string chunk) = 0` — producer (NodeExecutor) 写入一个 chunk; CallbackStreamHandle 内部同步触发 on_chunk + 入队; BufferedStreamHandle 仅入队
- `virtual void close(std::optional<LLMError> err = std::nullopt) = 0` — producer 终止流; `nullopt` = 正常 EOF, `LLMError{Code::Cancelled}` = 取消, 其他 Code = producer error; close 后 is_active() == false 且后续 push() MUST 为 no-op

#### Scenario: 拉取 chunk 直到结束
- **WHEN** consumer repeatedly calls `next(token)` while `is_active()` returns true
- **THEN** system returns successive non-empty chunks followed by `std::nullopt` when stream completes; `error()` MUST return nullopt (正常 EOF)

#### Scenario: Producer 侧 push 写入
- **WHEN** NodeExecutor calls `sink_->push("chunk_data")` after synchronous execution completion
- **THEN** system stores chunk internally (queue entry for BufferedStreamHandle; sync callback + queue entry for CallbackStreamHandle); subsequent `next(token)` returns the pushed chunk

#### Scenario: Producer 侧 close 终止
- **WHEN** NodeExecutor calls `sink_->close(std::nullopt)` (normal EOF) OR `sink_->close(LLMError{Code::X, ...})` (producer error)
- **THEN** system MUST mark is_active() == false AND populate error() with the provided error (or nullopt for normal EOF); subsequent `next()` MUST return `std::nullopt`; subsequent `push()` MUST be no-op (idempotent)

#### Scenario: stop_token 中断传播 (消费者侧闭环 — per Oracle M3 修复)
- **WHEN** consumer holds stop_source and calls `next(token)` where `token.stop_requested() == true`
- **THEN** system MUST return `std::nullopt` immediately AND set internal `is_active() == false` AND populate `error()` with `LLMError{Code::Cancelled, ...}` (consumer-side cancel observation, NOT NodeExecutor entry token)

#### Scenario: 三态区分 (EOF / Cancel / Producer Error)
- **WHEN** stream ends via normal close (nullopt), consumer cancel (stop_token), or producer close(err)
- **THEN** consumer can distinguish via `error()`: `nullopt` = EOF, `LLMError{Code::Cancelled}` = cancel, other Code = producer error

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

### Requirement: NodeExecutor 持有 IStreamHandle* 注入点 (per Oracle B2)

The system SHALL provide `NodeExecutor::set_stream_sink(IStreamHandle* sink)` API (raw pointer, no ownership transfer), analogous to `set_tool_coordinator(ToolCoordinator*)` (per `node_executor.h:75`). Sink MUST be set BEFORE any stream node execution; nullptr = disabled.

#### Scenario: 注入 sink 后 stream 节点推送
- **WHEN** `set_stream_sink(sink_ptr)` called with valid pointer AND stream node executes
- **THEN** NodeExecutor writes chunks via `sink_ptr->push(chunk)` after synchronous completion (per Oracle M2 修复, 走 producer 侧 API 而非 next())

#### Scenario: 注入 nullptr 后 stream 节点退化
- **WHEN** `set_stream_sink(nullptr)` called AND stream node executes
- **THEN** NodeExecutor skips sink interaction (per R2 Scenario "stream_sink_ 未设置"), behavior consistent with non-stream

### Requirement: stop_token 消费者侧取消闭环 (per Oracle M3 修复)

The system MUST support `std::stop_token` propagation via **consumer-side `next(token)` calls** (not via NodeExecutor entry). Per Wave 3-A Phase B (OpenSpec `chat-async-io-cancellation-chain`), `dispatch_to_tool` accepts `std::stop_token` parameter; however `execute_node(Node*, Context, BudgetChecker)` (`node_executor.h:60`) has NO stop_token parameter and `execute_tool_call` does NOT forward a token to `dispatch_to_tool` (`node_executor.cpp:187`). **V1 取消观察在消费者侧闭环**: consumer 持有 stop_source, 调用 `next(token)` 传入 token, handle 在 next() 内部检查 stop_requested() 决定是否终止. 无需新增 execute_node token 参数.

#### Scenario: 取消时立即终止流 (消费者侧)
- **WHEN** consumer holds stop_source and triggers `request_stop()` → `token.stop_requested() == true` BEFORE calling `next(token)`
- **THEN** `next(token)` MUST return `std::nullopt` immediately AND `error()` MUST return `LLMError{Code::Cancelled}` within 100ms

#### Scenario: 取消时立即终止流 (流进行中)
- **WHEN** consumer triggers `request_stop()` while a chunk is mid-push (NodeExecutor 正在 push chunk N)
- **THEN** push 完成, `next(token)` 后续调用 MUST 返回 `std::nullopt` + `error() = Cancelled` (cancel 在 next() 入口观察, push 已发生无法撤回)

### Requirement: 2 个 IStreamHandle 参考实现 + RAII 顺序

The system SHALL provide 2 reference implementations of `IStreamHandle` in `src/common/runtime/stream_handle.{h,cpp}`:

- `BufferedStreamHandle` — internal `std::queue<std::string>` + mutex; push() 入队, next() 拉取; close() 标记 EOF
- `CallbackStreamHandle` — internal bounded queue (capacity=32, full → producer blocks via CV) + mutex + registered `std::function<void(std::string)>` invoked synchronously on each push; next() pulls from queue

**Handle RAII 顺序 (per Metis Decision 7, 修订 per Oracle 非阻塞建议)**: handle 析构 MUST: (1) mark inactive (under mutex); (2) clear pending queue; (3) clear callback std::function (防止 push 路径悬空调用); (4) notify_all() 唤醒阻塞在满队列上的 push 等待者 (针对 CallbackStreamHandle) — V1 无独立 producer 线程, 无需 join.

#### Scenario: BufferedStreamHandle pull 累积模式
- **WHEN** producer calls `push("A")`, `push("B")`, `push("C")` then `close()`
- **THEN** consumer can call `next()` 3 times retrieving "A", "B", "C" respectively, then `std::nullopt` for EOF; `error()` returns nullopt

#### Scenario: CallbackStreamHandle push + pull 双接口
- **WHEN** producer calls `push(chunk)` AND `on_chunk` callback is registered
- **THEN** callback is invoked synchronously (push-driven, 用于 UI 实时渲染) on each push; next() also pulls from bounded queue (pull-driven, 用于异步消费); if queue full (32), push blocks via CV until consumer drains

#### Scenario: handle 析构 RAII 顺序保证
- **WHEN** `~BufferedStreamHandle()` or `~CallbackStreamHandle()` is invoked
- **THEN** system MUST execute RAII sequence (mark inactive under mutex → clear queue → clear std::function callback → notify_all CV waiters); no use-after-free, no deadlock, no callback to destructed object

### Requirement: 同步路径行为不变 (向后兼容契约)

The system SHALL guarantee that when `metadata["stream"] != true` (缺省 / false / 字符串 "true" / 数字 1 / null), `execute_tool_call` / `execute_dsl_node` behavior is 100% identical to pre-stream-runtime ship. No timing changes, no exception type changes, no Context mutation changes.

#### Scenario: 既有 100+ 测试零回归
- **WHEN** `stream_sink_` is nullptr AND metadata has no "stream" key (既有 fixture 默认状态)
- **THEN** all existing tests (test_basic, test_executor, test_execute_parallel 等) MUST pass without any modification

#### Scenario: 严格 JSON true 触发判断
- **WHEN** `metadata["stream"]` is string "true" OR number 1 OR null (非 JSON boolean true)
- **THEN** system MUST execute synchronously (NOT trigger stream path); only JSON boolean true triggers streaming

#### Scenario: stream: false 显式声明也走同步路径
- **WHEN** `metadata["stream"] == false` (explicit false) AND sink is set
- **THEN** system MUST execute synchronously, ignore sink; behavior identical to no metadata key case
