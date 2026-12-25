# dslengine-default-auto-approve-tighten — 迁移清单（可机判）

- **生成日期**: 2026-12-26
- **依据**: ADR-0098 V5 / D5（四类构造点全覆盖 + 三类分栏 + 处置 + 登记日期 + 运行时证据；行号仅作生成信息）
- **生成器**: 四类构造点扫描脚本（`DSLEngine::from_markdown` / `from_file` / `DSLEngine()` 默认构造 / `DSLEngine(vector<ParsedGraph>)` vector 构造）
- **构造点总数**（`tests/` + `examples/` + `src/` 扫描）: **189**

## 0. 汇总（四类构造点）

| 构造点类别 | 站点数 |
|---|---|
| `A_from_markdown` | 107 |
| `B_from_file` | 7 |
| `C_default_ctor` | 16 |
| `D_vector_ctor` | 59 |

| 分栏 | 文件数 | 判定规则 |
|---|---|---|
| ① 受影响调用点 | 3 | 默认面收紧后行为受影响（D6 断言替换 / ctest 失败后适配） |
| ② 显式注入点（不在影响面） | 23 | 已显式注入审批通道（ToolCoordinator / `make_test_auto_callback` / `set_approval_callback` / `apply_subengine_contract`） |
| ③ 不受影响但须登记 | 49 | 未触发需审批路径；默认收紧后行为不变 |

> ⚠ 本清单**未**枚举 `src/` 生产实现的构造点（`DSLEngine::from_markdown` 等），因为生产侧只有 `DSLEngine` 自身构造点 + 无直接 `DSLEngine` 构造（仓内实测）；`src/core/engine.cpp` 的 2 个默认 callback 调用点已在 change 中置空并进 D6 登记。

## ① 受影响调用点

| # | 文件 | 稳定符号 / 测试名 | 构造点类别 | 处置 | 登记日期 | 运行时证据 |
|---|---|---|---|---|---|---|
| 1 | `examples/pkm_temporal_demo/main.cpp` | FN:main | B | mock 场景需审批（temporal/* 工具）被拒 ⇒ demo mock 模式显式注入 `set_approval_callback(allow)`；4 个 scenario ctest 全 PASS | 2026-12-26 | pkm_temporal_demo_async_poll=PASS pkm_temporal_demo_blocking=PASS pkm_temporal_demo_idempotent=PASS |
| 2 | `tests/test_dangerous_command_guard.cpp` | FN:graph | A | 默认引擎触发需审批工具（Execute）被拒 ⇒ 测试夹具显式注入 `set_approval_callback(allow)`（AC-3 恢复；AC-1/AC-2 危险命令守卫不受影响） | 2026-12-26 | test_dangerous_command_guard=PASS |
| 3 | `tests/test_subengine_security_defaults.cpp` | TEST_CASE:ADR-0097 V4: subengine contract seam disables inherited auto-approve | A | D6 既有断言替换（默认自动批准成功 ⇒ 新安全断言；基线==2 ⇒ 调用点==0） | 2026-12-26 | test_subengine_security_defaults=PASS |

## ② 显式注入点（不在影响面）

| # | 文件 | 稳定符号 / 测试名 | 构造点类别 | 处置 | 登记日期 | 运行时证据 |
|---|---|---|---|---|---|---|
| 1 | `examples/pdk_chat_demo/main.cpp` | FN:tty | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 2 | `examples/pdk_chat_demo/tests/test_agent_harness.cpp` | TEST_CASE:harness folds multi-turn messages when fold_turns is on | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 3 | `examples/pdk_chat_demo/tests/test_budget_alert.cpp` | TEST_CASE:budget alert: bus callback does not touch TUI directly; TEST_CASE:budget alert: exactly at limit does not alert; TEST_CASE:budget alert: exceeded triggers budget.checked event; TEST_CASE:budget alert: payload includes required fields | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 4 | `examples/pdk_chat_demo/tests/test_chat_session_loop_result_ok.cpp` | FN:register_mock_loop_run | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 5 | `examples/pdk_chat_demo/tests/test_e2e_mock.cpp` | TEST_CASE:ChatSession routes through loop/run even when LLM provider is set; TEST_CASE:Mock mode -- end-to-end flow | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 6 | `examples/pdk_chat_demo/tests/test_e2e_real_llm.cpp` | TEST_CASE:Real LLM: ChatSession with deepseek responds to user input | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 7 | `examples/pdk_chat_demo/tests/test_fork_join_loop_integration.cpp` | FN:make_minimal_engine | A | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 8 | `examples/pdk_chat_demo/tests/test_loop_agent_autonomous.cpp` | TEST_CASE:Autonomous mode: DSL_CALL does not pause; TEST_CASE:Autonomous mode: loop/execute_plan with mock provider; TEST_CASE:Autonomous mode: loop/run react loop end-to-end (mock); TEST_CASE:Autonomous mode: plan without llm_call runs to completion; TEST_CASE:Autonomous mode: plan_execute loop wrapper (mock); TEST_CASE:Autonomous mode: real DeepSeek react loop; TEST_CASE:Autonomous mode: real DeepSeek with finish tool call | A/D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 9 | `examples/pdk_chat_demo/tests/test_loop_agent_fork_join.cpp` | FN:f; TEST_CASE:loop/run fork_join: fails when no parent provider; TEST_CASE:loop/run fork_join: loop/process_task registered in child engine | A/D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 10 | `examples/pdk_chat_demo/tests/test_loop_agent_plan_execute_realllm.cpp` | TEST_CASE:loop/run plan_execute: real DeepSeek end-to-end; TEST_CASE:loop/run plan_execute: real DeepSeek plan phase reachable; TEST_CASE:loop/run plan_execute: real DeepSeek verify phase reachable | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 11 | `examples/pdk_chat_demo/tests/test_loop_agent_plugin.cpp` | TEST_CASE:E2E: PluginLoader + MockProvider + loop/run with valid decide_react response; TEST_CASE:E2E: react loop L3 final answer completes without template render error; TEST_CASE:LoopAgent loads and registers tools; TEST_CASE:loop/decide_react: Final Answer keyword (L3 final); TEST_CASE:loop/decide_react: OpenAI function_call JSON (L1); TEST_CASE:loop/decide_react: XML tags (L2); TEST_CASE:loop/decide_react: XML tags with non-JSON args (L2 degrade); TEST_CASE:loop/decide_react: missing response param; TEST_CASE:loop/decide_react: natural language noise (L3 safe default); TEST_CASE:loop/decide_react: tool+args style JSON (L1 variant); TEST_CASE:loop/execute_plan: natural language plan -> InvalidParams; TEST_CASE:loop/execute_plan: no parent provider -> Unknown; TEST_CASE:loop/execute_plan: valid AgenticDSL plan (no LLM); TEST_CASE:loop/execute_plan: with context merge_patch; TEST_CASE:loop/process_task: no parent provider -> ok=false; TEST_CASE:loop/process_task: normal call with MockProvider; TEST_CASE:loop/run fails with ProviderNotConfigured when no provider (L-C2a); TEST_CASE:loop/run file-not-found error path covered by catch block; TEST_CASE:loop/run forwards tool declaration set to the provider request; TEST_CASE:loop/run rejects invalid loop_type; TEST_CASE:loop/set_capture_mode: invalid mode -> InvalidParams; TEST_CASE:loop/set_capture_mode: valid modes; TEST_CASE:loop/set_parent_provider callable | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 12 | `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` | FN:attach; FN:t; TEST_CASE:E1.5: same-turn parallel loop/meta_loop + calculate both succeed (V1-a); TEST_CASE:loop/meta_loop: bridge failure truth table (V4/V5/V6); TEST_CASE:loop/meta_loop: cancellation scope token (V7); TEST_CASE:loop/meta_loop: max_duration_sec is checked only at the run boundary (V7); TEST_CASE:loop/meta_loop: parallel batch in-flight provider calls receive the run cancel token; TEST_CASE:loop/meta_loop: parallel tool-call batch (V7) | A | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 13 | `examples/pdk_chat_demo/tests/test_model_physical_observability.cpp` | TEST_CASE:observability: the assistant message records the physical model; TEST_CASE:observability: the legacy path writes no model field; TEST_CASE:observability: the model.response event carries the physical model; TEST_CASE:observability: the usage entry carries the physical model and reason; TEST_CASE:observability: without routing the assistant message has no model field | C/D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 14 | `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_commands.cpp` | FN:lock | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 15 | `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_error_containment.cpp` | FN:lock | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 16 | `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_mode.cpp` | FN:lock | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 17 | `examples/pdk_chat_demo/tests/test_plan_execute_loop_integration.cpp` | FN:make_engine_with_mock_responses | A | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 18 | `examples/pdk_chat_demo/tests/test_session_tree_commands.cpp` | FN:extract_session_id | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 19 | `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp` | FN:plan_with_tool_call | A | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 20 | `examples/pdk_chat_demo/tests/test_tool_model_router.cpp` | TEST_CASE:tool-model-router: engine wiring dispatches the physical model | C | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 21 | `examples/pdk_chat_demo/tests/test_usage_entry_persistence.cpp` | TEST_CASE:usage entry: a chat turn persists a usage entry into the session jsonl | D | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | examples_pdk_chat_demo_mode_equivalence=PASS test_pdk_chat_demo_cli_args=PASS test_pdk_chat_demo_modes=PASS |
| 22 | `tests/test_default_approval_surface.cpp` | TEST_CASE:ADR-0098 D1/V1: ReadOnly 工具未被误伤（默认面收紧只影响需审批路径）; TEST_CASE:ADR-0098 D1/V1: 默认无审批通道 ⇒ 需审批调用 fail-closed; TEST_CASE:ADR-0098 D2: 宿主路径拒绝产出 canonical PermissionDenied（typed 信封）; TEST_CASE:ADR-0098 D3: set_execution_policy 保留已注入的显式 callback; TEST_CASE:ADR-0098 D3: 唯一显式 opt-in API 生效; TEST_CASE:ADR-0098 D3: 组合规则 —— 空 callback 重置 / 契约绑定引擎拒绝改状态 | A | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | test_default_approval_surface=PASS |
| 23 | `tests/test_subengine_policy_matrix.cpp` | TEST_CASE:ADR-0097 V2/V3 closure: real parent-child DSLEngine nested denial | A | 已显式注入（ToolCoordinator / make_test_auto_callback / set_approval_callback / apply_subengine_contract） | 2026-12-26 | test_subengine_policy_matrix=PASS |

## ③ 不受影响但须登记

| # | 文件 | 稳定符号 / 测试名 | 构造点类别 | 处置 | 登记日期 | 运行时证据 |
|---|---|---|---|---|---|---|
| 1 | `examples/agent_basic/main.cpp` | FN:main | B | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | 未注册 ctest / 示例源码 |
| 2 | `examples/agent_loop/agent_loop.cpp` | FN:main | B | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | examples_agent_loop_legacy_marker=PASS examples_agent_loop_smoke=PASS |
| 3 | `examples/agent_simple/simple.cpp` | FN:main | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | 未注册 ctest / 示例源码 |
| 4 | `examples/meta_loop/meta_loop.cpp` | FN:run_budget_demo; FN:run_generation_demo; FN:run_real_llm_demo | A/B | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | examples_meta_loop_smoke=PASS test_meta_loop_bridge=PASS |
| 5 | `examples/pdk_chat_demo_evolution/evolution_session.cpp` | FILE_SCOPE | C | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | 未注册 ctest / 示例源码 |
| 6 | `examples/phase5_yield_token_generator/main.cpp` | FN:main | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | 未注册 ctest / 示例源码 |
| 7 | `examples/pkm_temporal_demo/tests/test_scenarios.cpp` | TEST_CASE:Scenarios: all 4 .agent.md files parse via DSLEngine::from_file; TEST_CASE:Scenarios: parsed engines are non-null | B | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | pkm_temporal_demo_async_poll=PASS pkm_temporal_demo_blocking=PASS pkm_temporal_demo_idempotent=PASS |
| 8 | `examples/slice_01_tool_call/main.cpp` | FN:main | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | 未注册 ctest / 示例源码 |
| 9 | `examples/turn_loop/turn_loop.cpp` | FN:make_runtime | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | examples_turn_loop_smoke=PASS test_yolo_turn_loop_e2e=PASS |
| 10 | `tests/test_agent_lifecycle_emit.cpp` | TEST_CASE:CognitiveWorker start() emit agent.spawned | C | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_agent_lifecycle_emit=PASS |
| 11 | `tests/test_basic.cpp` | TEST_CASE:Engine Execution (Simple DSL); TEST_CASE:Tool Call Execution (Conceptual) | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_basic=PASS |
| 12 | `tests/test_causal_ordering.cpp` | TEST_CASE:CognitiveWorker A→B 因果链 (parent_trace 透传至 payload, causal_order 判定) | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_causal_ordering=PASS |
| 13 | `tests/test_cognitive_worker.cpp` | FN:make_engine_with_mock; TEST_CASE:CognitiveWorker 5 sequential real LLM tasks consistent; TEST_CASE:CognitiveWorker ReAct JSON contract with real LLM | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_cognitive_worker=PASS |
| 14 | `tests/test_context_compactor.cpp` | TEST_CASE:DSLEngine check_and_compact does nothing without compactor; TEST_CASE:DSLEngine set_context_compactor stores unique_ptr | C | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_context_compactor=PASS |
| 15 | `tests/test_dsl_semantics.cpp` | TEST_CASE:multi-node block without graph_type is rejected readably | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_dsl_semantics=PASS |
| 16 | `tests/test_dslengine_session.cpp` | TEST_CASE:DSLEngine session 重载 — 首次调用创建 TaskSession，ctx[user_input] 正确; TEST_CASE:多轮复用 + LayeredContext 桥接 | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_dslengine_session=PASS |
| 17 | `tests/test_engine.cpp` | TEST_CASE:Engine appends and executes generated DSL | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_engine=PASS |
| 18 | `tests/test_engine_bus_integration.cpp` | TEST_CASE:DSLEngine injects bus and forwards subscribe; TEST_CASE:DSLEngine subscribe forwards to injected bus; TEST_CASE:DSLEngine subscribe returns 0 when no bus injected; TEST_CASE:Engine bus integration concurrent 1000x emit no deadlock | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_engine_bus_integration=PASS |
| 19 | `tests/test_engine_factory.cpp` | TEST_CASE:test_engine_create_with_custom_config; TEST_CASE:test_engine_create_with_default_config; TEST_CASE:test_engine_create_with_dependencies | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_engine_factory=PASS |
| 20 | `tests/test_engine_stream_redactor_wiring.cpp` | TEST_CASE:engine.run() honors a redactor that rejects chunks; TEST_CASE:engine.run() wires stream_redactor down to the executor | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_engine_stream_redactor_wiring=PASS |
| 21 | `tests/test_evaluator.cpp` | FN:make_engine_with_mock | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_evaluator=PASS |
| 22 | `tests/test_execution_result_error_taxonomy.cpp` | TEST_CASE:ADR-0094 D3: scheduler fills error_code only for budget exhaustion / unknown tool | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_execution_result_error_taxonomy=PASS |
| 23 | `tests/test_executor_with_mock_provider.cpp` | TEST_CASE:DSLEngine defaults to MockLLMProvider (no local LLM needed); TEST_CASE:End-to-end: DSLEngine → TopoScheduler → ExecutionSession → NodeExecutor → MockLLMProvider; TEST_CASE:set_llm_provider replaces default MockLLMProvider | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_executor_with_mock_provider=PASS |
| 24 | `tests/test_fork_join_dsl_real_parallel.cpp` | FN:in; TEST_CASE:Routing FORK and JOIN nodes do not throw logic_error from NodeExecutor | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_fork_join_dsl_real_parallel=PASS |
| 25 | `tests/test_g1_coding_assistant.cpp` | TEST_CASE:g1_coding_assistant: MockLLMProvider wiring via DSLEngine + callback | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_g1_coding_assistant=PASS |
| 26 | `tests/test_generate_subgraph_e2e.cpp` | TEST_CASE:L-C7: generate_subgraph after a join is allowed (fork branch boundary); TEST_CASE:L-C7: parser rejects generate_subgraph inside a fork branch | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_generate_subgraph_e2e=PASS |
| 27 | `tests/test_generate_subgraph_real_llm.cpp` | TEST_CASE:real LLM: generate_subgraph registers and executes a /dynamic graph end-to-end; TEST_CASE:real LLM: injected available_tools drive a tool_call generation | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | 未注册 ctest / 示例源码 |
| 28 | `tests/test_helpers/dsl_harness.h` | FN:dynamic_graph_without_type | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | 未注册 ctest / 示例源码 |
| 29 | `tests/test_llm_provider_propagation.cpp` | TEST_CASE:child provider chain preserves CostTrackingDecorator (no re-wrap); TEST_CASE:dual-engine concurrency isolation; TEST_CASE:fork_join loop DSL can be parsed; TEST_CASE:from_markdown invalid DSL throws; TEST_CASE:from_markdown single-param backward compat; TEST_CASE:from_markdown single-param invalid DSL throws; TEST_CASE:from_markdown with parent provider uses it; TEST_CASE:from_markdown with provider bypasses decorate; TEST_CASE:plan_execute loop DSL can be parsed; TEST_CASE:react loop DSL can be parsed; TEST_CASE:set_borrowed_provider overwrite; TEST_CASE:set_borrowed_provider routes get_llm_provider | A/D | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_llm_provider_propagation=PASS |
| 30 | `tests/test_loop_phases.cpp` | TEST_CASE:loop_phases run_execute_phase: parse failure returns false + execute_error_out filled; TEST_CASE:loop_phases run_execute_phase: valid DSL returns true | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_loop_phases=PASS |
| 31 | `tests/test_model_virtual_routing.cpp` | TEST_CASE:routing: a failed assembly leaves the engine with a working provider; TEST_CASE:routing: an immediate assembly failure rolls back and keeps the provider; TEST_CASE:routing: engine default (ctor) chain is wrapped when the wrapper arrives later; TEST_CASE:routing: engine wraps the outermost layer on the set_llm_provider path (HC-1); TEST_CASE:routing: full opt-in decorator chain still accepts the routing layer; TEST_CASE:routing: heterogeneous candidates are rejected at assembly time; TEST_CASE:routing: no wrapper injected leaves the chain untouched; TEST_CASE:routing: virtual id colliding with a runtime physical id fails assembly | C | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_model_virtual_routing=PASS |
| 32 | `tests/test_no_llm.cpp` | TEST_CASE:Execute Assign + ToolCall Workflow; TEST_CASE:Execute Assign with Inja Functions; TEST_CASE:Resource Node Injection | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_no_llm=PASS |
| 33 | `tests/test_pdk_chat_session.cpp` | FN:available_models | D | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_pdk_chat_session=PASS |
| 34 | `tests/test_pdk_chat_session_request_assembly.cpp` | TEST_CASE:ChatSession: harness path puts AGENTS.md into the first request system; TEST_CASE:ChatSession: load_context_files=false keeps the system prompt bare | D | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_pdk_chat_session_request_assembly=PASS |
| 35 | `tests/test_pdk_chat_session_skill_scope.cpp` | TEST_CASE:ChatSession: reading a skill's SKILL.md narrows the tools the model sees | D | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_pdk_chat_session_skill_scope=PASS |
| 36 | `tests/test_pdk_chat_session_toolcall_delta.cpp` | TEST_CASE:harness tool_call delta: short seeds | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_pdk_chat_session_toolcall_delta=PASS |
| 37 | `tests/test_pdk_chat_session_toolcall_streaming.cpp` | FN:lk | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_pdk_chat_session_toolcall_streaming=PASS |
| 38 | `tests/test_pdk_chat_session_transcript.cpp` | FN:make_temp_dir | D | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_pdk_chat_session_transcript=PASS |
| 39 | `tests/test_pdk_fork_join.cpp` | FN:make_minimal_engine | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_pdk_fork_join=PASS |
| 40 | `tests/test_pdk_macros.cpp` | FN:make_minimal_engine | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_pdk_macros=PASS |
| 41 | `tests/test_pdk_plan_execute.cpp` | FN:make_engine_with_mock_responses | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_pdk_plan_execute=PASS |
| 42 | `tests/test_plan_execute_realllm.cpp` | FN:make_engine_with_echo | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | 未注册 ctest / 示例源码 |
| 43 | `tests/test_plan_execute_restart.cpp` | FN:make_engine_with_responses | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_plan_execute_restart=PASS |
| 44 | `tests/test_scheduler.cpp` | FILE_SCOPE; TEST_CASE:handle_node_completion_failure | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_scheduler=PASS |
| 45 | `tests/test_simple_orchestrator.cpp` | TEST_CASE:LLMError::Cancelled maps to ErrorCode::Cancelled; TEST_CASE:SimpleCognitiveOrchestrator JSON parse failure; TEST_CASE:SimpleCognitiveOrchestrator LLM error injection; TEST_CASE:SimpleCognitiveOrchestrator end-to-end JSON output; TEST_CASE:SimpleCognitiveOrchestrator forwards stop_token to LLM provider; TEST_CASE:SimpleCognitiveOrchestrator mock success chain; TEST_CASE:SimpleCognitiveOrchestrator passes empty model to provider; TEST_CASE:SimpleCognitiveOrchestrator tool not found | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_simple_orchestrator=PASS |
| 46 | `tests/test_tool_stream_update.cpp` | TEST_CASE:AC-1 engine-injected sink makes stream:true tool stream and silences the warning; TEST_CASE:AC-2b without an injected sink the node warns and still runs (old behaviour) | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_tool_stream_update=PASS |
| 47 | `tests/test_toolcall_delta_progress.cpp` | TEST_CASE:adapter tool_call delta: real decorator chain forwards listener | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_toolcall_delta_progress=PASS |
| 48 | `tests/test_toolcall_streaming_delta.cpp` | TEST_CASE:AC-3 guard (a): real decorator chain does not break the chunk SPI | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_toolcall_streaming_delta=PASS |
| 49 | `tests/test_yield_node.cpp` | TEST_CASE:DSLEngine end-to-end NEXT yield produces __yield__ context key | A | 不受影响（未触发需审批路径；行为不变） | 2026-12-26 | test_yield_node=PASS |

## ④ `is_retryable` 翻转登记（既有依赖「可重试」的断言）

| # | 文件 | 稳定符号 / 测试名 | 处置 | 登记日期 | 运行时证据 |
|---|---|---|---|---|---|
| 1 | `src/core/types/execution_result.h` | `is_retryable()` | 语义翻转：`error_code == nullopt` ⇒ 可重试；`PermissionDenied`（拒绝信封）⇒ **不可重试**（D2） | 2026-12-26 | `grep -rn is_retryable src tests` ⇒ 消费者仅 `execution_result.h:31` / `session.cpp:63`（`record_failure`） / `session.h:150` |
| 2 | `src/core/types/session.cpp` | `record_failure`（`:63` 调用 `is_retryable`） | 拒绝（`PermissionDenied`）不再累计失败计数（语义对齐：拒绝不是可重试失败） | 2026-12-26 | `tests/test_session.cpp` + `tests/test_execution_result_error_taxonomy.cpp` ctest PASS |
| 3 | `tests/test_execution_result_error_taxonomy.cpp` | 错误分类断言 | **无需改动**（用显式错误码，不依赖 `PermissionDenied` 可重试） | 2026-12-26 | ctest PASS |
| 4 | `tests/test_default_approval_surface.cpp` | `ADR-0098 D2: outcome 四值…` | 新增断言 `is_retryable()==false`（针对 `PermissionDenied` 信封） | 2026-12-26 | ctest PASS |

> 结论：既有断言中**无**依赖「拒绝路径可重试」的用例 ⇒ 翻转零既有测试改动。

## ⑦ 非构造点改动登记（D2 类型/签名适配，不入四类构造点统计）

| 文件 | 改动 | 依据 |
|---|---|---|
| `include/agenticdsl/policy/approval_types.h` | 新增 `ApprovalOutcome` 枚举 + `DenialReason::denied_by_policy`（additive=9） | ADR-0098 D2 |
| `include/agenticdsl/policy/iapproval_handler.h` | `process_request` 返回 `ApprovalOutcome` | ADR-0098 D2 |
| `src/common/policy/approval_handler.{h,cpp}` | 四步判定映射 outcome（no_transport / denied_by_approval / denied_by_policy / approved） | ADR-0098 D2 |
| `src/core/types/tool_result.h` | `error_code` typed 字段（`PermissionDenied`） | ADR-0098 D2（同步独立仓发布面） |
| `src/modules/executor/node_executor.cpp` | 消费 outcome + 三格序 + 宿主 typed `ToolCallDeniedError` | ADR-0098 D2 |
| `src/common/tools/tool_coordinator.cpp` | 投影 `ToolResult.meta.error_code` | ADR-0098 D2 / AC-B2 ② |
| `src/common/governance/cross_cutting/hook_pattern.cpp` | 适配 outcome（`(void)` 显式丢弃：既有 V1 简化钩子不短路） | ADR-0098 D2 |
| `src/common/governance/mutation_governor.cpp` | 适配 outcome | ADR-0098 D2 |
| `src/core/engine.{h,cpp}` | 默认 callback 置空 + `set_approval_callback` + 组合规则 + `run_in_flight_` | ADR-0098 D1/D3 |
| `tests/test_execution_policy.cpp` | 两处 `REQUIRE` 改 `ApprovalOutcome::approved/denied_by_approval` | ADR-0098 D2（类型适配） |
| `tests/test_bus_pattern.cpp` `test_composition_pattern.cpp` `test_cross_cutting_e2e.cpp` `test_cross_cutting_orchestrator.cpp` `test_decorator_pattern.cpp` `test_gepa_phase2.cpp` `test_hook_pattern.cpp` `test_mutation_governance.cpp` | `process_request` override 适配 `ApprovalOutcome` | ADR-0098 D2（类型适配） |
| `scripts/check-no-auto-approve.sh` | 新增静态守卫（AC-B4） | ADR-0098 V4 |
| `tests/test_default_approval_surface.cpp` | 新增 AC-B1..B4/B7 测试（14 TEST_CASE） | ADR-0098 V1–V4 |

## ⑤ D6 点名的 4 处过期文本 / 既有断言登记

| 原位置 | 原内容 | 处置 | 登记日期 | 证据 |
|---|---|---|---|---|
| `src/core/engine.h:199-206` | 「全局默认不动 / auto-approve 保持原样」 | 替换为 ADR-0098 D1/D3 新注释（契约绑定失败语义 + 默认面 fail-closed） | 2026-12-26 | `git diff src/core/engine.h` |
| `src/core/engine.cpp:479-481` | 同上（`set_execution_policy` 注释） | 替换为 D3 规则 1–4 新注释（含 `std::logic_error` 载体） | 2026-12-26 | `git diff src/core/engine.cpp` |
| `tests/test_subengine_security_defaults.cpp:79-92` | 「默认自动批准仍可用」断言成功 + invoked==1 | 换为新安全断言（fail-closed + `PermissionDenied` + invoked==0） | 2026-12-26 | `./build-test/tests/test_subengine_security_defaults` ⇒ PASS |
| `tests/test_subengine_security_defaults.cpp:211-214` | 「生产面恰好两处命中」 | 换为「非测试面调用点 == 0」（src/pdk/include 三条） | 2026-12-26 | 同上 PASS |

## ⑥ ctest 判据（排序后的测试名集合 + exit code）

- 改动前（基线）总数: **411**
- 改动后总数: **398**
- 新增测试名（1）: test_default_approval_surface
- 删除测试名（14）: test_distillation_capture_training_real_llm, test_e2e_real_llm, test_e2e_real_llm_errors, test_e2e_real_llm_generate_subgraph, test_e2e_real_llm_multi_turn, test_generate_subgraph_real_llm, test_gepa_loop_real_llm, test_harness_mutation_proposal_real_llm, test_l2_real_llm_e2e, test_loop_agent_plan_execute_realllm, test_pdk_chat_session_harness_real_llm, test_plan_execute_realllm, test_react_loop_real_llm, test_skill_compiler_real_llm
- 失败: (无)

## ⑧ 测试面豁免登记（`make_test_auto_callback` 仅限测试面，AC-B7）

| # | 文件 | 命中行数 | 面 | 登记日期 |
|---|---|---|---|---|
| 1 | `tests/test_budget_agent_hooks.cpp` | 1 | 测试面（允许） | 2026-12-26 |
| 2 | `tests/test_command_registry.cpp` | 3 | 测试面（允许） | 2026-12-26 |
| 3 | `tests/test_env_validation_hook.cpp` | 1 | 测试面（允许） | 2026-12-26 |
| 4 | `tests/test_execution_policy.cpp` | 2 | 测试面（允许） | 2026-12-26 |
| 5 | `tests/test_hook_source_revocation.cpp` | 1 | 测试面（允许） | 2026-12-26 |
| 6 | `tests/test_hook_wiring_e2e.cpp` | 3 | 测试面（允许） | 2026-12-26 |
| 7 | `tests/test_subengine_security_defaults.cpp` | 3 | 测试面（允许） | 2026-12-26 |
| 8 | `tests/test_tool_cancel_semantics.cpp` | 2 | 测试面（允许） | 2026-12-26 |
| 9 | `tests/test_tool_coordinator.cpp` | 8 | 测试面（允许） | 2026-12-26 |
| 10 | `tests/test_tool_coordinator_hooks.cpp` | 3 | 测试面（允许） | 2026-12-26 |
| 11 | `tests/test_tool_execution_events.cpp` | 1 | 测试面（允许） | 2026-12-26 |
| 12 | `examples/pdk_chat_demo/tests/test_command_help.cpp` | 2 | 测试面（允许） | 2026-12-26 |
| 13 | `examples/pdk_chat_demo/tests/test_loop_agent_cancellation.cpp` | 3 | 测试面（允许） | 2026-12-26 |
| 14 | `examples/pdk_chat_demo/tests/test_pdk_chat_unknown_command.cpp` | 2 | 测试面（允许） | 2026-12-26 |
| 15 | `examples/pdk_chat_demo/tests/test_session_tree_commands.cpp` | 8 | 测试面（允许） | 2026-12-26 |
| 16 | `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp` | 1 | 测试面（允许） | 2026-12-26 |
| 17 | `src/common/policy/approval_callbacks.cpp` | 1 | 非测试面（定义/说明） | 2026-12-26 |
| 18 | `src/common/policy/approval_callbacks.h` | 1 | 非测试面（定义/说明） | 2026-12-26 |

> 非测试面**调用点** = 0：由 `scripts/check-no-auto-approve.sh` 判定（rc=0）；`src/common/policy/approval_callbacks.*` 为**定义处**（不计调用点）；`tests/test_subengine_security_defaults.cpp` 3 行为**断言字符串**（非调用）。

