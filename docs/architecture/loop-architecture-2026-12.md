# Loop 体系架构梳理：三层循环、启动面与组合矩阵（2026-12）

**生成日期**: 2026-12-21
**最后验证**: 2026-12-21（验证命令见 §九）
**作者**: build agent（general 模式）/ Architecture Working Group
**状态**: 🔍 Proposed（架构证据输入，不含新决策）
**父决策**: [ADR-0090](../adr/adr-0090-turn-loop-ownership-cpp-harness.md)（turn loop 归 harness）、[ADR-0094](../adr/adr-0094-meta-loop-harness-bridge.md)（`loop/meta_loop` 桥接）、[ADR-0089 v1.4](../adr/adr-0089-v1-4-amendment-soft-deprecate-cpp-agent-loops.md)（C++ loop 软停用）、[ADR-0071](../adr/adr-0071-llm-native-agenticdsl-architecture.md)（DSL 节点扩展）
**关联文档**: [meta-loop-architecture-2026-12.md](meta-loop-architecture-2026-12.md)、[turn-loop-example-2026-12.md](turn-loop-example-2026-12.md)、[loop-cleanup-plan-2026-12.md](loop-cleanup-plan-2026-12.md)、[loop-contracts-observability-2026-12.md](loop-contracts-observability-2026-12.md)、[sota-agent-engine-principles-2026-12.md](sota-agent-engine-principles-2026-12.md)

> **本文性质**：**架构事实基线与组合关系梳理**，不是新 ADR。决策本体以 `docs/adr/` 为准；默认行为、契约与权限变更必须按治理流程提升为 ADR / OpenSpec change。文中的 `L-C*` / `L-I*` 缺口编号分别落在清理计划与契约改进文档中。
>
> **状态口径（2026-12-21 签批更新）**：`loop/meta_loop` 桥接**实现已落地**（commit `38d0ae04`，V1–V8 已勾），[ADR-0094](../adr/adr-0094-meta-loop-harness-bridge.md) 已于 2026-12-21 经作者 **as-built 签批（✅ Approved；D4/D6/V7 限制保留，待 ADR-0096 实施同步）**。ADR-0095/0096/0097 与 ADR-0023 v1.1 amendment 同日签批；本文仍为事实基线/证据文档（🔍 Proposed），不替代 ADR。**实现状态未变**：当前默认路径仍是 `enable_turn_loop=false` → legacy `loop/run`（ADR-0095 的默认翻转待阶段 A/B 实施）；`loop/meta_loop` 是推荐组合但不是当前默认路径。Q1/Q5/Q6 仍是开放/待验证项，引用处不作“已取证事实”。
>
> **oracle 复核登记（2026-12-21）**：新增 `L-C9`（`ChatSession::request_stop()` 与 harness `current_token_` 断链，**默认翻转前必须修**）；`L-C3` 还需 ADR-0023 的 lossless wire-code 契约（共享 `ErrorCode` 无 `ProviderNotConfigured` 且未知字符串映射为 `Unknown`）；`L-C4` 需处理 `ITurnProvider` 与 `ILLMProvider` 双接口（`set_llm_provider` 不保留 L1 句柄）；`L-C6` 需把工具面与审批面分开（默认 `isolated`，无 `uncensored` 逃生口）。

---

## 一、结论摘要

0. **术语口径**：下文“默认路径”指 `ChatSession` 当前默认配置（`enable_turn_loop=false` → legacy `loop/run`；ADR-0095 已签批默认 harness 方向，实施前仍以当前代码为准）；“显式可用路径”指开启 `enable_turn_loop=true` 且注入 provider/harness 后走 harness；“推荐组合”指 ADR-0090/0094 指向的 `turn loop → loop/meta_loop`（ADR-0094 已 as-built 签批）。三者不可混称。
1. 当前项目实际形成 **三层循环体系**：
   - **交互执行层**：`ChatSession` + `AgentHarness` 的 **turn loop**，唯一顶层的 turn/run 循环持有者（ADR-0090）；
   - **单 turn 内程序合成/编排层**：**meta-loop**（`generate_subgraph` + 动态图递归）与 **DSL 单趟编排**（`lib/loop/*.agent.md` + `loop/*` 工具）；
   - **离线进化/搜索层**：**GEPALoop** 与 **MCTSWorkflowSearch**（评估/治理驱动的优化闭环）。
2. `lib/loop/*.agent.md`、C++ `ReactLoop` / `PlanExecuteLoop` / `ForkJoinLoop` 等并非都可称为“循环”：多数是**单趟编排**、**阶段薄壳**或**并行原语**；`loop_phases` / `DEFINE_AGENT` 是共享 helper / 分发宏。
3. **已实现且推荐的组合只有一条**：`turn loop → loop/meta_loop → 子 DSLEngine → generate_subgraph 动态图`（ADR-0094 实现已落地并 as-built 签批）。但**当前默认路径**仍是 `ChatSession` 的 `enable_turn_loop=false` → legacy `loop/run`；harness 路径需显式开启（默认翻转见 ADR-0095 阶段 A/B）。其余组合要么只在示例/测试中装配，要么尚未接线。
4. `ChatSession::chat()` 存在 **3a（harness）/ 3b（legacy `loop/run`）双路径**；两者在事件、预算、错误码、mock fallback 与观测面上语义不同，是当前最大的结构性风险（见 [loop-cleanup-plan](loop-cleanup-plan-2026-12.md) `L-C1`/`L-C2`）。
5. 组合层的核心缺口是 **横切关注点未统一**：预算/取消/审批/暴露度/provider/上下文/事件在 harness、子引擎、meta-loop、DSL 工具之间没有统一契约（见 [loop-contracts-observability](loop-contracts-observability-2026-12.md) `L-I*`）；进化/搜索闭环未接入主运行路径（见 [sota-agent-engine-principles](sota-agent-engine-principles-2026-12.md)）。

---

## 二、术语与三层模型

### 2.1 计数口径（ADR-0090 §2.1）

- **step** = 一次工具调用；
- **turn** = 一次 provider 响应及其派生的全部工具调用与结果；
- **run** = 从用户输入到 `agent_settled`（无待办、无需执行的工具、模型不再请求工具）为止的全部 turn；
- **计数口径（唯一定义）**：turn 数 = provider 响应次数；一次响应内的 N 个工具调用仍计 1 turn；
- **meta-loop 的生成/执行轮次不计 turn，也不产生 turn 事件**（ADR-0090 §2.9-1 / M1）。

### 2.2 分层视图

```
┌────────────────────────── 宿主 / 应用层 ──────────────────────────┐
│ examples/turn_loop · examples/pdk_chat_demo · pdk_chat_demo_evolution │
│ 配置：AgentConfig{enable_turn_loop, max_turns, tools, loop_type, ...} │
└───────────────────────────────┬───────────────────────────────────┘
                                │ ChatSession::chat(user_input)
                                ▼
┌─────────────────────── ChatSession / 会话层 ───────────────────────┐
│ messages · SessionManager · compaction · steering/pending 队列 · 预算 │
│ 分流：                                                              │
│  3a: enable_turn_loop && provider && harness ──► AgentHarness       │
│  3b: 否则 ──► ToolRegistry.call_tool("loop/run") ──► 子 DSLEngine  │
└───────────────────────────────┬───────────────────────────────────┘
                                ▼
┌────────────────── AgentHarness（turn loop 唯一持有者）─────────────┐
│ prompt → assemble → provider → tool calls → 执行 → 回填 → 判断继续   │
│ native tool calling / free-text fallback                           │
│ exposure policy / skill scope / approval gate / extension hooks     │
│ streaming / steering / turn-boundary compaction                     │
│ 事件：harness.turn.* / harness.run.* / harness.token.delta          │
└───────────────────────────────┬───────────────────────────────────┘
                                │ ToolRegistry / ToolCallExecutor
            ┌───────────────────┼──────────────────────────────┐
            ▼                   ▼                              ▼
   宿主工具 fs/shell    loop/meta_loop（ADR-0094）    evolution::*（可选）
                          │ 子 DSLEngine                      │
                          ▼                                  ▼
               lib/loop/meta_loop.agent.md      GEPALoop / MCTSWorkflowSearch
                          │ generate_subgraph     （评估 / 治理 / genome）
                          ▼
┌──────────────────── DSLEngine / 调度运行时 ─────────────────────────┐
│ ParsedGraph（DAG、无环、节点单趟）                                  │
│ TopoScheduler::run_main_loop                                        │
│  ├─ 普通节点执行                                                    │
│  ├─ generate_subgraph → /dynamic/** 动态图注册 → 重建 DAG           │
│  ├─ ExecutionSession budget（/__meta__）                            │
│  └─ ExecutionFlag::Autonomous                                      │
└───────────────────────────────┬───────────────────────────────────┘
                                ▼
                    lib/loop/*.agent.md 单趟模板
      react / plan_execute / fork_join / meta_loop + loop/* 子工具

（旁路）C++ 原语：ReactLoop / PlanExecuteLoop / ForkJoinLoop + loop_phases
        —— 库级调用，不经过 ChatSession；React/PlanExecute/DEFINE_AGENT 已软停用。
```

---

## 三、Loop 全量盘点

| 名称 | 主要落点 | 类型 / 是否真循环 | 状态 |
|---|---|---|---|
| **turn loop** | `pdk/chat_session/src/agent_harness.{h,cpp}` + `ChatSession::chat()` | ✅ 顶层多轮执行循环 | **显式开启可用（推荐方向）**：`enable_turn_loop=true`；当前默认 `false`（走 legacy `loop/run`） |
| **meta-loop** | `src/modules/executor/node_executor.cpp`（`generate_subgraph`）+ `src/modules/scheduler/topo_scheduler.cpp`（动态图注册/重建）+ `src/modules/scheduler/execution_session.cpp`（预算/prompt 注入） | ✅ 生成 → 注册 → 执行 → 再生成的递归循环；不计 turn | **实现已落地（commit `38d0ae04`；ADR-0094 已 as-built 签批）**；`loop/meta_loop` 是显式 harness 路径的推荐桥 |
| **legacy `loop/run`** | `pdk/loop_agent/src/pdk_entry.cpp` + `ChatSession::chat()` 3b | ❌ 每次调用一次单趟 DSL 执行 | ✅ 兼容路径（默认 `ChatSession` 路径） |
| **DSL loop 模板** | `lib/loop/{react,plan_execute,fork_join,meta_loop}.agent.md` | ❌ 单趟 DAG；`meta_loop` 模板自身单次 `generate_subgraph`，递归发生在生成图内 | ✅ 单 turn 的 canonical DSL 面 |
| **`ReactLoop`** | `include/agenticdsl/pdk/agent_loops/react_loop.h` | ❌ 单轮薄壳（`total_steps=1`） | `[[deprecated]]`（ADR-0089 v1.4） |
| **`PlanExecuteLoop`** | `include/agenticdsl/pdk/agent_loops/plan_execute_loop.h` | ✅ retry 循环（verify 失败重 Plan，`max_retries` 默认 3） | `[[deprecated]]`（ADR-0089 v1.4） |
| **`ForkJoinLoop`** | `include/agenticdsl/pdk/agent_loops/fork_join_loop.h` | ❌ 并行分支原语（`DomainWorkerPool` 4 worker；默认 handler 只回显参数） | ✅ 保留（v1.4 D8） |
| **`loop_phases`** | `include/agenticdsl/pdk/agent_loops/loop_phases.h` | ❌ 无状态 phase helper（plan/execute/verify 单源） | ✅ 生效（ADR-0089 v1.3） |
| **`DEFINE_AGENT` / `LoopDispatcher`** | `include/agenticdsl/pdk/agent_macros.h` | ❌ 编译期分发宏；生成类取决于所包装 loop | 生成类软停用；`pdk/g1_coding_assistant` 有 React 编译依赖 |
| **`GEPALoop`** | `include/agenticdsl/cognitive/gepa_loop.h`、`src/modules/cognitive/gepa_loop.cpp` | ✅ 同步反思/提交循环（默认最多 3 次迭代） | ✅ T19 shipped（V1；V2 deferred） |
| **`MCTSWorkflowSearch`** | `include/agenticdsl/cognitive/mcts_workflow_search.h`、`src/modules/cognitive/mcts_workflow_search.cpp` | ✅ MCTS 搜索循环（默认最多 100 次迭代；UCB1） | ✅ T20 shipped（V1） |
| **IPER loop** | `docs/archive/adr/adr-0015-iper-loop.md` | 规划中的 Intent→Plan→Execute→Reflect | ❌ 未实施，已归档 |
| **examples/agent_loop** | `examples/agent_loop/agent_loop.cpp` | 宿主 C++ `for` 循环驱动多次 `DSLEngine::run()` | ✅ 示例（`EXTERNAL_DRIVEN_LOOP`） |
| **examples/meta_loop** | `examples/meta_loop/meta_loop.cpp` | `DSLEngine` 直连 `generate_subgraph` 示例 | ✅（mock + `--real-llm`） |
| **examples/turn_loop** | `examples/turn_loop/turn_loop.cpp` | harness turn loop + `loop/meta_loop` 组合示例 | ✅（mock S1–S10；`--real-llm` 子集） |
| **examples/pdk_chat_demo** | `examples/pdk_chat_demo/` | `ChatSession` 应用（`enable_turn_loop` 默认 `false`） | ✅ |
| **examples/pdk_chat_demo_evolution** | `examples/pdk_chat_demo_evolution/` | L2 评估/轨迹示例；按 context 驱动 `ChatSession::chat()` | ✅（非 loop 原语） |
| **基础设施循环** | `TopoScheduler::run_main_loop`、`CognitiveWorker::worker_loop`、`DomainWorkerPool::worker_loop`、`InMemoryBus::dispatch_loop`、`EventLogWriter::flush_loop`、`SessionWriter::flush_loop`、`TimerService::worker_loop`、`pdk_chat_demo/rpc_handler.cpp::worker_loop` | 线程/事件循环，不是 agent 推理循环 | ✅ |

### 3.1 `pdk/loop_agent` 工具面（配合上述 loop 使用）

`pdk/loop_agent` 注册 9 个 loop 专用工具：
`loop/set_parent_provider`、`loop/run`、`loop/decide_react`、`loop/execute_plan`、`loop/meta_loop`、`loop/process_task`、`loop/set_capture_mode`、`loop/run_plan`、`loop/run_verify`。

> `pdk_manifest.json` 的 `provided_tools` 只列出 4 项（`loop/run`、`loop/plan_execute`、`loop/fork_join`、`loop/meta_loop`），其中 `loop/plan_execute` / `loop/fork_join` 未在 `pdk_entry.cpp` 注册；`capabilities` / `output_schema` 等字段也可能存在同类漂移 —— 统一登记于 `L-C8`（以 manifest/registry 守卫命令复核为准）。

### 3.2 典型容易混淆点

- **React**：`ReactLoop` 是单轮 LLM 生成薄壳；`react.agent.md` 是单趟 `think→decide→act→observe` 工具编排；两者都不是多轮 ReAct。多轮由 harness 或宿主提供。
- **PlanExecute**：C++ `PlanExecuteLoop` 内含 retry；DSL `plan_execute.agent.md` 无 retry。
- **ForkJoin**：C++ `ForkJoinLoop` 是 4 worker 并行且默认 handler 仅回显参数；DSL `fork_join.agent.md` 调 `loop/process_task` 逐分支 LLM 调用，当前调度器 fork 分支按串行执行（见架构文档 `meta-loop-architecture-2026-12.md` §八/D3 S4）。
- **`loop/run`**：ADR-0090 之后定位为单 turn 执行器，不是顶层循环；缺 parent provider 且未显式 `mock_fallback=true` 时 fail-fast `ProviderNotConfigured`（L-C2a，2026-12-21）；真实路径/取消/显式 mock 路径均 `usage_available=false`（不伪造 usage，真实账本待 E2，见 `L-C2`）。

---

## 四、启动面矩阵（如何被启动）

| Loop | 启动入口 / API | 前置条件 | 运行归属 / 生命周期 | 输出 / 观测 |
|---|---|---|---|---|
| **turn loop** | 构造 `ChatSession`，`AgentConfig.enable_turn_loop=true`；`set_llm_provider()`；`set_model_capabilities()`；调用 `chat()` | 有 `IToolRegistry`（构造 harness）；有 `ITurnProvider`；`supports_native_tool_calls` 已设置（否则 `run()` fail-fast）；`enable_turn_loop=true` | `AgentHarness` 与 ChatSession 同生命周期；每次 `chat()` 调一次 `run()`，内部多 turn；`max_turns` 默认 50 | `HarnessRunResult`（turns/tool_calls/stop_reason/tokens/cost）；`harness.*` 事件；`ChatResult` |
| **meta-loop（直连）** | DSL 中写 `type: generate_subgraph` 节点，`DSLEngine::run()` 触发 | provider 可用；模板含 `/__meta__` `execution_budget`；动态图路径唯一 | 节点触发；动态图注册进当前 run；每 turn 复位（见 Q1 待验证面） | `ExecutionResult`（`terminated_by_budget` 等）；trace；无 `dsl.*` 事件 |
| **meta-loop（桥接）** | harness turn 调工具 `loop/meta_loop`（`prompt` + 可选 `context` JSON 字符串） | `pdk/loop_agent` 已加载；`loop/set_parent_provider` 已设；工具在 harness 暴露集内；无 mock fallback | 每次调用新建子 `DSLEngine`，`lib/loop/meta_loop.agent.md` + `Autonomous`；per-invocation 预算重置 | 返回 `{ok, results, dynamic_paths, terminated_by_budget}`；子引擎内层无事件 |
| **legacy `loop/run`** | `ChatSession::chat()` 3b（默认）或显式 `call_tool("loop/run", {loop_type,...})` | `loop_agent` 插件已加载；`loop_type ∈ {react, plan_execute, fork_join}`；provider 未设或 `mock_fallback=true` 会走 mock | 每次调用一个子 `DSLEngine` + 一次 `Autonomous` DSL run；不是跨 turn 循环 | `{ok, success, error_code, response, steps, tokens_used, cost_usd}`；不发 `harness.*` 事件 |
| **DSL loop 模板** | `loop/run` 的 `loop_type` 选择 `lib/loop/<type>.agent.md`；或 DSL 内直接调用 `loop/*` 子工具 | 模板文件可达（`HYDRAFORGE_LOOP_DIR` 或 cwd 上溯 `lib/loop`）；子引擎注册依赖工具 | 单趟 DAG；`react`: think→decide→act→observe→end；`plan_execute`: plan→execute→verify→end；`fork_join`: fork→join→synthesize→end | context keys；无自身循环状态 |
| **C++ 原语** | 宿主直接构造 `ReactLoop` / `PlanExecuteLoop` / `ForkJoinLoop`，调用 `.run(...)` | `DSLEngine`；ForkJoin 需非空 `IInteractionBus`；PlanExecute retry 默认 3 | 宿主调用栈直接驱动；不经过 ChatSession / ToolRegistry | `LoopResult{success, message, final_context, retries_used, total_steps, failed_phase}` |
| **GEPALoop** | 构造 `GEPALoop(evaluator, governor, llm[, budget], config, bus)`；直调 `reflect_and_commit(trace)`；或 `register_cognitive_tools` → 工具 `evolution::reflect` | 非空 evaluator/governor/llm；`max_iterations>0`；持久化需 `genome_registry` + `genome_name` | 同步 for 循环，默认最多 3 次；每次迭代含治理、编译、回归、评估、提交 | `ReflectionResult`；`gepa.reflection.*` / `gepa.commit.*` 事件 |
| **MCTSWorkflowSearch** | 构造 `MCTSWorkflowSearch(evaluator, governor, regression_gate[, config, bus, budget])`；调用 `search(TaskSpec)`；或注册为 `evolution::search` | 非空 evaluator/governor；`max_iterations>0`（默认 100） | 同步搜索循环：Selection/Expansion/Simulation/Backpropagation | `SearchResult`（best_workflow/best_reward/iterations_used）；`mcts.search.*` 事件 |
| **examples/agent_loop** | 直接运行示例二进制 | `AGENTICDSL_BUILD_EXAMPLES=ON` | 宿主 `for` 循环驱动多次 `DSLEngine::run()` | `EXTERNAL_DRIVEN_LOOP` 标记 |
| **examples/meta_loop** | 默认 mock / `--real-llm` | 构建 examples；provider/模板可用 | `DSLEngine` 直连 `generate_subgraph` | 两 hop 递归 + 预算优雅收尾演示 |
| **examples/turn_loop** | 默认 mock S1–S10 / `--real-llm` | 构建 examples；加载 `libLoopAgent.so`；`loop/set_parent_provider`；显式工具白名单 | `ChatSession` turn loop + `loop/meta_loop` 组合 | 场景断言与汇总行 |

### 4.1 turn loop 的配置要点

- `ChatSession` 构造时，`registry` 非空即创建 `AgentHarness`，并用 `AgentConfig` 衍生 `HarnessConfig`：
  - `max_turns`、`fold_turns`、`tools`、`model`、`thinking_level`
  - `exposure_policy`、`skill_scope_resolver`
  - `turn_boundary_hook`（每轮 provider 调用前可 `maybe_compact("turn_boundary")`）
  - `steering_source` / `pending_snapshot`
  - `llm_call_consumer`（接 `DSLEngine::get_budget_controller().try_consume_llm_call()`）
- 3a 分支条件：`enable_turn_loop && turn_provider_ && harness_`。ADR-0095 阶段 A（2026-12-21）已实施：显式 `enable_turn_loop=true` 但缺 provider/harness 时 fail-fast（`success=false` + `harness.run.error` 事件），**不再静默回落 legacy**；默认值翻转（阶段 B）按 ADR 时间窗未实施。
- 必须 `set_model_capabilities(native_tool_capability(provider.available_models()))`；未设置会在 `run()` 启动 fail-fast（`CapabilityUnknown`）。
- ✅ **取消链接（`L-C9`，2026-12-21 已修）**：`current_token_` 链接到 `CancellationRegistry` 的 `stop_source`，外部 `chat(token)` 经 `stop_callback` 桥接到同一 source；`request_stop()` 与外部 token 均可停止 harness（回归见 `test_agent_harness`）。
- ⚠️ **provider 双接口**：harness 持有 `ITurnProvider`；meta-loop 子引擎需要 `ILLMProvider`。`set_llm_provider()` 会把 L1 适配为 L3 但不保留可供子引擎解析的 L1 句柄 ⇒ `L-C4`/`L-I1` 需在 ADR-0096 决定 provider resolver/bundle，而非简单往 `ToolCallContext` 塞裸指针。
- `fold_turns=true`（默认）：一次 chat 内多 turn 折叠为一条 assistant 消息；`fold_turns=false` 保留逐 turn assistant/tool 消息。
- `finish_reason=length`：`ChatSession` 侧最多做一次 `maybe_compact("overflow")` + 重跑 `harness_->run()`；`stop_reason` 可为 `length`。

### 4.2 meta-loop 的两种启动面

1. **直连 DSLEngine**
   `DSLEngine::run(ctx)` → `NodeExecutor::execute_generate_subgraph` → LLM 生成 AgenticDSL markdown → `TopoScheduler::append_dynamic_graphs` → 重建 DAG → 执行动态节点；生成图可再含 `generate_subgraph` 递归，深度受 `max_subgraph_depth` 限制。
2. **harness 桥（ADR-0094；实现已落地并 as-built 签批）**
   harness 把 `loop/meta_loop` 当普通工具调用；桥接新建子 `DSLEngine` 加载 `lib/loop/meta_loop.agent.md`，应用白名单（`calculate` + `llama-default`）、显式通道（`prompt` / `context`）与 `/__meta__` 预算：
   `max_nodes: 40`、`max_llm_calls: 6`、`max_subgraph_depth: 3`、`max_duration_sec: 120`。
   - `max_subgraph_depth` 耗尽：优雅收尾（`terminated_by_budget=true`、`ok=false`、`error_code=BudgetExhausted`）；
   - `max_llm_calls` / `max_nodes` 耗尽：硬失败；
   - 无 provider：`ProviderNotConfigured`（不 mock fallback）；
   - `tls_parent_provider` 是 thread_local ⇒ 并行 worker 线程上不可用。

### 4.3 legacy `loop/run` 的路径

- `ChatSession::chat()` 3b 构造 `loop_args`（`loop_type`、`prompt`、`system_prompt`、`history`、`tools`、`bus_ptr`、`session_id`、`cancellation_id`、`mock_fallback`）并调用 `registry->call_tool("loop/run", ...)`。
- `loop_agent` 加载 `lib/loop/<loop_type>.agent.md` 到子 `DSLEngine`，注册 `ProviderLLMTool` 与辅助工具（`loop/decide_react`、`finish`、`loop/process_task`、`loop/execute_plan`），跑 `ExecutionFlag::Autonomous`。
- 当前实现不再发 `loop.*` 事件（该事件族已退役）；`bus_ptr` 仅作为历史参数保留。
- 缺 parent provider 且未显式 `mock_fallback=true` 时 `loop/run` 返回 `ProviderNotConfigured`（L-C2a，2026-12-21），不再假成功；显式 mock 路径与真实路径均标 `usage_available=false`（不伪造 usage）；死参数清理/真实账本/观测见 `L-C2` 余项。

### 4.4 C++ 原语 / 自进化组件

- **C++ 原语**：直接构造与调用（库级 API），不走 ChatSession/ToolRegistry。
  - `ReactLoop`：4 状态机但单轮（`total_steps=1`）；委托 `loop_phases::run_plan_phase`。
  - `PlanExecuteLoop`：`while(true)` 的 Plan→Execute→Verify；`max_retries` 默认 3（含首次共 4 次尝试）；execute 仅 `continue_with_generated_dsl`（parse+append），不 `run()`。
  - `ForkJoinLoop`：`DomainWorkerPool` 4 worker 并发；事件同步；任一分支失败 fail-fast；默认 branch handler 仅返回 `{branch_id, data: arguments}`。
- **GEPALoop**：默认 3 次迭代，每次含 evolution 预算闸、governor propose、LLM 反思、SkillCompiler、行为回归、evaluator 比较、可选 genome fork + governor commit；返回首个成功迭代。
- **MCTSWorkflowSearch**：默认最多 100 次迭代；UCB1 + 5 轴模板扩展 + evaluator simulation + 反向传播；产出 `WorkflowGraph`。
- `register_cognitive_tools`（注册 `evolution::reflect/search/compile`）与 `workflow_materializer` 当前只在测试中出现，主路径尚未装配（见 `L-I8` / SOTA 文档）。

---

## 五、组合矩阵与联合使用

### 5.1 组合矩阵（支持 / 禁止 / 待接通）

| 组合方向 | 状态 | 说明 |
|---|---|---|
| 宿主 → turn loop | ✅ 显式启用可用（推荐方向） | `ChatSession::chat()` + `enable_turn_loop=true`；当前默认 `false`（legacy `loop/run`）；每次 chat 可是多 turn |
| turn → meta-loop | ✅ 实现已落地/推荐桥（ADR-0094 as-built 签批） | `loop/meta_loop` + 子 `DSLEngine` + 白名单 + 显式通道（ADR-0094） |
| turn → DSL `loop/run` | ⚠️ 技术上可达，非推荐 | 需显式暴露 `loop/run`；属 legacy 单趟路径 |
| turn → GEPA/MCTS 工具 | ⚠️ 需宿主装配 | `register_cognitive_tools`；当前主路径未自动接线 |
| meta → turn | ❌ 禁止 | ADR-0090 §2.9-3 |
| meta → 宿主工具 | ❌ 当前不支持 | ADR-0094 D5 白名单；宿主工具未转发 |
| meta → 嵌套 `generate_subgraph` | ✅（预算/深度内） | 递归分解；动态路径必须唯一 |
| meta → fork 分支内 `generate_subgraph` | ❌ 解析层确定性拒绝（L-C7，2026-12-21） | `markdown_parser.cpp::validate_no_generate_subgraph_in_fork` 抛 `InvalidParams` 并定位 fork/branch/node；调度器入口取证：串行 `execute()` 会重建节点执行期间 append 的动态图，`execute_parallel()` 无重建（`test_execute_parallel`）；未来支持重建另立设计 |
| DSL `plan_execute` → `loop/execute_plan` 子引擎 | ✅ | `context` 可显式 `merge_patch`；上下文/预算隔离 |
| DSL `fork_join` → `loop/process_task` | ✅ | 每分支一次 LLM 调用；当前调度器 fork 分支串行 |
| C++ `ForkJoinLoop` → `DomainWorkerPool` | ✅ | 4 worker 真并发；默认 handler 仅回显参数 |
| 生产 trace → GEPA/MCTS → genome | ⚠️ 部分/离线 | 需宿主装配 evaluator/governor/genome；`workflow_materializer` 无生产调用方 |
| legacy `loop/run` → harness 事件/审批 | ❌ | legacy 不发 `harness.*`；子引擎默认 auto-approve（见 `L-C6`） |

### 5.2 turn → meta 组合序列（推荐组合；ADR-0094 已 as-built 签批，实现已落地）

```
用户输入
  → ChatSession::chat()
    → AgentHarness::run() [turn 1]
      → provider 返回 tool_call: loop/meta_loop {prompt, context}
        → ToolRegistry / ToolCallExecutor
          → run_meta_loop()
            → 新建子 DSLEngine
            → 加载 lib/loop/meta_loop.agent.md
            → generate_subgraph:
                LLM → /dynamic/** 图 → append_dynamic_graphs → 重建 DAG
                → 执行节点（tool_call / llm_call / 嵌套 generate_subgraph）
            → 返回 {ok, results, dynamic_paths, terminated_by_budget}
      → tool 结果回填 conversation
      → 下一 turn：模型继续或最终回答
```

约束：单 turn 内完成；子引擎响应不计 turn/不产生 turn 事件；子引擎只接收 `prompt`（`user_input`）与 `context`；不继承 harness 会话历史；工具白名单仅 `calculate` + `llama-default`。

### 5.3 legacy `loop/run` → DSL 模板组合

```
ChatSession::chat()（未启用 turn loop）
  → call_tool("loop/run", {loop_type: "react"|"plan_execute"|"fork_join"})
    → 子 DSLEngine + lib/loop/<type>.agent.md
      ├─ react:        think(llm_call) → decide(loop/decide_react) → act(tool_call) → observe → end
      ├─ plan_execute: plan(llm_call) → execute(loop/execute_plan → 再建子 DSLEngine 执行生成 DSL) → verify(llm_call) → end
      └─ fork_join:    fork(task_a/b/c 各 loop/process_task) → join → synthesize(llm_call) → end
```

- `loop/execute_plan` 是 DSL 内部再嵌套子引擎；父子上下文/预算隔离（`context` 需显式传入）。
- `loop/process_task` 每次单 LLM 调用；fork 分支当前串行。
- 多轮由宿主多次 `chat()` 形成（外部循环）。

### 5.4 meta-loop 内部组合

- 生成图可含：`tool_call`（白名单内）、`llm_call`（`llama-default`）、`dsl_call`、`fork/join`、再次 `generate_subgraph`（多 hop）。
- 不可：开启新 turn（meta ⇸ turn）、自动转发宿主工具（`fs/*`/`shell/*`）、fork 分支内再生成（解析层拒绝，L-C7）。
- 一次响应可给多张图；多跳需使用唯一 `/dynamic/<id>` 路径，重复路径注册阶段拒绝。
- prompt 注入：`available_tools`（含 `input_schema`）、`remaining_budget`、`last_generated`。
- 观测：返回 JSON summary + trace；子引擎内层暂无 `dsl.*` 事件（Q5）。

### 5.5 自进化 / 评估组合（当前偏向离线/示例）

```
执行/生产 trace
  ├─ GEPALoop.reflect_and_commit(failed_trace)
  │    governor.propose → LLM 反思 → SkillCompiler → behavioral regression
  │    → IEvaluator 比较 → [IGenomeRegistry::fork persist] → governor.commit
  └─ MCTSWorkflowSearch.search(TaskSpec)
       UCB1 → best WorkflowGraph
       → (设计路径：workflow_materializer → DSL → DSLEngine；当前无生产调用方)

examples/pdk_chat_demo_evolution:
  baseline ChatSession::chat()
    → trace / evaluator / apply_harness_mutation
    → rerun ChatSession::chat() → compare / reverse indicator
```

- 主 harness 当前不自动触发 evolution；`evolution::*` 工具需宿主构造 specialist 并注册（当前主路径无装配调用）。
- 运行时不应未受治理地自我修改：变异需经 `IMutationGovernor`、行为回归、`IGenomeRegistry` 持久化与版本切换。

---

## 六、约束与不变量（摘要）

1. **ADR-0090**：turn/run 循环由 C++ harness 持有；DSL 是单 turn 编排器；共存期最多一个循环持有者；YIELD / `resume_yield` 不作 turn 边界。
2. **DSL DAG 无环、节点单趟**：`TopoScheduler` 的 `executed_` 拦截重复入队；回边/自环不可执行（ADR-0090 §1.2 有实测记录）。循环不能表达为 DSL 回边。
3. **meta-loop 不变量（M1–M8）**：迭代不计 turn（M1）；预算分层且三态（M2）；仅注册 `/dynamic/**` 命名空间隔离（M3）；终止可判（M4）；失败可恢复（M5）；可观测缺口（M6）；组合单向（M7）；注入口唯一（M8，fork 分支内生成在解析层拒绝；`execute_parallel` 无重建）。
4. **ADR-0089 v1.4**：`ReactLoop` / `PlanExecuteLoop` / `DEFINE_AGENT` 软停用；`ForkJoinLoop` 不弃用；ADR-0090 将 canonical surface 表述修订为「DSL 单 turn + harness turn loop 并列」，must_realllm 镜像目标改为 harness 路径。
5. **ADR-0094 桥接边界**：单一入口 `loop/meta_loop`；不修改 harness 循环或 `loop/run` 的 `loop_type` 枚举；子引擎无 mock fallback；显式上下文通道；per-invocation 预算；无宿主工具转发；取消/超时不打断进行中调用；内层无事件。

---

## 七、结构性缺口索引（跨文档路由）

> 这些是分析/建议编号，不是 ADR 决策。每条正文见对应文档；涉及默认行为/契约/权限的在对应文档中已标注路由。
> ⚠️ 开放/待验证口径：`meta-loop-architecture-2026-12.md` 的 Q1（跨 turn 残留）、Q5（`dsl.*` 事件面）、Q6（跨层预算）仍是**待验证/开放**项，本表把它们作为缺口引用，不当作已取证结论；实施前需先按对应 ADR/OpenSpec 取证或裁决。

| 编号 | 缺口摘要 | 详述文档 |
|---|---|---|
| `L-C1` | `ChatSession` 双路径（harness vs legacy `loop/run`），默认 `enable_turn_loop=false` | [loop-cleanup-plan](loop-cleanup-plan-2026-12.md) |
| `L-C2` | legacy `loop/run` 缺 provider 假成功/假 usage 已修（L-C2a，2026-12-21）；真实账本接通、死参数清理与观测仍待办 | [loop-cleanup-plan](loop-cleanup-plan-2026-12.md) |
| `L-C3` | 工具执行回路/Coordinator 信封吞结构化 `error_code`（`meta.error_code` 变 `Unknown`，`data.error_code` 仍在）；共享 `ErrorCode` 无 `ProviderNotConfigured`，需 ADR-0023 amendment 的 lossless wire code | [loop-cleanup-plan](loop-cleanup-plan-2026-12.md) |
| `L-C4` | `tls_parent_provider` thread_local 在并行 worker 失效；`ITurnProvider`/`ILLMProvider` 双接口缺口 | [loop-cleanup-plan](loop-cleanup-plan-2026-12.md) |
| `L-C5` | 预算/取消不贯通（harness ↔ ExecutionSession、meta per-invocation、无 stop_token 穿透；用量单账本多投影未统一） | [loop-cleanup-plan](loop-cleanup-plan-2026-12.md) |
| `L-C6` | 审批/暴露度/策略不穿透子引擎（生成图/子引擎默认 auto-approve、无审计；工具面与审批面需分开） | [loop-cleanup-plan](loop-cleanup-plan-2026-12.md) |
| `L-C7` | fork 分支内动态重建不支持（M8，行为依赖路径/后续拓扑）；DSL fork 串行语义未取证/未锁定 | [loop-cleanup-plan](loop-cleanup-plan-2026-12.md) |
| `L-C8` | deprecated C++ loop 清理未决；`loop_agent` manifest 与注册工具/字段漂移（P1 清理债） | [loop-cleanup-plan](loop-cleanup-plan-2026-12.md) |
| `L-C9` | `ChatSession::request_stop()` 停止 registry source，但 harness 用未链接的 `current_token_` → 取消断链（默认翻转前必须修） | [loop-cleanup-plan](loop-cleanup-plan-2026-12.md) |
| `L-I1` | 统一 `ExecutionContext`（budget/cancel/policy/provider/context） | [loop-contracts-observability](loop-contracts-observability-2026-12.md) |
| `L-I2` | 统一事件/Trace/Replay 与 token-cost 账本（含 `dsl.*` / 子引擎事件） | [loop-contracts-observability](loop-contracts-observability-2026-12.md) |
| `L-I3` | 子引擎契约：策略继承/审批/审计/显式例外声明 | [loop-contracts-observability](loop-contracts-observability-2026-12.md) |
| `L-I4` | meta-loop 程序合成硬化：校验、repair retry、可观测、受控宿主工具转发 | [loop-contracts-observability](loop-contracts-observability-2026-12.md) |
| `L-I5` | 结构化并发与 fork/join 语义 | [loop-contracts-observability](loop-contracts-observability-2026-12.md) |
| `L-I6` | 工具结果信封/错误分类规范化与 registry/manifest 一致性 | [loop-contracts-observability](loop-contracts-observability-2026-12.md) |
| `L-I7` | 上下文工程/记忆投影（显式通道、compaction、artifact） | [loop-contracts-observability](loop-contracts-observability-2026-12.md) |
| `L-I8` | 进化/评估集成契约（eval hooks、trace 导出、`evolution::*` 工具治理） | [loop-contracts-observability](loop-contracts-observability-2026-12.md) |
| `L-S*` | SOTA Agent 引擎原则、目标参考架构、分阶段路线 | [sota-agent-engine-principles](sota-agent-engine-principles-2026-12.md) |

---

## 八、选型速查

| 需求 | 选择 |
|---|---|
| 交互式多轮、工具协议、审批、跨 turn 会话 | **turn loop**（`ChatSession` + `enable_turn_loop=true`） |
| 单 turn 内复杂任务分解、递归分解、并行计划、模型自写控制流 | **meta-loop**（经 `loop/meta_loop`） |
| 控制流固定、无需模型写图 | 单趟 DSL（`lib/loop/*.agent.md` / 直接 `DSLEngine`）或显式 `loop/run` |
| 真正的并行 fan-out / 基础并行原语 | **ForkJoinLoop** / `DomainWorkerPool`（注意默认 handler 仅回显，需自接逻辑） |
| 失败轨迹反思、prompt/技能变异提交 | **GEPALoop**（自进化轨道，需治理装配） |
| 工作流结构搜索 | **MCTSWorkflowSearch**（搜索轨道） |
| 历史 C++ `ReactLoop` / `PlanExecuteLoop` / `DEFINE_AGENT` | 避免使用（已软停用；迁移到 DSL 单 turn 或 harness） |

---

## 九、验证命令（可复现）

```bash
# 文档头四字段 / 索引
head -12 docs/architecture/loop-architecture-2026-12.md
grep -n "loop-architecture-2026-12" docs/architecture/README.md

# turn loop 启动开关与 3a/3b 分流
grep -n "enable_turn_loop\|use_harness" pdk/chat_session/src/chat_session.cpp include/agenticdsl/pdk/chat_session.h

# harness 循环 / 事件 / stop_reason
grep -n "while (true)\|harness.turn.start\|harness.run.done\|max_turns" pdk/chat_session/src/agent_harness.cpp

# meta-loop 节点与动态图重建
grep -n "execute_generate_subgraph" src/modules/executor/node_executor.cpp
grep -n "append_dynamic_graphs\|rebuild_dynamic_graph" src/modules/scheduler/topo_scheduler.cpp

# harness -> meta 桥与白名单
grep -n "loop/meta_loop\|run_meta_loop\|apply_meta_loop_tool_whitelist" pdk/loop_agent/src/pdk_entry.cpp

# DSL 模板（单趟拓扑）
ls lib/loop/
grep -n "type: fork\|type: join\|type: generate_subgraph\|type: end" lib/loop/*.agent.md

# C++ 原语 / deprecation / phase helper
grep -n "deprecated\|enum class State\|run_plan_phase" include/agenticdsl/pdk/agent_loops/*.h
grep -n "domain_handler\|\"branch\"" include/agenticdsl/pdk/agent_loops/fork_join_loop.h

# 自进化组件
grep -n "class GEPALoop\|reflect_and_commit" include/agenticdsl/cognitive/gepa_loop.h src/modules/cognitive/gepa_loop.cpp
grep -n "class MCTSWorkflowSearch\|SearchResult search" include/agenticdsl/cognitive/mcts_workflow_search.h

# loop 工具注册（9 个）与 manifest 漂移
grep -n '"loop/[a-z_]*"' pdk/loop_agent/src/pdk_entry.cpp | sort -u
python3 -c "import json;print(json.load(open('pdk/loop_agent/pdk_manifest.json'))['provided_tools'])"

# 取消断链 / provider 双接口 / 错误码
grep -n "request_stop\|current_token_\|get_token" pdk/chat_session/src/chat_session.cpp
grep -n "set_provider\|set_llm_provider\|ITurnProvider\|ILLMProvider" include/agenticdsl/pdk/chat_session.h pdk/chat_session/src/chat_session.cpp | head -40
grep -n "ProviderNotConfigured\|Unknown" src/core/types/tool_result.h | head -20

# evolution 工具生产接线情况
grep -rn "register_cognitive_tools" src/ include/ pdk/ examples/ tests/ --include=*.cpp --include=*.h
```

> 状态/计数以命令输出为准；本目录文档定位为 ADR 的证据输入（见 `docs/architecture/README.md` §一、`docs/GOVERNANCE.md` §一.5）。

---

## 十、后续文档与处理顺序

1. [loop-cleanup-plan-2026-12.md](loop-cleanup-plan-2026-12.md) — **P0**：默认路径、legacy 语义陷阱、错误码、provider/budget/cancel、策略穿透、fork 语义、deprecated 清理与清单漂移。
2. [loop-contracts-observability-2026-12.md](loop-contracts-observability-2026-12.md) — **P1**：统一 ExecutionContext、事件/Trace/Replay、子引擎契约、meta 硬化、结构化并发、上下文/记忆、evolution 集成契约。
3. [sota-agent-engine-principles-2026-12.md](sota-agent-engine-principles-2026-12.md) — **原则/路线**：SOTA agent engine 的架构原则、目标参考架构、分阶段建设与验收指标。

> 处理建议：先对 `L-C1`–`L-C9` 做路由裁决（直接修复 / OpenSpec change / 需 ADR 修订），并优先完成 oracle 建议的决策包（ADR-0095/0096/0097 + ADR-0023 amendment；ADR-0094 状态处置）；再启动 P1 契约改进；SOTA 文档只作目标画像与路线依据，不直接充当实现任务清单。**默认路径翻转不要求先完成完整 meta provider 传播/分层预算**——仅当 demo/配置默认暴露 `loop/meta_loop` 时它才成为前置；但要先修 `L-C9` 并完成兼容矩阵。
