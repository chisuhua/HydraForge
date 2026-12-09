# loop-run-contract Specification

## Purpose
TBD - created by archiving change 2026-09-16-fix-loop-run-return-contract. Update Purpose after archive.
## Requirements
### Requirement: loop/run 工具返回 ok 字段
The `loop/run` tool MUST return an `ok` field in its JSON response, semantically aligned with `ToolResult.ok` (per ADR-0023). This field MUST be `true` on successful execution and `false` when any internal failure occurs (invalid loop_type, cancellation, tool not found, DSL parse error, LLM provider exception).

The `success` field MUST also be present for backward compatibility. Both fields MUST have the same value (true/false).

#### Scenario: 成功路径返回 ok=true
- **WHEN** `loop/run` executes successfully (mock fallback or DSL execution)
- **THEN** the response MUST contain `"ok": true`
- **AND** MUST contain `"success": true` (backward compat)
- **AND** MUST contain `"error_code": null` or omit `error_code` field
- **AND** MUST contain `"response"`, `"steps"`, `"tokens_used"`, `"cost_usd"` as before

#### Scenario: 错误路径返回 ok=false
- **WHEN** any internal failure occurs (e.g., `Tool not found: loop/decide_react`, `cancelled`, `Invalid loop_type`)
- **THEN** the response MUST contain `"ok": false`
- **AND** MUST contain `"success": false` (backward compat)
- **AND** MUST contain `"error"` field describing the failure
- **AND** MUST contain `"error_code"` field with one of: `"InvalidParams"`, `"Cancelled"`, `"ToolNotRegistered"`, `"Unknown"` (per `ToolResult::ErrorCode` enum)
- **AND** MUST NOT silently return `ok: true` with empty `response`

#### Scenario: 5 个 return 路径契约一致性
- **WHEN** inspecting all 5 return paths in `pdk_entry.cpp:182-329`
- **THEN** each path MUST return both `ok` and `error_code` fields
- **AND** the value semantics MUST be consistent (no path returns `ok: true` with `success: false` or vice versa)

---

### Requirement: loop/run 错误码对齐 ToolResult::ErrorCode
The `error_code` field in `loop/run` responses MUST use string values that map to `ToolResult::ErrorCode` enum from ADR-0023.

#### Scenario: 错误码映射表
- **WHEN** an error occurs in `loop/run`
- **THEN** the `error_code` MUST be one of:
  - `"InvalidParams"` (per `ErrorCode::InvalidParams` + ADR-0073 D3) — for invalid `loop_type` argument
  - `"Cancelled"` (per `ErrorCode::Cancelled`) — for `cancellation_token.stop_requested() == true`
  - `"ToolNotRegistered"` (per `ErrorCode::ToolNotRegistered`) — for "Tool not found" in DSL execution
  - `"Unknown"` (per `ErrorCode::Unknown`) — for DSL parse error, LLM provider exception, unknown catch-all
  - `"Unknown"` — when `error_code` cannot be determined (should be rare)

#### Scenario: 成功路径 error_code 处理
- **WHEN** `ok: true`
- **THEN** `error_code` MUST be `null` in JSON (not present as string)

---

### Requirement: ChatSession 消费 ok 字段
`ChatSession::chat()` MUST consume the `ok` field from `loop_result` to determine its own `result.success`. The previous unconditional `result.success = true` override MUST be removed.

#### Scenario: ChatSession 错误路径透传
- **WHEN** `loop_result.ok == false` and `loop_result.error == "Tool not found: loop/decide_react"`
- **THEN** `result.success` MUST be `false`
- **AND** `result.error_message` MUST equal `"Tool not found: loop/decide_react"`
- **AND** ChatSession MUST emit `loop.error` event (NOT `loop.done`)
- **AND** ChatSession MUST NOT append empty assistant message to history

#### Scenario: ChatSession 向后兼容 (C3 升级: 三层 fallback)
- **WHEN** `loop_result` lacks `ok` field BUT contains `success` field
- **THEN** `result.success` MUST equal `loop_result["success"]` (legacy fallback)
- **AND** ChatSession MUST emit `loop.done` if `success=true`, `loop.error` if `success=false`

#### Scenario: ChatSession registry 错误信封识别 (C3 新增)
- **WHEN** `loop_result` is `{"error": "Tool not found: loop/run"}` (registry-level error envelope, no `ok`/`success` fields)
- **THEN** `result.success` MUST be `false` (三层 fallback 判定为失败)
- **AND** `result.error_message` MUST be `"Tool not found: loop/run"`
- **AND** ChatSession MUST emit `loop.error` event (NOT `loop.done`)
- **AND** the emitted `loop.error` payload MUST contain `error_code: "ToolNotRegistered"`

#### Scenario: ChatSession 真正全缺字段兼容
- **WHEN** `loop_result` lacks BOTH `ok` AND `success` AND `error` fields (truly empty response, rare)
- **THEN** `result.success` MUST default to `true` (preserve truly-legacy happy path)
- **AND** ChatSession MUST emit `loop.done` event (current behavior)

#### Scenario: ChatResult 字段完整性
- **WHEN** `loop_result.ok == false` and `loop_result.error_code == "ToolNotRegistered"`
- **THEN** `ChatResult.error_message` MUST be populated from `loop_result.error`
- **AND** the emitted `loop.error` event payload MUST contain `error_code: "ToolNotRegistered"`

---

### Requirement: ChatSession 错误事件发射策略
When `loop_result.ok == false`, ChatSession MUST emit `loop.error` event (not `loop.done`). The `loop.error` event payload MUST include `error` and `error_code` fields per ADR-0068.

#### Scenario: 错误事件而非 done 事件
- **WHEN** `loop_result.ok == false`
- **THEN** ChatSession MUST emit `loop.error` event
- **AND** MUST NOT emit `loop.done` event (avoid misleading 0-step completion)
- **AND** the `loop.error` payload MUST use `EventBuilder` per ADR-0068
- **AND** the `loop.error` payload MUST contain `{error, error_code, session_id}`

#### Scenario: catch 异常路径合并
- **WHEN** `call_tool("loop/run", ...)` throws an exception
- **THEN** the existing catch path (line 559-566) MUST emit `loop.error` event
- **AND** the catch path error event MUST be consistent with the new `ok: false` path error event format
- **AND** both paths MUST populate `result.error_message`

---

### Requirement: 锁顺序契约文档化
The lock-order contract in `chat_session.cpp` MUST be documented in the file header to prevent deadlock regressions.

#### Scenario: 锁顺序文件头注释
- **WHEN** the file is opened
- **THEN** the file header MUST contain a "锁顺序契约" section
- **AND** MUST list 5 lock acquisition order: (1) steering_mutex_/follow_up_mutex_, (2) input_cv_mutex_, (3) cancellation_mutex_, (4) SessionManager write_mutex_, (5) SessionManager index_mutex_
- **AND** MUST explicitly forbid reverse acquisition

#### Scenario: SessionManager index_mutex_ 引用
- **WHEN** the lock-order contract is documented
- **THEN** the comment MUST reference the pre-existing `fix-session-manager-lock-order-inversion` known issue
- **AND** MUST clarify that `index → write` reverse path is OUT of this change's scope

---

### Requirement: TSan 验收
The change MUST pass TSan verification with 0 new warnings, ensuring no data race or lock-order inversion introduced by the contract change.

#### Scenario: TSan 跑 test_chat_session
- **WHEN** `cmake --preset tsan -B build-tsan && cmake --build build-tsan --target test_chat_session && cd build-tsan && ctest -R test_chat_session --output-on-failure`
- **THEN** TSan MUST report 0 new warnings
- **AND** the 5 new test cases (R1-R3) MUST pass
- **AND** existing `test_chat_session_*` MUST remain PASS (no regression)

#### Scenario: 已知 pre-existing TSan warnings 不阻塞
- **WHEN** TSan reports warnings from `test_skill_interpreter 7.S29-1` (known flaky) or `test_temporal_agent_signal_callback` (TTY-dependent) or `test_timer_service` (known dtor race)
- **THEN** these warnings MUST be documented in commit message
- **AND** MUST NOT block this change's ship

---

