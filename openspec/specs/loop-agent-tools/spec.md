# loop-agent-tools Specification

## Purpose
TBD - created by archiving change 2026-09-16-loop-agent-tools. Update Purpose after archive.
## Requirements
### Requirement: loop/decide_react 三级解析协议
The `loop/decide_react` tool MUST parse an LLM response text into a ReAct decision using a 3-level fallback: (L1) whole-response JSON in OpenAI function_call style (`name`+`arguments`) or `tool`+`args` style; (L2) XML tags `<tool>name</tool><args>{json}</args>`; (L3) `Final Answer:` keyword or unparseable input → final path. Unparseable LLM output MUST NOT be treated as an error — it MUST return `ok=true, final=true` with the original response (safe default per ReAct semantics).

#### Scenario: function_call JSON 解析
- **WHEN** input is `{"response": "{\"name\": \"fs/read\", \"arguments\": {\"path\": \"a.txt\"}}"}`
- **THEN** output MUST contain `"ok": true`, `"final": false`, `"action_tool": "fs/read"`, `"action_args": {"path": "a.txt"}`

#### Scenario: XML 标签解析
- **WHEN** input response contains `<tool>fs/read</tool><args>{"path":"a.txt"}</args>`
- **THEN** output MUST contain `"final": false`, `"action_tool": "fs/read"`
- **AND** when `<args>` content is not valid JSON, `action_args` MUST degrade to `{"input": "<raw>"}`

#### Scenario: 自然语言安全默认
- **WHEN** input response is plain natural language (no JSON, no XML tags)
- **THEN** output MUST contain `"ok": true`, `"final": true`, `"action_tool": ""`, `"action_args": null`
- **AND** MUST NOT return `ok: false`

#### Scenario: 缺 response 参数
- **WHEN** input lacks the `response` argument
- **THEN** output MUST contain `"ok": false`, `"error_code": "InvalidParams"`

---

### Requirement: loop/execute_plan 子图执行协议
The `loop/execute_plan` tool MUST accept a `plan` string containing an AgenticDSL markdown fenced block, create a child `DSLEngine` via `from_markdown` with the thread-local parent provider, inject the provider-bridge LLM tool, and execute synchronously (lock-step). Plans without an AgenticDSL block MUST fail honestly with `error_code=InvalidParams` — natural-language plan synthesis is out of scope.

#### Scenario: 合法 AgenticDSL plan 执行
- **WHEN** input `plan` contains a valid ```yaml AgenticDSL fenced block and parent provider is set
- **THEN** the child engine MUST execute synchronously
- **AND** output MUST contain `"ok": true`, `"total_steps" >= 1`, and `"results"` from the final context working layer

#### Scenario: 自然语言 plan 诚实失败
- **WHEN** input `plan` is natural language without an AgenticDSL block
- **THEN** output MUST contain `"ok": false`, `"error_code": "InvalidParams"`
- **AND** MUST NOT attempt LLM-based DSL synthesis

#### Scenario: 未设 parent provider
- **WHEN** `tls_parent_provider` is null
- **THEN** output MUST contain `"ok": false`, `"error_code": "Unknown"`

---

### Requirement: loop/process_task 单分支执行协议
The `loop/process_task` tool MUST execute a single task via one bridged LLM call to the parent provider, on the calling thread (no std::async fan-out — parallel dispatch is the DSL `fork` node / TopoScheduler's responsibility). The `task_id` MUST be passed through as `branch_id` in the output.

#### Scenario: 正常单分支执行
- **WHEN** input is `{"task_id": "a", "input": "summarize X"}` and parent provider is set
- **THEN** output MUST contain `"ok": true`, `"branch_id": "a"`, and non-empty `"result"`

#### Scenario: 未设 parent provider
- **WHEN** `tls_parent_provider` is null
- **THEN** output MUST contain `"ok": false"` and MUST NOT return a mock/degraded response

#### Scenario: fork 并行调用线程安全
- **WHEN** multiple worker threads call `loop/process_task` concurrently via DSL fork branches
- **THEN** each call MUST use only thread-local state (no shared mutable state)
- **AND** TSan MUST report 0 data races

---

### Requirement: loop/set_capture_mode 采集开关协议
The `loop/set_capture_mode` tool MUST switch a thread-local atomic capture mode between `"None"` and `"Training"`, returning `ok=true` on success. Invalid mode values MUST return `error_code=InvalidParams`. Actual Data-RSI capture wiring is out of scope (C2 / ADR-0080).

#### Scenario: 合法 mode 切换
- **WHEN** input is `{"mode": "Training"}` then `{"mode": "None"}`
- **THEN** both calls MUST return `"ok": true`

#### Scenario: 非法 mode
- **WHEN** input is `{"mode": "Invalid"}`
- **THEN** output MUST contain `"ok": false`, `"error_code": "InvalidParams"`

---

### Requirement: 错误契约对齐 C0
All 4 new tools MUST return the C0 contract tri-field (`ok`, `success`, `error_code`) on every return path, with `error_code` values drawn from the 4-value remap (`InvalidParams` / `Cancelled` / `ToolNotRegistered` / `Unknown`) aligned with `ToolResult::ErrorCode` per ADR-0023. Success paths MUST set `"error_code": null`.

#### Scenario: 错误路径三字段一致
- **WHEN** any of the 4 tools fails
- **THEN** output MUST contain `"ok": false`, `"success": false` (same value), a non-empty `"error"` string, and a valid `"error_code"`

#### Scenario: 成功路径 error_code 为 null
- **WHEN** any of the 4 tools succeeds
- **THEN** `"ok"` and `"success"` MUST both be `true` and `"error_code"` MUST be `null`

---

### Requirement: 双循环分工决策文档化
The division of labor between the C++ primitive loops (`include/agenticdsl/pdk/agent_loops/*`) and the DSL orchestration loops (`lib/loop/*.agent.md`) MUST be documented in `pdk/loop_agent/README.md`, including: ChatSession chat-loop owns the user-turn boundary; `loop_type` DSL owns intra-turn reasoning; `loop/run` and the new tools are always lock-step synchronous (fire-and-forget belongs to temporal_agent); the unification-refactor trigger is a 3rd consumer of either loop layer.

#### Scenario: README 双循环架构章节
- **WHEN** `pdk/loop_agent/README.md` is opened
- **THEN** it MUST contain a "双循环架构" section with the decision matrix and the 3rd-consumer trigger condition

---

### Requirement: bus_ptr 边界规则
The `bus_ptr` string-passed raw pointer MUST NOT be expanded beyond its single legacy use point (`chat_session.cpp` → `loop/run` args). The 3 new tools MUST NOT accept `bus_ptr` and MUST NOT emit bus events (event emission stays at the `loop/run` wrapper layer per ADR-0068). The legacy use point MUST carry an audit comment forbidding expansion.

#### Scenario: 新工具零 bus_ptr 引用
- **WHEN** grepping the new tool implementations for `bus_ptr` or `ptr_to_str`
- **THEN** the count MUST be 0

#### Scenario: legacy 使用点审计注释
- **WHEN** inspecting `chat_session.cpp` where `loop_args["bus_ptr"]` is set
- **THEN** an audit comment MUST mark it as the sole legal use point

