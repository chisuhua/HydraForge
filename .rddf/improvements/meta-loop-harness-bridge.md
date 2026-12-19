# meta-loop-harness-bridge

**优先级**: 🟢 P2
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: harness → meta-loop 桥接：loop/meta_loop 工具 + lib/loop/meta_loop.agent.md
**Baseline items**: （无）
**架构依据**: [ADR-0094](../../docs/adr/adr-0094-meta-loop-harness-bridge.md)（🔍 Proposed；oracle REJECT→APPROVE 复审 + critic APPROVE_WITH_CONDITIONS / 0 BLOCKER）

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-19：AC-1..AC-8 全兑现 —— 实现 commit 38d0ae04（ADR-0094 实施）；守卫 examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp + tests/test_execution_result_error_taxonomy.cpp；轻量路径，无 openspec change/archive）

## metis 结论（2026-12-19 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 契约固定住 > 功能丰富度；宁可少做不可偷偷多做 | 8 条 AC 全部可机判；不做清单显式写出 |
| 歧义（P0） | `ExecutionResult` 有两个同名类型（`agenticdsl::ExecutionResult` 有 `error_code` / 嵌套 `ExecutionSession::ExecutionResult` 无） | What Changes #3 点名两者；嵌套结构加 `error_code`（additive） |
| 歧义（P0） | `ToolNotRegistered` 确定机制未定（当前只有异常 message） | 写死：`node_executor` 抛 typed exception → `ExecutionSession` catch 分类（`node_executor.h/.cpp` 纳入改动面） |
| 歧义（P0） | 其余失败若填 `Unknown` 会扩大 `is_retryable()` 翻转面 | 核心只填 `BudgetExhausted` + `ToolNotRegistered`，其余保持 `nullopt`；JSON 层兜底 `"Unknown"` |
| 事实错误（P0） | 「`src/` 无生产消费者」错：`DSLEngine::run(UserSession&…)` → `TaskSession::record_failure()` → `is_retryable()`（`engine.cpp:549` / `session.cpp:61-66`） | Impact 风险句订正；该影响写入 AC-4 与 design.md 登记项 |
| 歧义（P0） | `terminated_by_budget` 的 `ok=false` 映射未点名（直觉写法 `ok=result.success` 会输出 `ok=true`） | AC-4 显式断言 `ok=false` + `terminated_by_budget=true` + `error_code=BudgetExhausted` |
| 缺失 AC（P0） | 每个 AC 缺测试载体位置 / `agent_cfg.tools` + 能力位前置 | 每个 AC 写载体；AC-1 点名 `agent_cfg.tools` 含 `loop/meta_loop` 与 `set_model_capabilities(true)` |
| 歧义（P0） | 白名单实现被低估：默认 registry 非空、重名注册抛异常、`llama-default` 不在 `list_metadata()` | What Changes #5 写明 unregister/重注册顺序 + 禁止改 `registry.cpp` 默认表 |
| 缺失 AC（P0） | ADR 登记回填缺失（关联 change / AC 映射 / 状态 / active-status 计数） | AC-8 增第 7 项治理回填 |
| 歧义（P1） | 返回 JSON 键集口径分裂（是否含 `success`）、`results` / `dynamic_paths` 语义未定 | design.md 定义（与 `loop/run`/`loop/execute_plan` 的 `ok`+`success` 惯例对齐）；improvement 仅引用 |
| 歧义（P1） | 真值表缺：`prompt` 空/缺、`context` 非对象 JSON、`context` 含 `user_input` 的合并顺序、校验顺序 | What Changes 边界节补；design.md 写死 |
| 边界（P1） | `§四.1` 不存在（实为 §四 第 1 条，行 68-72） | 本文改用实际定位 |
| 范围（P1） | 「可选 must_realllm」不可机判 | 明确**不做**（运行层已有 `tests/test_generate_subgraph_real_llm.cpp`，桥接层 mock 足够） |
| 文档（P1） | `pdk_manifest.json` / `config.json` 改什么没写 | AC-8 写具体：`provided_tools += "loop/meta_loop"`（`entry_tool` 不动）；`config.json` 两处（`agent.tools` + `activation_events`，现状解析型） |
| AI slop（P2） | What Changes 抄 ADR 细节 → 三份事实源 | 精简为范围边界 + 不做清单 + 改动面；细节引用 ADR/design.md |
| 估时（P2） | 2–3 天偏乐观 | 改 3–5 天 |
| 边界（P2） | 串行两次调用残留 / 并行批次 / 非对象 context | 写进 AC-3/AC-7 断言 |

## Why

**现状事实（可复核，2026-12-19）**：

- `generate_subgraph`（meta-loop）运行时已就绪：`generate-subgraph-min-support` Phase 1–5 已归档
  （`openspec/specs/generate-subgraph-runtime/spec.md`）；`examples/meta_loop` + `test_generate_subgraph_real_llm`
  是消费者/E2E。
- **turn → meta 在生产路径不可达**：harness（`pdk/chat_session/src/agent_harness.cpp`）只经
  `ToolRegistry` 声明/调用工具、不执行 DSL 图；`lib/loop/*.agent.md`（react / plan_execute / fork_join）
  不含 `generate_subgraph`；`lib/`、`pdk/` 对该节点引用计数 = 0。
  登记点：`examples/pdk_chat_demo/tests/test_generate_subgraph_pdk_chat.cpp:255-259`（Reachability Gap）、
  `docs/architecture/meta-loop-architecture-2026-12.md` §四 第 1 条（行 68-72）/ §八（行 166）。
- **为什么现在做**：meta-loop 支持线（Phase 1–5）刚收口，只差生产入口；ADR-0094 已定桥接形态与契约
  （单一工具 `loop/meta_loop` + 子 DSLEngine 隔离）。ADR 为 🔍 Proposed ⇒ 沿用「实施先于翻牌」先例立项实施。

## What Changes

按 **ADR-0094 D1–D7** 实施（契约细节以 ADR 为准；字段表 / 节点序列等进 change design.md）：

1. `pdk/loop_agent`：注册单一工具 `loop/meta_loop`（`domain=loop`、`category=Execute`、
   `allowed_layers={Workflow}`、`requires_approval_in_agent=true`；`input_schema`：`prompt`（string 必填）
   + `context`（JSON 编码 string，可选缺省 `"{}"`））；内部加载 `lib/loop/meta_loop.agent.md` 起子
   `DSLEngine`（`from_markdown(tpl, *tls_parent_provider)` + `ExecutionFlag::Autonomous`）。
2. `lib/loop/meta_loop.agent.md`：`start → generate_subgraph → end`；`/__meta__` `execution_budget`
   （`max_llm_calls` / `max_subgraph_depth` / `max_nodes`）；prompt_template 用 `{{ user_input }}` 与注入变量；
   子引擎注册 `llama-default` = `ProviderLLMTool`。
3. core additive（**仅这两个码，其余保持 `nullopt`**）：嵌套 `ExecutionSession::ExecutionResult` 新增
   `error_code` 字段；`ExecutionSession` / `TopoScheduler` 填 `ExecutionResult.error_code`：
   预算耗尽 → `BudgetExhausted`（深度耗尽已有 `topo_scheduler.cpp:275-276`），未注册工具 →
   `ToolNotRegistered`（识别机制：`node_executor` 抛 typed exception → `ExecutionSession` catch 分类；
   该 typed exception 改动把 `node_executor.h/.cpp` 纳入允许改动面）。**不改** `agent_harness.cpp` /
   `tool_call_executor.h`。
4. 上下文/返回：显式通道仅 `user_input`（= `prompt`）与 `context`；返回 JSON 键集/`results`/`dynamic_paths`
   语义/`error` 去前缀在 design.md 定死（对齐 `loop/run` / `loop/execute_plan` 的 `ok`+`success` 惯例）；
   失败真值表按 ADR-0094 D3（`ProviderNotConfigured` 为桥接层自有字符串码，不扩 `ErrorCode` 枚举）。
   边界：`prompt` 空/缺、`context` 非对象 JSON、`context` 含 `user_input` 的合并顺序、校验顺序
   （参数 → provider → 建子引擎）在 design.md 写死。
5. 工具白名单：`unregister_tool_function` 剔除 `session.*` / mock `web_search` / `get_weather`；
   `calculate` 先 unregister 再带 `input_schema` 重注册（重名会抛，`registry.cpp:271`）；
   `llama-default` 走 `register_llm_tool`（不在 `list_metadata()`）；**禁止改 `registry.cpp` 默认工具表**；
   **不**转发宿主工具。
6. 已知限制（按 ADR-0094 D6，可测断言锁死）：取消/超时不打断进行中调用；`max_duration_sec` 仅在
   `finalize_execution` / YIELD 路径检查；并行 worker 线程 provider 缺失 → fail-fast
   `ProviderNotConfigured`；内层无事件；harness `tokens_used`/`cost_usd` 不含 meta-loop token。
7. 文档/治理同步：见 AC-8。

**明确不做**：不改 `AgentHarness` 循环；不给 `loop/run` 加 loop_type；不复用 `loop/execute_plan`；
不转发宿主工具（另立 ADR）；Q5 `dsl.*` 事件面 / Q6 预算跨层接通 / 取消超时贯通 / provider 传播贯通
（均列 ADR-0094 §六 后续项）；**不做**桥接层 `must_realllm`（运行层已有 `tests/test_generate_subgraph_real_llm.cpp`）。

## Acceptance Criteria

（= ADR-0094 §五 V1–V8；每个 AC 附测试载体）

- [x] AC-1（V1，可达性 mock）：载体 = `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（新增；
      `CMakeLists.txt` 加 `add_executable`+`add_test`+`LOOP_AGENT_SO_PATH`+`-Wl,--export-dynamic`，参照
      `:1466-1500` 的 `test_loop_agent_autonomous` 块）。前置：`agent_cfg.tools` 含 `"loop/meta_loop"` +
      `set_model_capabilities(true)`；`enable_turn_loop` 开启后，harness 的 tool_call 调 `loop/meta_loop`
      （经 `CoordinatorBackend`，带非空 `context`）→ 子引擎注册 ≥1 张 `/dynamic/**` 图并执行其节点；
      `results` 出现在返回 JSON。
- [x] AC-2（V2，turn / 事件零污染）：同一载体。该 turn 只产生自己的 `harness.turn.*`；子引擎 provider 响应
      不计入 turn / `tokens_used`；父引擎 `get_session_cost()` / tokens 单次增长；已退役事件族精确 pattern
      `grep -rn "loop\.turn\|loop\.decision\|loop\.done\|loop\.error" src/ pdk/ examples/` = 0（沿用
      ADR-0090 V9 口径，单次执行即可，不新造 guard 脚本）。
- [x] AC-3（V3，上下文隔离）：同一载体。子引擎 `working` 层只来自两个显式通道（`user_input` = `prompt`；
      `context` JSON 字符串，解析失败 → `InvalidParams`）；harness 会话历史/敏感键不出现在生成 prompt
      与返回结果；串行两次调用第二次 `results` 不含第一次的键；`context` 非对象 JSON 不崩（返回可诊断错误）。
- [x] AC-4（V4，失败可判，按 ADR-0094 D3 真值表）：载体 = `test_meta_loop_bridge.cpp`（桥接 JSON 断言）+
      `tests/test_execution_result_error_taxonomy.cpp`（新增 case：`ToolNotRegistered` ⇒ `is_retryable()==false`；
      `BudgetExhausted` 两态仍 true；**其余失败保持 `nullopt` ⇒ 仍 true**）。显式断言：深度耗尽 →
      `success=true` / JSON `ok=false` / `terminated_by_budget=true` / `error_code="BudgetExhausted"`
      （否定 `ok=result.success` 写法）；llm/node 耗尽 → `ok=false`+`BudgetExhausted`；`ToolNotRegistered` /
      `InvalidParams` / `ProviderNotConfigured` / `Unknown` 可区分；**无** mock fallback 假成功；0 图
      （`dynamic_paths=[]`、`ok=true`）/ 单图（string）/ 多图（array）三态各断言；design.md 含
      `is_retryable()` 翻转登记（含生产消费者 `TaskSession::record_failure()` 影响）。
- [x] AC-5（V5，预算生效）：同载体 + 模板守卫（模板定位用 `HYDRAFORGE_LOOP_DIR`，不依赖 cwd 上溯——
      否则 ctest `WORKING_DIRECTORY` 不同会假失败）：模板 `/__meta__` 的 `max_llm_calls` / `max_nodes` /
      `max_subgraph_depth` 在桥接路径实际生效（不重复造 `test_generate_subgraph_e2e` 已覆盖的 E/J/S5a/S5b
      同型用例，只补桥接端到端一条）；模板必含 `/__meta__ execution_budget` 且子引擎注册 `llama-default`。
- [x] AC-6（V6，无宿主工具转发 / 白名单）：同载体。生成 prompt 的 `available_tools` 不含 mock 工具
      （`web_search` / `get_weather`）、`session.*`、宿主工具（`llama-default` 是 LLM 工具、不在
      `list_metadata()`，断言口径注明）；子引擎调宿主工具（如 `fs/read`）得 `ToolNotRegistered`。
- [x] AC-7（V7，取消/超时/并行限制有断言锁死）：取消载体 = `examples/pdk_chat_demo/tests/mock_blocking_provider.h`
      （参照 `test_loop_agent_cancellation.cpp`）：取消不打断进行中的 provider 调用；`max_duration_sec`
      仅在收尾/YIELD 检查；并行 worker 线程 provider 缺失走 `ProviderNotConfigured` fail-fast（确定性构造，
      不靠 sleep 造 flaky）。
- [x] AC-8（V8，文档/治理同步）：`meta-loop-architecture-2026-12.md` §四 第 1 条 / §八 / Q6（行 206）；
      `test_generate_subgraph_pdk_chat.cpp:255-259` 注释；`pdk/loop_agent/pdk_manifest.json`
      （`provided_tools += "loop/meta_loop"`，`entry_tool` 不动）+ README；`examples/pdk_chat_demo/config.json`
      两处（`agent.tools` + `activation_events`，注明插件加载器现状为解析型）；`docs/active-status.md`
      （计数/状态行）；**ADR-0094 元数据回填**（`关联 change` → change 名、`AC 映射` = V1–V8 ↔ AC-1..AC-8、
      状态决定）——由 architect / builder 收口，且 `tools/check_adr_status_parity.py` 通过。

## 已知债务与登记（2026-12-19 实施后核查）

- **输出键耦合**：`run_meta_loop` 按硬编码键 `"paths"` 构造 `results` / `dynamic_paths`（`pdk/loop_agent/src/pdk_entry.cpp`），与模板 `output_keys: ["paths"]` 隐式耦合 —— 目前由模板守卫测试（`test_meta_loop_bridge.cpp` V5 段）锁住，改模板须同改桥接。
- **manifest 元数据滞后**：`pdk/loop_agent/pdk_manifest.json` 的 `provided_tools` 已含 `loop/meta_loop`，但 `capabilities` 未声明 meta-loop，且 `input_schema` 仍是 `loop/run` 的 schema（无 per-tool schema）。
- **`is_retryable()` 翻转**：`ToolNotRegistered` 使 `ExecutionResult::is_retryable()` 由 `true`（nullopt 兜底）翻为 `false`；生产消费者 `DSLEngine::run(UserSession&…)` → `TaskSession::record_failure()`。无 openspec change/design.md，登记于 ADR-0094 §四 + 本文件 Impact。
- **`ToolCoordinator` 丢弃结构化 `error_code`**：经 harness/`CoordinatorBackend` 消费时桥接的 `ToolNotRegistered` / `BudgetExhausted` 只剩 message 文本（`tool_coordinator.cpp:807-815` 归 `Unknown`）—— 已登记 ADR-0094 §六 第 7 条，另案裁决。

## Capabilities

- turn → meta-loop 首次有可运行、可测试、可文档化的生产路径（harness 经工具面调 `loop/meta_loop`）。
- 子引擎隔离语义（上下文 / 预算 / provider）有契约与回归守卫。
- 失败语义可机判（真值表），无 mock fallback 假成功。

## Impact

- **改动面**：`pdk/loop_agent/src/pdk_entry.cpp`（工具注册/实现）+ `lib/loop/meta_loop.agent.md`（新）
  + `src/modules/scheduler/execution_session.{h,cpp}`、`topo_scheduler.cpp`、`src/modules/executor/node_executor.{h,cpp}`
  （additive `error_code` 填充 + typed exception）
  + 测试（`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` + CMake 注册 +
  `tests/test_execution_result_error_taxonomy.cpp` case）+ 文档/治理（AC-8）。
- **风险**：`tls_parent_provider` 生命周期（裸指针、thread_local：并行批次 fail、宿主替换 provider 即失效）；
  `exposure`/审批缝实现耦合（ADR-0092 已登记过渡约束）；模板缺 `/__meta__` 预算即无限制；
  `ToolNotRegistered` 会让 `ExecutionResult::is_retryable()` 翻 false —— 生产消费者 =
  `DSLEngine::run(UserSession&…)` → `TaskSession::record_failure()`（`engine.cpp:549` / `session.cpp:61-66`），
  影响 `failure_count_` / `determine_failure_mode()`；须 design.md 登记 + AC-4 单测。
- **估时**：3–5 天（实施 / 守卫测试 / 文档治理 三段；不含真实 LLM E2E 波动）。
- **依赖**：ADR-0094（已起草，🔍 Proposed）；`generate-subgraph-runtime` spec（已生效）；无前置 change。
