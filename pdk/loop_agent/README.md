# PDK Loop Agent Plugin (`pdk/loop_agent/`)

> **STATUS**: Active (Sprint 32 ship + 2026-09-16 fix-loop-run-return-contract 升级契约 + C1 loop-agent-tools)

## 概述

`loop_agent` 是 HydraForge DSL 执行引擎的 Loop Agent 插件。它实现了 9 个 loop-specific 工具供 ChatSession 通过 ToolRegistry 调用（含 2026-12-19 ADR-0094 的 `loop/meta_loop`），以及 thread_local provider/capture-mode 基础设施。

关联 ADR:
- ADR-0067 (Layered Plugin Architecture)
- ADR-0023 (ToolResult Standard)
- ADR-0068 (Event Emission Contract)

## 注册工具

### `loop/set_parent_provider`（配置）

设置父引擎 LLM provider 引用（thread_local 存储）。

**输入**:
```json
{ "provider_ptr": "<uintptr_t as string>" }
```

**输出（成功）**:
```json
{ "success": true, "ok": true, "error_code": null }
```

**输出（失败）**:
```json
{ "success": false, "ok": false, "error_code": "InvalidParams", "error": "..." }
```

### `loop/run`（单 turn 执行器）

> **ADR-0090 §七.2 同步（2026-11-30）**：`loop/run` **不是**顶层循环执行器 —— 顶层循环由
> `pdk/chat_session/src/agent_harness.cpp` 的 harness turn 体持有（ADR-0090 §二.4）；
> 本工具只执行**一个 turn**（一次 assistant 响应 + 其派生的工具调用）。

加载 `lib/loop/<loop_type>.agent.md` → 创建 DSLEngine 子实例 → 注入 ProviderLLMTool → 同步执行。

**输入**:
```json
{
  "loop_type": "react | plan_execute | fork",
  "prompt": "用户提示",
  "system_prompt": "系统提示",
  "history": "[JSON history]",
  "tools": "[tool names]",
  "bus_ptr": "<uintptr_t>",
  "session_id": "session id",
  "cancellation_id": "cancellation id (optional)"
}
```

**输出契约**:

| 路径 | 触发条件 | `ok` | `success` | `error_code` | `response` | `steps` |
|------|---------|:---:|:---:|----------|----------|:---:|
| #1 | Invalid loop_type | `false` | `false` | `"InvalidParams"` | — | — |
| #2 | 显式 `mock_fallback=true`（仅 mock/测试装配，**不伪造 usage**：`usage_available=false`） | `true` | `true` | `null` | `"[loop_agent/...]"` | `1` |
| #2' | parent provider 未设且未显式 `mock_fallback=true` | `false` | `false` | `"ProviderNotConfigured"` | `""` | `0` |
| #3 | cancellation_token stop_requested | `false` | `false` | `"Cancelled"` | `""` | `0` |
| #4 | DSL 执行成功（`tokens_used=0`/`cost_usd=0`，`usage_available=false`） | `true` | `true` | `null` | `<LLM 输出>` | `1` |
| #4' | DSL 执行失败 | `false` | `false` | `"Unknown"` | `<fallback>` | `1` |
| #5 | catch 异常 | `false` | `false` | `"Unknown"` | `""` | `0` |

### `loop/decide_react`（ReAct 决策解析器，C1）

三级 fallback 将 LLM 文本解析为 ReAct 决策（action 或 final）。

**输入**:
```json
{ "response": "<LLM 响应文本>" }
```

**输出**:

| 路径 | `final` | `action_tool` | `action_args` | `response` |
|------|:-------:|:-----------:|:------------:|:---------:|
| L1 JSON function_call | `false` | `"fs/read"` | `{"path": "a.txt"}` | 原文 |
| L2 XML `<tool>/<args>` | `false` | `"fs/read"` | `{"path": "a.txt"}` | 原文 |
| L3 Final Answer | `true` | `""` | `null` | Final Answer 后文本 |
| L3 自然语言 fallback | `true` | `""` | `null` | 原文（非错误） |

**错误**: 缺 `response` 参数 → `error_code: "InvalidParams"`

### `loop/execute_plan`（子图执行器，C1）

提取 ```yaml AgenticDSL fenced block → 子 DSLEngine 同步执行。

**输入**:
```json
{
  "plan": "完整 markdown（含 AgenticDSL fenced block）",
  "context": "{可选 JSON, merge_patch RFC 7396}"
}
```

**输出**: `{ok, success, error_code, results(json), total_steps}`

**错误**:
- 非 DSL plan → `InvalidParams`
- 未设 parent provider → `Unknown`
- DSL 解析/执行异常 → `Unknown`

### `loop/meta_loop`（harness → meta-loop 桥接，ADR-0094）

`generate_subgraph` 单一入口：加载 `lib/loop/meta_loop.agent.md` → 子 `DSLEngine`
（`ExecutionFlag::Autonomous`）→ 返回 JSON。harness 经 `ToolRegistry` 调它即进入 meta-loop
（单一工具调用、单 turn 内）。

**输入**（`input_schema`: Prompt 必填；context 为 **JSON 编码字符串**，缺省 `"{}"`）:
```json
{ "prompt": "任务文本（写入子引擎 working[user_input]）",
  "context": "{\"key\":\"value\"}（可选，必须 JSON object）" }
```

**输出**（最小集）: `{ok, success, error_code, error, results, dynamic_paths, terminated_by_budget}`

- 显式通道仅 `user_input`（= `prompt`）与 `context`（JSON object；不隐式继承 harness 会话历史）。
- **错误码**：`InvalidParams`（缺/空 prompt、context 非 JSON/非 object）/ `ProviderNotConfigured`
  （`tls_parent_provider == nullptr`，含并行 worker 线程；**无** mock fallback）/
  `BudgetExhausted`（深度耗尽时 `success=true, terminated_by_budget=true, ok=false`；llm/node
  耗尽 `ok=false`）/ `ToolNotRegistered` / `Unknown`。
- **工具白名单**：子引擎只保留带 `input_schema` 的 `calculate` + `llama-default`；不转发宿主工具。
- **预算**：模板 `/__meta__` 的 `execution_budget` 为 per-invocation 上限；不接 harness credit。
- **已知限制**：取消/超时不打断进行中调用；`max_duration_sec` 仅在 `finalize_execution` / YIELD 检查；
  并行 worker 线程无 TLS provider ⇒ fail-fast `ProviderNotConfigured`；内层无事件。

### `loop/process_task`（单分支执行器，C1）

单线程单次 LLM 调用（经 ProviderLLMTool 桥接 tls_parent_provider）。

**输入**:
```json
{ "task_id": "a", "input": "summarize X", "tools": "(可选)" }
```

**输出**: `{ok, success, error_code, branch_id(=task_id), result}`

**错误**:
- 缺 `task_id` / `input` → `InvalidParams`
- 未设 parent provider → `Unknown`

### `loop/set_capture_mode`（Data-RSI 采集开关，C1）

thread_local atomic 开关（0=None, 1=Training）。真实采集属 C2/ADR-0080。

**输入**:
```json
{ "mode": "None" | "Training" }
```

**输出**: `{ok, success, error_code}`

**错误**: 非法 mode → `InvalidParams`

### `loop/run_plan`（Plan phase helper，ADR-0089 v1.3 D5）

单源调用 `loop_phases::run_plan_phase`（LLM 生成 plan DSL）。DSL 可选调用，不强制改写 `lib/loop/*.agent.md`。

**输入**:
```json
{ "goal": "用户目标" }
```

**输出**: `{ok, success, error_code, plan}`

**错误**:
- 缺 `goal` → `InvalidParams`
- 未设 parent provider → `Unknown`
- LLM 返回空 → `Unknown` ("Plan phase returned empty")

### `loop/run_verify`（Verify phase helper，ADR-0089 v1.3 D5）

单源调用 `loop_phases::run_verify_phase`（LLM 评估 result_data, 含 "yes" → verified=true）。DSL 可选调用。

**输入**:
```json
{ "goal": "用户目标", "result_data": "{}" }
```

**输出**: `{ok, success, error_code, verified}`

**错误**:
- 缺 `goal` → `InvalidParams`
- 未设 parent provider → `Unknown`

## 双循环架构（C1 决策矩阵 + ADR-0089 v1.3 单源化 + v1.4 软停用）

`lib/loop/*.agent.md` DSL 循环与 `include/agenticdsl/pdk/agent_loops/*` C++ 循环**共享 phase helper 单源实现**（ADR-0089 v1.3 amendment, 2026-10-09）：

| 层 | 拥有者 | 节奏 | 同步语义 |
|---|--------|------|---------|
| Chat-loop | ChatSession::chat() | user-turn 边界、队列、取消注册、持久化 | 每 user turn 一次 |
| Agent-loop | `lib/loop/<loop_type>.agent.md` | turn 内 think-act 推理 | lock-step（ChatResult 同 turn 返回） |
| 原语层 | C++ `agent_loops/*` (Sprint 4/20) | 性能敏感、编译期绑定场景 | 由调用方决定 |

**规则**:
- `loop/run` 及全部 6 个 loop 工具（4 个 C1 + `loop/run_plan`/`loop/run_verify`）一律 **lock-step 同步**
- fire-and-forget 长任务不属于 loop 工具语义（走 `pdk/temporal_agent`）

### Phase helper 共享（ADR-0089 v1.3）

`loop_phases.h` 提供 3 个无状态自由函数（`run_plan_phase` / `run_execute_phase` / `run_verify_phase`）作为 **phase 逻辑单一权威**：
- `PlanExecuteLoop` / `ReactLoop` C++ 类内部**薄壳委托** helper，公开 API 零变化（`LoopResult` / `State` / `state()` / `message` 字面量全保留）
- `ForkJoinLoop` 语义不变（DomainWorkerPool 4-worker + InMemoryBus 事件同步，用户决策 D4）
- retry 编排（`while(true)` + `retries_used`）保留在 C++ 类内（DSL DAG 无环物理约束，Oracle C1）

### DSL 可选调用（D5）

`loop/run_plan` + `loop/run_verify` 工具暴露 helper 给 DSL 层（**可选调用**，不强制改写 `lib/loop/*.agent.md`）：
- 输入: `loop/run_plan` 收 `goal`; `loop/run_verify` 收 `goal` + `result_data` (JSON)
- 输出: `{ok, success, error_code, plan | verified}`
- 遵循 D6 bus_ptr 边界规则: 不接收 bus_ptr, 不发射事件

### Soft-deprecate C++ Agent Loop（ADR-0089 v1.4, 2026-10-10）

自 ADR-0089 v1.4 起，C++ 原语层（`ReactLoop` / `PlanExecuteLoop` + `DEFINE_AGENT` 宏）被标记 **`[[deprecated]]`**（软停用），**推荐唯一生产路径 = `lib/loop/*.agent.md` DSL + `loop/run` 工具**：

- **`ReactLoop`** / **`PlanExecuteLoop`** class 声明前加 `[[deprecated("ADR-0089 v1.4: use lib/loop/... DSL path")]]` — 类保留可编译使用（含 must_realllm 测试），但编译器对任何直接使用方发出 warning
- **`DEFINE_AGENT`** 宏生成的 `XXXAgent` class 加 `[[deprecated]]` — 宏签名零变化，warning 产生于宏调用点（属预期）
- **`ForkJoinLoop` 不在 deprecation 范围**（ADR-0089 v1.4 D8）: DomainWorkerPool 4-worker + ADR-0087 benchmark 3.3× speedup 承载对象完整保留
- **观察期**: v1.4 ship 后 ≥ 1-2 月；期满后由用户决策是否启动 `delete-deprecated-cpp-loops` 独立 change（完全删除 C++ 类 + must_realllm 镜像到 DSL）
- **ForkJoin DSL 迁移**: 独立 future change tracker 见 `.rddf/improvements/fork_join_dsl_migration.md`
- 详见 `docs/adr/adr-0089-v1-4-amendment-soft-deprecate-cpp-agent-loops.md`

**统一重构触发条件已满足并完成**: 任一循环实现出现第 3 个消费者（DSL 层消费者 = ChatSession；C++ 层消费者 = tests）→ 2026-10-09 完成 phase helper 单源化重构 → 2026-10-10 叠加软停用层（消除双轨认知负担）。

## bus_ptr 边界规则（D6）

- `bus_ptr` 字符串裸指针透传**仅保留**于 `loop/run`（legacy, C0 ship），`chat_session.cpp:495` 处有审计注释
- C1 新 3 工具（`loop/decide_react` / `loop/execute_plan` / `loop/process_task`）+ ADR-0089 新 2 工具（`loop/run_plan` / `loop/run_verify`）**不接收** bus_ptr，**不发射事件**
- 事件发射由 `loop/run` wrapper 层统一负责（ADR-0068 附录 A 语义单点）

## ErrorCode 值域

| 值 | 映射到枚举 | 触发 |
|----|----------|------|
| `"InvalidParams"` | `ErrorCode::InvalidParams` | Invalid loop_type / 缺参数 / 非 DSL plan / 非法 mode |
| `"Cancelled"` | `ErrorCode::Cancelled` | cancellation_token fires |
| `"ToolNotRegistered"` | `ErrorCode::ToolNotRegistered` | Tool not found in DSL execution |
| `"Unknown"` | `ErrorCode::Unknown` | DSL parse error, LLM provider 异常, catch-all |

## 事件发射 (per ADR-0068 / ADR-0090 §2.6)

**本插件不再发射任何 turn/run 事件**：turn 边界与 run 边界事件由 C++ harness
（`pdk/chat_session/src/agent_harness.cpp`）单点发射 `harness.turn.start` /
`harness.turn.end` / `harness.turn.decision` / `harness.run.done` / `harness.run.error`。
原 `loop.*` 事件族已整族退役（ADR-0090 §2.6），避免同一 session 出现两套 turn 事件源。
`loop/run` 只返回 `{ok, response, steps, tokens_used, cost_usd, error_code, error}` 结果对象。

## 测试

```bash
ctest -R test_loop_agent_plugin --output-on-failure
```

22 个 TEST_CASE（C1 loop-agent-tools 后）:
- `LoopAgent loads and registers tools` (加载验证)
- `loop/set_parent_provider callable` (配置)
- `loop/run fails with ProviderNotConfigured when no provider (L-C2a)` (#2'/#2)
- `loop/run rejects invalid loop_type` (#1)
- `loop/run file-not-found error path` (#5)
- `all loop agent DSL files exist and are loadable`
- `loop/decide_react: OpenAI function_call JSON (L1)` (7 cases)
- `loop/execute_plan: valid AgenticDSL plan` (4 cases)
- `loop/process_task: normal call with MockProvider` (2 cases)
- `loop/set_capture_mode: valid modes` (2 cases)
- `E2E: PluginLoader + MockProvider + loop/run` (自动化)

## 关联文件

- `src/pdk_entry.cpp` - 工具注册 + 6 工具实现 (~580 行)
- `../chat_session/include/agenticdsl/pdk/chat_session.h` - ChatResult / ChatSession
- `../chat_session/src/chat_session.cpp` - 消费方（三层 fallback）
- `lib/loop/*.agent.md` - DSL 模板