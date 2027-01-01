# ADR-0094: harness → meta-loop 桥接：单一工具 `loop/meta_loop` + 子引擎隔离

**日期**: 2026-12-19
**状态**: ✅ Approved（2026-12-21 作者批准（用户裁决）— **as-built 签批**：实现 commit `38d0ae04`，V1–V8 已勾；审稿：oracle 1 轮 REJECT（5 项必改全闭）+ 第 2 轮复审 APPROVE；critic 1 轮 APPROVE_WITH_CONDITIONS / 0 BLOCKER，记录见 `.rddf/reviews/adr-0094.md`。**限制保留**：D4（per-invocation 预算）/D6（取消、并行 TLS、用量口径）/V7 的已知限制不因本签批解除 —— 其中 **V7 已于 2026-12-22 按 E1 迁移矩阵改写为双态**（实现 commit `e34a5c9a`，主线 `533bf94f`，见 §五 V7）；D4（per-invocation 预算）与 D6（usage 口径）的 E2 迁移项已于 2026-12-23 由 `loop-runtime-execution-scope-e2` 承接落地（归档 `openspec/changes/archive/2026-12-23-loop-runtime-execution-scope-e2/`，见 §二 D4/D6 的 E2 迁移注记）：run scope 路径的父子预算与用量现行口径分别按 ADR-0096 D3（父子预算准入/结算，父 run 限额按启用项生效）与 D4（run 级单账本与多投影）执行（ADR-0096 V3/V4 已闭合）；**此处仅订正迁移落地状态与现行口径指针，不改 D4 决策语义与 D6 原 as-built 记录、不解除已知限制** —— per-invocation 子限额仍保留为子引擎局部约束（不再是唯一权威），scope 未命中路径与 ADR-0096 D5 的显式 legacy 兼容路径仍按原口径，D6 其余未迁移限制（如 Q5 内层 `dsl.*` 事件未决）仍保留）（D4/D6 在子引擎内层与 USD 成本维的实际接线边界见下方 2027-01-01 限定及 `:109`）
⏳ tracking: pending（change 目录名不含 0094 ⇒ ADR-TRACKING-01 占位；归档后改 shipped）
**作者**: HydraForge Solo Dev（AI agent 代拟；审稿记录见 `.rddf/reviews/adr-0094.md`）
**父决策**: [ADR-0090](adr-0090-turn-loop-ownership-cpp-harness.md)（turn loop 归 harness；§2.9 不变量）、[meta-loop-architecture-2026-12.md](../architecture/meta-loop-architecture-2026-12.md)（M1–M8 / Q1–Q7）、[ADR-0071](adr-0071-llm-native-agenticdsl-architecture.md) §D3（DSL 节点扩展）、[ADR-0091](adr-0091-native-tool-calling-protocol.md)（工具协议）、[ADR-0092](adr-0092-external-tool-security-defaults.md)（审批判据归属）
**关联 change**: `.rddf/improvements/meta-loop-harness-bridge.md`（2026-12-19 立项，AC-1..AC-8；openspec change 待建）
**AC 映射**: improvement AC-1..AC-8 ↔ 本 ADR §五 Verification V1–V8（逐条对应）

---

## 一、背景与问题

- **现状**：turn → meta（harness 调 meta-loop）在生产路径不可达。
  - harness（`pdk/chat_session/src/agent_harness.cpp`）只经 `ToolRegistry` 声明/调用工具，不执行 DSL 图；
  - `lib/loop/*.agent.md`（react / plan_execute / fork_join）不含 `generate_subgraph`；
  - `lib/`、`pdk/` 对 `generate_subgraph` 的引用计数为 0；
  - 登记点：`examples/pdk_chat_demo/tests/test_generate_subgraph_pdk_chat.cpp:255-259`（Reachability Gap）、`meta-loop-architecture-2026-12.md` §四.1 / §八（harness 桥接 ❌）。
- **运行时已就绪**：meta-loop 的 `generate_subgraph` 已由 `generate-subgraph-min-support`（Phase 1–5，归档 2026-12-19；生效契约 `openspec/specs/generate-subgraph-runtime/spec.md`）补齐，缺的只是生产入口。
- **约束**：ADR-0090 §2.9（meta-loop 只能在单 turn 内；迭代不计 turn；无 turn 事件；DSL 不得决定「再来一轮」）；meta-loop 架构文档 M1–M8。
- **可选缝隙**（已核实）：`loop/run`（`pdk/loop_agent/src/pdk_entry.cpp:686`）按 `loop_type` 加载 `lib/loop/<loop_type>.agent.md` 起子 `DSLEngine`；`loop/execute_plan`（`:601-622` / `:403-456`）从模型产出的 plan 抽 DSL 块起子引擎。二者都走 `DSLEngine::from_markdown(..., *tls_parent_provider)` + `ExecutionFlag::Autonomous`，子引擎自带 fresh `tool_registry_` / `budget_controller_`（`src/core/engine.cpp:94,96`）。

## 二、决策

### D1 形态：`pdk/loop_agent` 新增单一工具 `loop/meta_loop`

- harness 经既有的 `ToolRegistry` 工具面调用 `loop/meta_loop`（`domain=loop`、`category=Execute`、`allowed_layers={Workflow}`）；执行体 = 子 `DSLEngine`（加载 `lib/loop/meta_loop.agent.md`，`ExecutionFlag::Autonomous`）。
- **入参线型**（对齐 `ToolFunc` 扁平字符串入参与 `ToolCoordinator` Strict 校验）：`input_schema` 声明 `prompt`（string，必填）与 `context`（string，JSON 编码，可选，缺省 `"{}"`）；**不**把 `context` 声明为 `{"type":"object"}`（嵌套对象经 `apply_tool_arguments` 被 dump 成字符串，Strict 校验会 `InvalidParams` 拒绝）。
- 审批判据按 ADR-0092 D1/D2：`ToolMetadata.approval = {requires_approval_in_agent: true}`（与 `loop/execute_plan` 同形），**不以 `exposure` 当审批开关**；harness 侧的审批由宿主注入的 gate / `IExecutionPolicy` 决定。
- **不改** `AgentHarness` 循环、`loop/run` 的 `loop_type` 枚举、`loop/execute_plan`。

### D2 DSL 模板 `lib/loop/meta_loop.agent.md`

- 形状：`start → generate_subgraph → end`（单次生成，不写回边/自环）；`prompt_template` 取 `{{ user_input }}`，可使用既有注入变量（`available_tools` / `last_generated` / `remaining_budget`）；`output_keys` 落上下文（只消费第一个 key，同 `openspec/specs/generate-subgraph-runtime/spec.md`）。节点序列等细节留给 change 的 design.md。
- 模板**必须**含 `/__meta__` 的 `execution_budget`（`max_llm_calls` / `max_subgraph_depth` / `max_nodes`）—— 无预算 = 全 `-1`（无限制），须有守卫测试锁死。
- 子引擎**必须**注册 `llama-default` = `ProviderLLMTool`（复用 `loop/run` 既有工具，`pdk_entry.cpp:424-427`）⇒ 生成图内 `llm_call` 可用；`on_invalid` 取值留 design.md。

### D3 上下文、返回与失败契约

- **显式通道仅两个**：`user_input`（= 桥接入参 `prompt`，桥接写入子引擎 `working["user_input"]`，模板 `{{ user_input }}` 的来源；同 `loop/run` 口径）与 `context`（JSON 编码字符串，解析失败 → `InvalidParams`，合进 `working` 层；同 `loop/execute_plan` 口径）。**不**隐式复制 harness 会话历史/上下文（V3 断言：除这两项外无其它注入源）。
- 返回 JSON 最小集：`ok`、`error_code`、`error`、`results`（模板 `output_keys` 的值）、`dynamic_paths`、`terminated_by_budget`（字段表与截断行为进 design.md）。
- **真值表（契约，可机判）**：

| 情形 | 子引擎 `success` | `terminated_by_budget` | `error_code` | `ok` |
|---|---|---|---|---|
| 正常完成（含模型不再产图：`dynamic_paths=[]`） | true | false | `null` | true |
| `max_subgraph_depth` 耗尽（优雅收尾） | true | true | `BudgetExhausted` | **false** |
| `max_llm_calls` / `max_nodes` 耗尽 | false | false | `BudgetExhausted` | false |
| 生成图调未注册工具 | false | false | `ToolNotRegistered` | false |
| 其它子引擎失败（如 provider 错误） | false | false | 透传 `ErrorCode` 名 / `Unknown` | false |
| 无效 `context`（JSON 解析失败） | —（桥接层拦截） | false | `InvalidParams` | false |
| provider 不可用（含并行 worker TLS 缺失） | —（桥接层拦截） | false | `ProviderNotConfigured` | false |

- `ProviderNotConfigured` 为**桥接层自有字符串码**（共享 `ErrorCode` 枚举无此值；MUST NOT 为它新增枚举值 —— 如需进 P9 taxonomy 另走登记）。
- **provider 前置**：`tls_parent_provider == nullptr` 时 **fail-fast 返回错误**，**禁止**沿用 `loop/run` 的 mock fallback（假成功）。
- **允许改动面**：`pdk/loop_agent` 工具注册 + `lib/loop/meta_loop.agent.md` + 测试 + **core additive**：在 `ExecutionSession` / `TopoScheduler` 填充 `ExecutionResult.error_code`（预算耗尽 → `BudgetExhausted`；未注册工具 → `ToolNotRegistered`；其余保持 `nullopt`）+ **`node_executor.{h,cpp}`**：以 typed 异常（`ToolNotRegisteredError`）标识未注册工具、由 `ExecutionSession` catch 分类（**不做 message 字符串嗅探**）。**不**改 `agent_harness.cpp` / `tool_call_executor.h`。
- **返回 JSON 细节**（2026-12-19 修订，对齐实现）：成功路径**不输出** `error` 键（`ToolCoordinator` 见字符串 `error` 即把结果判为失败，`tool_coordinator.cpp:807-815`）；子引擎失败时 `error` = 子引擎 `result.message`，桥接前置拦截（`InvalidParams` / `ProviderNotConfigured`）与异常路径为桥接层错误信息。`results` 取模板 `output_keys` 的值（当前模板只有 `paths`），`dynamic_paths` 由 `paths` 归一化（string ⇒ 单元素数组）。

### D4 预算契约（per-invocation 上限，非总上限）

- 子引擎的 `/__meta__` `execution_budget` 是**单次调用（per-invocation）上限**；每次调用新建子引擎 ⇒ 预算每次重置；**总成本 = 模板 `max_llm_calls` × 每 turn 调用次数 × `max_turns`**。
- **不**接 harness 的 `llm_call_consumer` credit（与 `loop/run` / `loop/execute_plan` 同口径）。
- 父 `BudgetController` **只记账不拦截**（`record_llm_call` 只累加 CostTracker，不增 `llm_calls_used`、无前置拦截）；token 经父已装饰 provider 记入（`cost_tracking_decorator.cpp:42`）；USD 是按模型名的启发式估算（`generate_subgraph` 清空 `req.params.model` ⇒ 落默认价）；**父 `max_llm_calls` 不约束 meta-loop 内部调用**。
- **Q6（harness ↔ ExecutionSession 预算打通）不在本 ADR 解决** —— 本 ADR 不宣称 M2「不可逃逸」在跨层口径成立。

> **E2 迁移注记（2026-12-23，ADR-0096 D3/D4；不改本条决策语义）**：`loop-runtime-execution-scope-e2` 已落地 run 级单账本（`RunLedger`）+ 父子预算真值表 + 原子准入/结算（V3/V4 闭合）。因此“父 BudgetController 只记账不拦截 / 总成本无界”描述的是 **E2 前 as-built**；E2 后在 run scope 路径上由 RunLedger 统一准入/结算与投影，父子限额按 ADR-0096 D3 真值表裁决。本条 per-invocation 上限语义仍保留为子引擎局部约束（`/` 子限额），但不再是唯一权威。（**2027-01-01 限定**：「run scope 路径由 RunLedger 统一准入/结算」的已接面（限定维）= harness `llm_call` 的次数准入（`agent_harness.cpp:449`）与 token 维 submit/账本投影（`:620`）；**USD 维未入 RunLedger**（`TurnProviderAdapter` 链 `cost_usd` 恒 0 → `not_applicable` → `cost_micro_` 不增，真实 USD 只入本地 `CostTracker`；见 ADR-0096 D4 订正注）。子引擎 / `generate_subgraph` / `ProviderLLMTool` 未接 RunLedger 准入/结算；其中 `loop/meta_loop` 内层仍受模板 `/__meta__` per-invocation 局部预算约束，其余子引擎与内层直调按各自既有局部预算配置（`lib/loop/` 仅 `meta_loop.agent.md:4-8` 定义 `/__meta__ execution_budget`，其余模板无该 `max_llm_calls` 上限；`pdk_entry.cpp:571` 与 `loop_phases.h:59/:126` 直调不走 DSL_CALL 节点预算扣减），跨层 Q6 未闭合 —— 见 ADR-0096 D4 2027-01-01 现行口径订正与 `.rddf/reviews/adr-0096-d4-ruling.md`）

### D5 工具可见性（本期不转发宿主工具）

- 子引擎工具面 = **显式白名单**：仅 `calculate`（带 `input_schema` 注册）+ `llama-default`（LLM 工具）；**剔除**默认 mock 工具 `web_search` / `get_weather`、`session.*` 与 ReAct 辅助工具（`loop/decide_react` / `finish`）⇒ `available_tools` 注入只含白名单。
- **不**转发父 registry 的宿主工具（`fs/*`、`shell/*` 等）。宿主工具转发（谁授权 / 谁审批 / 审计与事件归属 / 防递归）属**另一个决策**（见 §六）：子引擎 `ApprovalHandler` 默认 auto-approve（`src/core/engine.cpp:109-113`）且无 bus ⇒ 在审批/审计边界定清前不开放转发。

### D6 已知限制（本期明确不做，可测断言锁死）

- **取消/超时**：`ToolFunc` 无 `stop_token`，`generate_subgraph` 直连 provider 用空 token（`node_executor.cpp:639`）；`max_duration_sec` 仅在 `finalize_execution`（`topo_scheduler.cpp:745`）与 YIELD 路径检查 ⇒ 不打断进行中的节点/调用。
- **并行 tool-call 批次**：`tls_parent_provider` 为 `thread_local`（宿主装配期调 `loop/set_parent_provider`，运行期不得替换裸指针）；并行 worker 线程上不可用 ⇒ 该路径 fail-fast 返回 `ProviderNotConfigured`（不得 mock 成功）。这是**已知可达性缺口**，列入 §六 后续项，非目标能力。**（E1 后：scope 命中时并行 worker 经 scope provider 成功；本条仅描述 legacy TLS 路径，取代关系见 ADR-0096 D2/D5）**
- **观测**：子引擎不注入 bus ⇒ 内层无 `tool.execution.*` / `dsl.*` 事件，仅返回 JSON 摘要（外层 `loop/meta_loop` 调用照常发 harness 工具事件）；`dsl.*` 事件面仍是 Q5 未决。
- **usage 口径**：两字段口径分裂 —— `HarnessRunResult` 的累加字段 `tokens_used` / `cost_usd` 不含 meta-loop token（harness 只累加自身 provider 响应，`agent_harness.cpp:543-544`），而父预算账本（CostTracker，§2.5 口径）含；这不是对 ADR-0090 §2.5 的偏离，但须写入文档并有断言。
  > **E2 迁移注记（2026-12-23，ADR-0096 D4；不改本条 as-built 记录）**：E2 引入单 run ledger + 多投影后，HarnessRunResult/ChatResult/CostTracker 投影从同一 RunLedger 读取（V4 已闭合，真实投影证据见 ADR-0096/`tests/test_chat_session_llm_scope.cpp`）；`test_meta_loop_bridge.cpp` 中 D4/usage 断言已按 E2 迁移（AC-E2-8，改写不删）。本段保留 E2 前口径分裂的历史描述，现行口径以 ADR-0096 D4 为准。（**2027-01-01 限定**：「V4 已闭合」的已证面（限定维）= harness 自身 `llm_call` 的 token 维投影等式 / 不双写 / 精度四态；D4 另三类调用面未覆盖（内层 token 未入账）；**USD 维未入 RunLedger**（`CostTracker` USD 非账本投影，见 ADR-0096 D4 订正注），见 `.rddf/reviews/adr-0096-d4-ruling.md`）

### D7 与 ADR-0090 §2.9 / M1–M8 的关系（逐条，不写「无冲突」）

| 既有条款 | 本决策下的状态 |
|---|---|
| ADR-0090 §2.1「turn = provider 响应次数（唯一定义）」 | **不修订**；沿用 §2.9-1 / M1 既有口径（只有 harness 直接驱动的 provider 响应计 turn；子引擎内响应不计） |
| §2.9-1「每 turn 复位」 | 本设计下实际是 **per-call reset**（每次调用新建子引擎，无跨调用状态残留） |
| §2.9-2 YIELD / `paused_at` | 子引擎 `Autonomous` ⇒ `paused_at` 不生效；桥接不得依赖它 |
| §2.9-3 DSL 不得决定「再来一轮」 | 模板为单次 `generate_subgraph`（无回边/自环）；生成图的再生成轮次在同一 turn 内 |
| M1 迭代不是 turn | 成立（工具调用在 turn 内；不产生 turn 事件） |
| M2 预算分层且不可逃逸 | **仅 per-invocation 成立**（2026-12-21 as-built；跨层 Q6 当时未解决，见 D4）→ **2026-12-23 E2 起现行口径**：harness 自身 `llm_call` 在 run scope 路径按 ADR-0096 D3 父子限额真值表 / 原子预留执行（父 run 限额按启用项生效，默认未启用时不构成跨层硬上限）；meta-loop 子引擎内层 `generate_subgraph` 调用尚未接入 RunLedger 准入，仍按子引擎 per-invocation 局部预算、跨层 Q6 未闭合（见 `:109` ③ 现行口径注）；scope 未命中与显式 legacy 兼容路径仍按原口径 |
| M3 命名空间隔离 / M4 终止可判 / M5 失败可恢复 | 沿用 `generate_subgraph` 既有行为，不变 |
| M6 可观测（缺 `dsl.*` 事件） | **不覆盖**（Q5 未决，见 D6） |
| M7 组合单向 / M8 注入口唯一 | 成立（turn → meta 单向；不改注入口） |

## 三、选项对比表

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. 新增工具 `loop/meta_loop`（pdk/loop_agent）**（选中） | ✅ 采纳 | 单显式入口、独立契约（可测可文档化）；与 `loop/run` 的 loop_type 枚举语义解耦；不改 harness 循环（符合 ADR-0090）；子引擎隔离复用既有模式 |
| B. `loop/run` 加 `loop_type=meta_loop` | ❌ 否决 | meta-loop 不是 agent-loop class；且继承 `loop/run` 的 mock fallback（`pdk_entry.cpp:737-750`）与既有 args 契约包袱 |
| C. 复用 `loop/execute_plan` | ❌ 否决 | 依赖模型自发在 plan 里写 `generate_subgraph` 节点 —— 不是契约，不可承诺不可测 |
| D. 不做桥（文档标 non-goal） | 🟡 仅作 fallback | 门槛最低，但维持 turn → meta 不可达、「零生产消费者」的空缺 |
| E. 让 harness 直接执行 DSL / 新循环持有者 | ❌ 否决 | 与 ADR-0090（turn loop 唯一持有者、DSL 单趟编排）冲突 |

## 四、后果 / 代价

- **正面**：turn → meta 首次有可运行、可测试、可文档化的生产路径；不新增循环持有者；改动面限定在 `pdk/loop_agent` 注册 + 一个 `lib/loop` 模板 + 测试 + `ExecutionResult.error_code` 的 additive 填充。
- **负面 / 代价**：生成图本期只能调白名单内置工具（宿主工具不可达 ⇒ 真实编码任务用不了，属阶段性边界）；无中途取消/超时打断；内层调用无事件/审计；harness 用量账本不含 meta-loop token；总成本按调用次数放大（Q6 未解决）。（**2026-12-31 architect 现行口径注**（行号 as-of `64089ff7`）：上列为 2026-12-21 as-built 记录；后续切片收口现状如下，均非解除全部已知限制 —— ①「无中途取消/超时打断」：scope 命中路径经 ADR-0096 E1 已支持协作式取消（配合 `stop_token` 的 provider，见 §五 V7；`max_duration_sec` 仍只在收尾/YIELD 检查）；②「内层调用无事件/审计」：子引擎内部已注入审计 sink（ADR-0097 D1/D3/V4，`apply_loop_subengine_contract`，`pdk/loop_agent/src/pdk_entry.cpp:825,275-300`），但父侧可读须由调用方显式传入 `ToolCallContext.subengine_audit_sink`，未注入时为调用期内部 sink、父侧不可读（`pdk_entry.cpp:275-277`；ADR-0097 V4），生产 harness 默认未注入该字段；内层 bus 事件（`tool.execution.*` 与 `dsl.*`）仍未接外层 bus，`dsl.*` 仍 Q5 未决；③「harness 用量账本 / 总成本跨层上限（Q6）」：RunLedger 单账本与父子预算机制已落地（ADR-0096 V3/V4 已闭合），但生产接线目前仅覆盖 harness 自身 `llm_call` 的准入/结算（`pdk/chat_session/src/agent_harness.cpp:449,620`），meta-loop 子引擎内层 `generate_subgraph` 调用尚未接入 RunLedger 预留/入账 ⇒ run scope 路径下 `tokens_used` 投影仍不含 meta-loop token（同本 ADR V2 与 `test_meta_loop_bridge.cpp:414-421`），meta-loop 用量仍只经 `CostTrackingDecorator` 累加父 `CostTracker` USD 成本；meta-loop 内层调用仍受 per-invocation `/__meta__` 局部预算约束，父 run 限额按启用项生效（默认关闭，`chat_session.cpp:936`），跨层 Q6 对 meta-loop 内层调用仍未闭合；scope 未命中 / 显式 legacy 兼容路径（ADR-0096 D5）仍按原口径。）
- **风险**：`tls_parent_provider` 生命周期（裸指针、thread_local：并行批次 fail、宿主替换 provider 即失效）；`exposure`/审批缝的实现耦合（ADR-0092 已登记过渡约束）；模板缺 `/__meta__` 预算即无限制（守卫测试锁死）；`context` 线型若不按 D1 声明会在 Strict 校验链被拒（V1 经 `CoordinatorBackend` 断言）。
- **回滚路径**：移除 `loop/meta_loop` 工具注册 + `lib/loop/meta_loop.agent.md` + 测试即可；`error_code` 填充是 additive，但 `ExecutionResult::is_retryable()` 是既有读者 —— `ToolNotRegistered` 会把「nullopt + success=false ⇒ true」翻成 `false`（`src/` 无生产消费者、仅测试），该语义翻转须在 change 的 design.md 登记（`BudgetExhausted` 两态同为 retryable=true，无翻转）。

## 五、Verification（可勾选验收判据）

- [x] V1（可达性，mock，`ctest -LE must_realllm`）：`enable_turn_loop` 开启后，harness 的 tool_call 调 `loop/meta_loop`（经 `CoordinatorBackend`，带非空 `context`）→ 子引擎注册 ≥1 张 `/dynamic/**` 图并执行其节点；`results` 出现在返回 JSON。
- [x] V2（turn / 事件零污染）：该 turn 只产生自己的 `harness.turn.*`；子引擎 provider 响应不计入 turn / `tokens_used`；父引擎 `get_session_cost()` / tokens 单次增长（防裸 provider 零记账）；已退役事件族精确 pattern `grep -rn "loop\.turn\|loop\.decision\|loop\.done\|loop\.error" src/ pdk/ examples/` 仍 0 命中（沿用 ADR-0090 V9 口径）。
- [x] V3（上下文隔离）：子引擎 `working` 层只来自两个显式通道（`user_input` = `prompt` 入参；`context` JSON 字符串，解析失败 → `InvalidParams`；缺必填变量给可诊断错误）；harness 会话历史/敏感键不出现在生成 prompt 与返回结果。
- [x] V4（失败可判，按 D3 真值表）：`BudgetExhausted`（深度耗尽 `ok=false, terminated_by_budget=true`；llm/node 耗尽 `ok=false`）/ `ToolNotRegistered` / `InvalidParams` / `ProviderNotConfigured` / `Unknown` 可区分；**无** mock fallback 假成功。
- [x] V5（预算生效）：模板 `/__meta__` 的 `max_llm_calls` / `max_nodes` / `max_subgraph_depth` 在桥接路径实际生效；守卫测试断言模板必含 `/__meta__` `execution_budget` 且子引擎注册 `llama-default`。
- [x] V6（无宿主工具转发 / 白名单）：生成 prompt 的 `available_tools` 不含 mock 工具（`web_search` / `get_weather`）、`session.*`、宿主工具；子引擎调宿主工具（如 `fs/read`）得 `ToolNotRegistered`。
- [x] V7（取消/超时/并行限制有断言锁死；E1 前 as-built → E1 后现行行为，迁移依据 E1 `loop-runtime-execution-scope-e1` 的 `openspec/changes/archive/2026-12-22-loop-runtime-execution-scope-e1/design.md` §6）：legacy 直调（无 scope）不打断进行中的 provider 调用；scope 命中且 provider 配合 `stop_token` 时可取消；`max_duration_sec` 仅在收尾/YIELD 检查（不变）；无 scope **且无 TLS provider** 时并行 worker 线程 provider 缺失仍 `ProviderNotConfigured` fail-fast，scope 命中时并行 worker 经 scope provider 成功。**断言锚点**（`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`）：旧断言原样保留于 `:769` SECTION『no TLS provider and no run scope -> ProviderNotConfigured (V7)』与 `:826` SECTION『legacy direct call: no scope token -> an in-flight provider call is not interrupted (V7)』；新断言为 `:789`（scope 命中并行成功）与 `:857`（scope 命中可取消）。
- [x] V8（文档同步）：`meta-loop-architecture-2026-12.md` §四.1 / §八 / Q6；`test_generate_subgraph_pdk_chat.cpp:255-259` 注释；`pdk/loop_agent/pdk_manifest.json` + README；`examples/pdk_chat_demo/config.json`（工具暴露/激活）；`docs/active-status.md`。

## 六、关联、前置与后续

- **前置**：无（运行时已就绪）。**关联**：ADR-0090（沿用 §2.9-1 口径，不修订）、ADR-0091、ADR-0092、`openspec/specs/generate-subgraph-runtime/spec.md`。
- **后续（独立决策，不在本 ADR）**：
  1. `Q6` harness ↔ ExecutionSession 预算打通（跨层上限 / per-turn 汇总）；
  2. `Q5` `dsl.*` 事件面（ADR-0068 登记流程）；
  3. 宿主工具转发 + 审批/审计盲区 + 防递归（另立 ADR）；
  4. 取消/超时贯通（`ToolCallContext` / `stop_token` 进 `generate_subgraph`）—— ✅ E1 已部分落地（见 §五 V7）；
  5. provider 传播贯通：并行 worker 线程（`ToolCallContext` / 装配期 provider 回退）—— 本期 fail-fast；✅ E1 已部分落地（见 §五 V7；scope 命中路径已通，legacy TLS 路径仍 fail-fast）；
  6. ~~`meta-loop-harness-bridge` improvement 立项~~ ✅ 已立项（2026-12-19，`.rddf/improvements/meta-loop-harness-bridge.md`，AC-1..AC-8；openspec change 未建）；
  7. `ToolCoordinator` 对工具 raw 结果的信封化会丢弃结构化 `error_code`（`tool_coordinator.cpp:807-815`：见字符串 `error` 或 `success=false` 即归 `Unknown`）⇒ 经 harness/`CoordinatorBackend` 消费时桥接的 `ToolNotRegistered` / `BudgetExhausted` 只剩 message 文本。属跨模块既有模式（`loop/run` 同款），登记为债务、另案裁决。
