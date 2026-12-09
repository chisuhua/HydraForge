# dsl-call-autonomous Specification

## Purpose
TBD - created by archiving change 2026-09-17-fix-dsl-call-pause-autonomous-mode. Update Purpose after archive.
## Requirements
### Requirement: ExecutionFlag 枚举与 DSLEngine::run flags overload
The system MUST provide an `ExecutionFlag` enum in `include/agenticdsl/core/types/execution_flag.h` with at least two values:
- `None` (default value = 0): no special execution semantics
- `Autonomous`: child engine runs without pausing at DSL_CALL nodes

The `DSLEngine::run` method MUST support a new overload accepting `ExecutionFlags flags` parameter. The existing `run(ctx)` overload MUST remain for backward compatibility and behave identically to `run(ctx, ExecutionFlag::None)`.

#### Scenario: ExecutionFlag::Autonomous 跳过 DSL_CALL pause
- **WHEN** `DSLEngine::run(ctx, ExecutionFlag::Autonomous)` is called
- **THEN** the engine MUST NOT set `paused_at` after executing DSL_CALL nodes
- **AND** MUST continue executing subsequent nodes in the DAG topology

#### Scenario: ExecutionFlag::None 保留原 DSL_CALL pause 行为
- **WHEN** `DSLEngine::run(ctx)` is called (default flags=None)
- **THEN** the engine MUST set `paused_at` after executing DSL_CALL nodes (existing behavior)
- **AND** MUST preserve backward compatibility for main ChatSession execution

---

### Requirement: ExecutionSession flags 透传与 DSL_CALL 分支
The `ExecutionSession` class MUST accept `ExecutionFlags flags` in its constructor and store it as a member. When executing a DSL_CALL node, the session MUST check the `flags_` member and only set `paused_at` if `Autonomous` flag is NOT present.

#### Scenario: Autonomous 模式下 DSL_CALL 不触发 pause
- **WHEN** `ExecutionSession` is constructed with `ExecutionFlag::Autonomous`
- **AND** a DSL_CALL node is executed
- **THEN** the session MUST NOT set `result.paused_at`
- **AND** the run MUST continue to subsequent nodes

#### Scenario: 非 Autonomous 模式下 DSL_CALL 仍触发 pause
- **WHEN** `ExecutionSession` is constructed with `ExecutionFlag::None` (default)
- **AND** a DSL_CALL node is executed
- **THEN** the session MUST set `result.paused_at = node->path` (existing behavior)

---

### Requirement: TopoScheduler flags 透传
The `TopoScheduler::execute` method MUST support a new overload accepting `ExecutionFlags flags` parameter. The flags MUST be passed to `ExecutionSession` constructor during execution setup.

#### Scenario: flags 沿调用链透传
- **WHEN** `TopoScheduler::execute(..., ExecutionFlag::Autonomous)` is called
- **THEN** the scheduler MUST construct `ExecutionSession(..., Autonomous)`
- **AND** the `run_main_loop` MUST respect the flag for all subsequent node executions

---

### Requirement: loop/run 启用 Autonomous 模式
The `loop/run` tool in `pdk/loop_agent/src/pdk_entry.cpp` MUST call `child->run(ctx, ExecutionFlag::Autonomous)` to ensure child engine runs all DSL_CALL nodes without pausing.

#### Scenario: react.agent.md 跑通完整 5 节点
- **WHEN** `loop/run` is called with `loop_type="react"` and a real LLM provider
- **THEN** the child DSLEngine MUST execute: start → think (LLM) → decide (loop/decide_react) → act (tool call) → observe → end
- **AND** `result.steps >= 5`
- **AND** `result.response` contains the LLM's actual final answer (NOT raw ReAct markup)

#### Scenario: plan_execute.agent.md 跑通完整规划-执行-验证
- **WHEN** `loop/run` is called with `loop_type="plan_execute"`
- **THEN** the child DSLEngine MUST execute the plan → execute → verify cycle without pausing at LLM calls

---

### Requirement: 真实 LLM E2E 测试基线
The project MUST include a test binary `test_loop_agent_autonomous` that verifies react loop runs end-to-end with real DeepSeek LLM provider (gated by `DEEPSEEK_API_KEY` environment variable).

#### Scenario: DEEPSEEK_API_KEY 设置时执行真实 LLM E2E
- **WHEN** `DEEPSEEK_API_KEY` environment variable is set
- **THEN** `test_loop_agent_autonomous` MUST execute react loop against real DeepSeek API
- **AND** verify `result.steps >= 5`
- **AND** verify `result.response` does NOT contain raw markup (`<tool>`, `Thought:`)

#### Scenario: DEEPSEEK_API_KEY 未设置时 skip
- **WHEN** `DEEPSEEK_API_KEY` environment variable is NOT set
- **THEN** `test_loop_agent_autonomous` MUST skip real LLM cases (via `pdk_chat_demo::testing::require_real_llm_env()`)
- **AND** mock-only cases MUST still execute and pass

---

### Requirement: 主 ChatSession 不变（回归保护）
The main `ChatSession::chat()` flow MUST continue using `DSLEngine::run(ctx)` without Autonomous flag. This preserves the existing user-interaction pause semantics for the main chat session.

#### Scenario: ChatSession::chat() 行为不变
- **WHEN** `ChatSession::chat(user_input)` is called
- **THEN** the engine MUST use `flags=None` (default)
- **AND** existing `test_chat_session` + `test_chat_session_events` + `test_e2e_mock` MUST remain PASS (zero regression)

---

### Requirement: DSLEngine API 向后兼容
The new `DSLEngine::run(ctx, flags)` overload MUST be implemented as an additional method, NOT a breaking change to the existing `DSLEngine::run(ctx)` signature.

#### Scenario: 现有调用方无需修改
- **WHEN** a caller invokes `DSLEngine::run(ctx)` (no flags argument)
- **THEN** the compiler MUST select the existing overload (or the new overload with default flags=None)
- **AND** behavior MUST be identical to pre-change behavior

