# ADR-0096: run 级执行作用域是 provider、取消、预算与用量归属的跨层权威

**日期**: 2026-12-21
**状态**: ✅ Approved（2026-12-21 作者批准（用户裁决）；oracle + critic 审稿及对齐核对见 `.rddf/reviews/loop-decision-package-2026-12-21.md`）
**作者**: HydraForge Solo Dev（build agent 代拟）
**父决策**: [ADR-0090](adr-0090-turn-loop-ownership-cpp-harness.md)（turn loop 归 harness）、[ADR-0091](adr-0091-native-tool-calling-protocol.md)（能力位/协议）、[ADR-0094](adr-0094-meta-loop-harness-bridge.md)（meta 桥接；2026-12-21 as-built 签批）
**与 ADR-0094 的关系**: 本文与 ADR-0094 均已于 2026-12-21 签批，ADR-0094 D4（per-invocation 预算上限）/D6（并行 TLS、取消）/V7 的已知限制断言由本文 D1/D3/D4/D5 取代；实施 change 须同步改写 ADR-0094 对应条款与旧测试断言（不直接删除回归覆盖）
**关联文档**: [loop-architecture-2026-12.md](../architecture/loop-architecture-2026-12.md)、[loop-cleanup-plan-2026-12.md](../architecture/loop-cleanup-plan-2026-12.md) `L-C4`/`L-C5`/`L-C9`、[loop-contracts-observability-2026-12.md](../architecture/loop-contracts-observability-2026-12.md) `L-I1`
**关联 change**: ⏳ tracking: pending（E1/E1.5/E2 已归档；V1/V2/V3/V4/V5/V6 已闭合（V4 覆盖限定见 V4 行 2027-01-01 注）；无未勾 V 项（V4 覆盖限定与 D4 跨面实现缺口另案跟踪））｜`loop-runtime-execution-scope-e1`（E1 change ✅ 已归档 2026-12-22，commit `e34a5c9a` / 主线 `533bf94f`；归档 `openspec/changes/archive/2026-12-22-loop-runtime-execution-scope-e1/`；对 V1/V2/V5/V6 为**部分覆盖** —— 该「已归档」是 change 的归档状态，**非本文 tracking 状态**）｜`loop-runtime-execution-scope-e1-5`（E1.5 change ✅ 已归档 2026-12-23，commit `3a72e3ad` / 主线 `00f55fcd` + 收口 `a454701b`；归档 `openspec/changes/archive/2026-12-23-loop-runtime-execution-scope-e1-5/`；闭合 V1 残留子项 + V2 部分（外部 token 侧）+ V5-b 回滚演练）｜`loop-runtime-execution-scope-e2`（E2 change ✅ 已归档 2026-12-23；归档 `openspec/changes/archive/2026-12-23-loop-runtime-execution-scope-e2/`；V3/V4/V5/V6 已闭合（V4 真实投影证据见 `tests/test_chat_session_llm_scope.cpp`；V6-d ADR-0094 D4/D6/usage 同步已落盘）；验收报告 `.rddf/reviews/loop-runtime-execution-scope-e2-verify.md`）
**AC 映射**: V1 ↔ AC-E1-1 + AC-E15-1（a–e 五子项：同 turn 并行 `loop/meta_loop`+`calculate` / 同 session 串行 `chat()` 切换 / 嵌套 `loop/run`→`loop/execute_plan` / TLS 命中行白名单（现行实现编码 = 符号锚点，2026-12-31；证据 `.rddf/reviews/e1-5-tls-whitelist-symbol-anchor-verify.md`；原行号白名单属 E1.5 归档记录，append-only 不改写） / provider 切换+析构无悬垂；另交叉引用 E1 报告 AC-12（AC-E1-2 名下：在途 run 延后释放/无 UAF）；判别力 AC-E15-3 M3）｜V2 ↔ AC-E1-2 + AC-E15-2（a–c：外部 token→工具 / DSL fork 分支 `tool_call` 取消 / 并行批次在途 provider 取消）+ AC-E15-4（零残留 + `ProviderNotConfigured` 原文；判别力 AC-E15-3 M1/M2）（**部分**：`ChatSession::request_stop()` → fork/并行 worker 与 `dsl_call` 证据空位，故 V2 不勾；见「残留子项归属」行）｜V3 ↔ AC-E2-1/2/3（预算真值表+两阶段准入结算+边界表驱动；证据 `.rddf/reviews/loop-runtime-execution-scope-e2-verify.md`、verdict AC-1..3）｜V4 ↔ AC-E2-4/5/6/7（单账本等式+不双写负向断言+重复投递不二次扣费+四态精度；真实投影证据：`tests/test_chat_session_llm_scope.cpp`（HarnessRunResult+RunLedger 真实投影逐维度==U_d、commit_count==1；ChatSession 路径 ChatResult 投影 + BudgetController 不双写 + projected_tokens_consumed 回退语义 + 事件 tokens 一致性）+ `tests/test_run_ledger_single_ledger.cpp`（账本等式/幂等）+ `tests/test_run_ledger_precision.cpp`（四态）（V4 覆盖限定见 V4 行 2027-01-01 注））｜V5 ↔ AC-E1-3 + AC-E15-5 + AC-E2-5（V5-b 回滚切换演练已覆盖；V5-c 不双写负向断言由 E2+真实投影证据闭合）｜V6 ↔ AC-E1-4 + AC-E1-5 + AC-E15-7（构建验证）+ AC-E15-6 + AC-E2-8/9/10（V6-c ABI 判定证据：`.rddf/reviews/loop-runtime-execution-scope-e2-abi.md`；V6-d：ADR-0094 D4/D6/usage 语义已同步 + 测试断言已迁移）｜AC-E1-6（否定式判据，(h) 不删旧断言）↔ V6「保留回归覆盖」子句（证据 = E1 验收报告 AC-25）｜AC-E1-7(a)（ADR 指针回填）↔ 回填（architect 侧，2026-12-22）｜AC-E15-8（ADR 回填）↔ 回填（architect 侧，2026-12-23）｜AC-E2-11（E2 治理回填）↔ 本次回填（architect 侧，2026-12-23；oracle REJECT 后已撤回过度勾选）
**Gate 1 口径（2026-12-22 回填；2026-12-23 更新）**：objective §9.2 Gate 1 的判据 = 「E1 change AC 逐条通过」（26/26，`.rddf/reviews/loop-runtime-execution-scope-e1-verify.md`），**不等于**「ADR-0096 V1/V2/V5/V6 原文整条闭合」——当时 V1/V2/V5/V6 仍有未覆盖子项（见 Verification 章各条括注），故 Gate 1 为**条件性通过**（E1 已就位 run scope / provider resolver 载体），E2 可立项，但须同时承接下方「残留子项归属」行。**2026-12-23 E1.5 归档后**：V1 已闭合（`.rddf/reviews/loop-runtime-execution-scope-e1-5-verify.md` 报告 8/8 pass，其中 V1 相关证据 = AC-1 + 判别力 AC-3-M3；另有 E1 报告 AC-1..AC-7 + AC-12）；V2 部分已证（`ChatSession::request_stop()` → fork/并行 worker 与 `dsl_call` 证据空位）；在 V1/V2/V5/V6 中剩余未闭合项 = V2 上述空位 + V5-c + V6-c/V6-d（归 E2/另立补证）。**2026-12-23 E2 归档后（含回填复审）**：E2 代码/测试 AC 已通过（`.rddf/reviews/loop-runtime-execution-scope-e2-verify.md`，verdict 11/11 pass；ABI 见 `.rddf/reviews/loop-runtime-execution-scope-e2-abi.md`），**V3/V4/V5/V6 已闭合**（V4 真实投影证据：`tests/test_chat_session_llm_scope.cpp`；V5-c 不双写负向断言同源证据；V6-d ADR-0094 D4/D6/usage 同步 + 测试迁移；oracle/critic 复审见 `.rddf/reviews/adr-0096-e2-backfill-review.md`）。**Gate 2 满足**（判据 = E2 验收通过且 ADR-0096 V3/V4 均可追溯闭合；V4 闭合面 = harness 自身 `llm_call` 的次数准入与 token 维投影等式（USD 维未入账本），见 V4 行 2027-01-01 限定）。V2 已补证闭合。E3（`loop-subengine-policy-audit`，ADR-0097 V1–V6）可立项（V2 已闭合）。
**残留子项归属（E2 已归档，2026-12-23 更新）**：V1 已由 E1 + E1.5 闭合；V2 由 E1/E1.5/2026-12-23 补证闭合（request_stop() 并行 tool worker + fork_join 分支 tool_call 端到端 + dsl_call 取消明确证据）；V5-b 由 E1.5 闭合；V3/V4/V5/V6 由 E2 闭合（V4 真实投影证据 `tests/test_chat_session_llm_scope.cpp`；V5-c 不双写负向断言；V6-c ABI `.rddf/reviews/loop-runtime-execution-scope-e2-abi.md`；V6-d ADR-0094 D4/D6/usage 语义同步已落盘）。V1–V6 `[x]` 勾选均保留（其中 V4 为按 2027-01-01 作者裁决保留的历史勾选，非全 D4 判据已证）；D4 `:59` 跨面实现缺口仍属 D4 未达标项，另案跟踪（见 `.rddf/reviews/adr-0096-d4-ruling.md`）。归属见 v1.1 amendment §D3.2 原子归属矩阵（该矩阵为 2026-12-22 原始归属，**其 E2 列未同步 E1.5 闭合**：V2-c 外部 token→工具、V2-e 并行批次、V5-b 回滚演练已由 E1.5 提前闭合；闭合状态以本文头部与 Verification 括注为准）。
**审稿记录**: [.rddf/reviews/loop-decision-package-2026-12-21.md](../../.rddf/reviews/loop-decision-package-2026-12-21.md)
**修订记录**: [ADR-0096 v1.1 amendment](adr-0096-v1-1-amendment-verification-testability.md)（2026-12-22 ✅ Approved，作者批准 + 显式覆盖 24h cooling-off）——V1/V2/V6 条目文本与头部「残留子项归属」行逐字替换 + §Verification 后新增 future tracker（FT-1/FT-2）；审稿见 [.rddf/reviews/adr-0096-v1-1-amendment.md](../../.rddf/reviews/adr-0096-v1-1-amendment.md) ＋ 2027-01-01 D4/V4 现行口径订正（不改决策句、不改勾选；裁决记录 [.rddf/reviews/adr-0096-d4-ruling.md](../../.rddf/reviews/adr-0096-d4-ruling.md)）

---

## 背景与问题

- harness 持 `ITurnProvider`（L3 契约），meta-loop/子引擎需要 `ILLMProvider`（L1）；`ChatSession::set_llm_provider()` 会把 L1 适配为 L3 但**不保留可供子引擎解析的 L1 句柄**。`set_provider(ITurnProvider)` 时 harness 可用但没有 L1 视图。现有 `ToolCallContext` 也没有 provider/budget/stop_token。
- provider 传播当前依赖 `pdk/loop_agent` 的 `thread_local tls_parent_provider`；harness 并行 tool call 的 worker 线程拿不到它 ⇒ `loop/meta_loop` 返回 `ProviderNotConfigured`（ADR-0094 D6 已登记，属已知缺口）。
- 取消域断裂：`ChatSession::request_stop()` 停止 registry 的 `stop_source`，harness 实际用 `current_token_`；`current_token_` 只在外部 token 可停止时赋值，从未链接 `source->get_token()`（`L-C9`）。
- 预算分层未打通（Q6）：harness 侧 `llm_call_consumer_` 只覆盖直连 provider；子引擎 `/__meta__` 预算 per-invocation 重置、父 `BudgetController` 只记账不拦截；`HarnessRunResult.tokens_used/cost_usd` 只算 harness 自身 provider 响应。且当前存在 harness usage、父 CostTracker、工具链聚合 ToolUsage 等多个用量来源，**若相加会产生双计**。
- 需要裁决的是：**run 级执行作用域是 provider、取消、预算与用量归属的唯一跨层权威**。具体字段命名/类型布局留给 OpenSpec design，不在本 ADR 写死 `ExecutionContext` 完整结构。

## 决策

### D1 — 根 run scope 与取消域

- 每次 `chat()` 创建一个根 run scope；外部传入的 `stop_token` 与内部 `stop_source` 链接到**同一取消域**，`request_stop()`/`dispose()` 均能触发。`L-C9` 可由独立小修先行落地；若已先行修复，本文仅约束其取消域语义与 E1 切片的重建/回归验收，不要求重复实现另一套链接逻辑。
- 子调用（工具、子引擎、生成图节点、并行分支）继承同一取消域；父 scope 的生命周期必须长于所有已 join 的子调用；退出/取消时释放对应注册项。
- `std::stop_token` 是**协作取消**：不承诺强杀不配合的 provider。硬隔离超时另走进程隔离方案，不在本 ADR 虚称硬实时截断（ADR-0094 已签批；其 D6 对应限制断言由本条取代）。

### D2 — provider 模型：显式 resolver/bundle，区分 L3/L1

- 执行作用域内以显式 **provider resolver/bundle** 提供能力，明确区分 L3 `ITurnProvider` 与 L1 `ILLMProvider`；工具/子引擎不依赖 thread_local 全局指针。
- `set_llm_provider()` 可同时满足两者（保留 L1 句柄或可解析来源，且经 `CostTrackingDecorator` 记账）；只 `set_provider(ITurnProvider)` 时：harness 可用，但 meta-loop 必须明确返回 `ProviderNotConfigured`，**本轮不增加反向 L3→L1 适配器**。
- 并行 tool-call 批次、嵌套子引擎、不同 run 不同 provider 之间不得串 provider；provider 生命周期由宿主/执行作用域明确持有。
- 实现切片归属：`L-C4` = E1 的 provider 垂直切片；禁止先做临时 provider context、再在 `L-I1` 重建一套。

### D3 — 预算层级与超额语义

- 保留既有控制流语义：`max_turns` 用尽**不是错误**（ADR-0090 §2.10）；`max_subgraph_depth` 耗尽 = 优雅收尾（`terminated_by_budget`）；`max_llm_calls`/`max_nodes` 耗尽 = 既有局部失败语义。
- **父子限额共存真值表**（必须写入 OpenSpec design 并有表驱动测试）：
  - 父 run 限额（`max_turns/max_llm_calls/max_nodes/max_duration_sec/max_cost_usd`，按启用项）与子 `/__meta__` 限额同时存在时的扣减顺序、取 min/预留方式、谁先耗尽；
  - 返回中区分 `constraint_scope`（run/turn/subengine/...）与 `constraint_kind`，并区分局部优雅收尾 vs 全局失败；
  - 每次子调用从父预算 reservation/扣减，子引擎新建**不重置**总预算；并发分支共享剩余预算需原子 reservation，无重复扣费。
- `remaining_budget` 在生成 prompt 中只是**快照**，不能作为并发扣减权威。
- **优先级裁决（2026-12-21 作者批准）**：父 run 限额为全局硬上限并优先判定/归因；子 `/__meta__` 限额为 per-invocation 上限，仅在父仍有余额时应用子语义。
  - 有效额度 = `min(父 run 剩余, 子调用剩余)`；并发/重试从同一 run ledger 原子预留，禁止各自扣减后汇总；
  - 父 run 限额不足以本次预留 ⇒ 全局失败（`constraint_scope=run`），不按子引擎优雅收尾；
  - 仅父有余额且子限额先到 ⇒ `max_subgraph_depth` 优雅收尾（`terminated_by_budget`）、`max_llm_calls`/`max_nodes` 局部硬失败；
  - 同时触顶 / 同一请求同时跨过两边 ⇒ 归因 `constraint_scope=run`，`constraint_kind` 记主耗尽项，可附 `constraint_also=subengine:<kind>`；全局失败优先于优雅收尾；
  - `max_turns` 用尽仍不是错误（仅影响 `stop_reason`）；取消/失败后释放未消费预留。
- 零/负/超大预算、恰好等于/超 1、重试、取消后释放等边界必须在实施 change 中定义并测试。

### D4 — 用量：单账本、多投影

- 每次真实 provider 响应只记一次；harness、子引擎、`generate_subgraph`、ProviderLLMTool 都写入同一 **run ledger**。
  > **2027-01-01 现行口径订正（不改本决策句；非 amendment）**：**本 bullet（`:59`）的已签批决策规范不变；本注记只记录 as-built 接线现状，不把未接面豁免出 D4 规范。**
  > **已接面（限定维）= harness `llm_call` 的次数准入（`admit("llm_call")`）与 token 维 `submit`/账本投影**（`pdk/chat_session/src/agent_harness.cpp:449` `admit("llm_call")` / `:620` `submit(...)` / `:621-626` 投影；as-of `51caccbc`）。**USD 维未入 RunLedger**：`set_llm_provider`（L1→`TurnProviderAdapter`）链 `TurnUsage.cost_usd` 恒 0（`src/common/llm/turn_provider_adapter.cpp:104`）→ 账本 `cost_usd=not_applicable`（`agent_harness.cpp:237-243`）→ `cost_micro_` 不增（`src/common/runtime/run_ledger.cpp:180-183`），故 `max_cost_usd` 准入（`run_ledger.cpp:89-90`）在该链不因累计花费命中，`HarnessRunResult/ChatResult.cost_usd` 投影为 `0.0`（`agent_harness.cpp:627-630`）；真实 USD 只入本地 `CostTracker.total_cost_usd`（`src/modules/budget/budget_controller.cpp:109-111,134-137`，供 `get_session_cost`/`budget.checked`/`budget.used` 读取），不是账本投影。**未接面** = 子引擎（`pdk/loop_agent` 对 `run_ledger`/`RunLedger`/`admit(`/`submit(` 引用 0；`pdk/loop_agent/src/pdk_entry.cpp:571`、`include/agenticdsl/pdk/agent_loops/loop_phases.h:59`/`:126` 同判未接）/ `generate_subgraph`（`src/modules/executor/node_executor.cpp:682`，同文件 ledger 引用 0）/ `ProviderLLMTool`（`pdk_entry.cpp:127` 非流式 + 流式 `:78`〔`pdk_entry.cpp:71-119`，`:118` `tokens_generated=0`〕均未接）；`SubengineBudget` 生产调用方 0；`ToolCallContext.run_ledger` 仅透传（`include/agenticdsl/tools/tool_call_executor.h:221`/`:403`/`:435`/`:634`/`:653`，消费 0）；`RunLedger::release`（`src/common/runtime/run_ledger.h:90`）生产调用方 0（harness `agent_harness.cpp:560-568` `ExtensionDenied` 早退未 `release` 未 `submit`）。未接面接线归另案实现切片（候选名 `run-ledger-subengine-wiring`，**待 planner 立项**）。（**2027-01-02 已立项指针回填**：`run-ledger-subengine-wiring` → `openspec/changes/archive/2027-01-02-run-ledger-subengine-wiring/`（commit `09dd2f99`；`test_meta_loop_bridge` 迁移 `tokens_used 21` / `entry_count==3`，见 `.rddf/reviews/run-ledger-subengine-wiring-verify.md`；D4 :59 跨面非 harness token 维接线已落地；V4 覆盖限定仍按 2027-01-01 ruling 保留）。）
  > **`:59` 名单四类非穷尽**：不并入本次 `:59` 名单条文文字的 provider 调用点（**「不纳入本条名单」≠ 免记账/免预算或豁免后续对账裁决**）= `src/core/context_compactor.cpp:104`、`src/modules/cognitive/gepa_loop.cpp:123`、`src/modules/cognitive/simple_orchestrator.cpp:127`、`src/modules/skill_interpreter/skill_interpreter.cpp:862`；`pdk/chat_session/src/chat_session.cpp:2087`（现行 `Impl::maybe_compact` 摘要，定义 `:2023`；`:860` 与 `:963` overflow 调用，后者在 `run_ledger` 挂载窗口 `:939-984` 内）与 `:2256`（现行 `switch_branch_with_summary`，`:2227`）**均非 legacy DSL 路径**；`src/common/tools/registry.cpp:352`/`:363`/`:397` 是 `ILLMTool` 包装入口（`ProviderLLMTool` 即经此被 `node_executor.cpp:209`/`:319`/`:406` 调用）且触发 `cost_callback_`（`registry.cpp:353-370,405-407` → `engine.cpp:128-131` `record_llm_call`），与 `ProviderLLMTool` 属**同一物理调用的包装/记账链而非独立响应面**，接线与 Q4 须一并做防双写/去重对拍；其余全局 `generate_stream(` 调用面本轮未核查。D3 `:47`/`:50`、D5 适用范围 bullet 为同源面（范围/规范声明）—— 引用不裁决、范围声明 ≠ 已接。
  > **代价（如实承认，另案小切片）**：当 `run_ledger` 已挂载 + 内层 provider 经 `CostTrackingDecorator` 绑同一父 `BudgetController` + 内层未 `submit` **三条件同时成立**时（对「挂载窗口内任何未经账本 submit 的 `CostTrackingDecorator` 调用方」成立，不限于子引擎；harness `overflow` 压缩摘要 `chat_session.cpp:963→:2087` 亦属潜在触发路径），`record_llm_call` 的 token 本地累加被跳过（`budget_controller.cpp:104-106`）而 `total_cost_usd` 仍累加（`:109-111`）⇒ 内层 token 从所有 token 投影消失（无装饰器链路时内层 token 与本地装饰器 USD 均未入父账本，为「未入父账本」档）；归另案小切片。证据与复跑命令见 `.rddf/reviews/adr-0096-d4-wiring-gap-audit.md`（as-of `51caccbc`）与 `.rddf/reviews/adr-0096-d4-ruling.md`。
- `HarnessRunResult`、`ChatResult`、`CostTracker` 兼容视图、事件、ToolUsage 聚合都是该账本的**投影**，不是独立相加的输入；**禁止**把 harness usage + CostTracker + ToolUsage + 事件用量相加。
- 工具链再次携带 usage 时只作为聚合视图，不得向根账本重复收费。
- provider 不返回 usage 或只能估算时，逐项标记 `estimated` / unavailable，不能用 0 或默认价格伪装精确值。

### D5 — 范围、兼容与回滚

- 适用范围：harness turn loop、`loop/meta_loop`、`loop/run`/`loop/execute_plan` 等子引擎调用，以及 `generate_subgraph` 内部 provider 调用；显式 legacy 兼容路径（`enable_turn_loop=false`）在过渡期可保持原契约，不新增能力，也不作为新语义依据。
- 兼容策略：以 additive context/adapter 保留旧签名；`set_llm_provider`/`set_provider` 行为按 D2 对齐；旧 per-invocation 独立预算模式可保留为显式兼容选项。
- 回滚：可退回“显式 provider + per-invocation 独立预算”，但**不得退回 TLS 权威路径**；不长期双写两个权威账本。
- 与 ADR-0094 的关系：两者均已签批；实施 change 必须显式列出对 ADR-0094 D4（per-invocation 上限）/D6（并行 TLS、取消）/V7 已知限制断言的迁移，**不得直接删除旧测试断言**；旧测试按新契约改写并保留回归覆盖。

## 选项对比

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. run 级执行作用域权威 + 显式 provider resolver + 同一取消域 + 单账本多投影** | ✅ 采纳 | 解决跨层预算/取消/provider/用量分裂；一条权威路径可验收、可回滚 |
| B. 保留 TLS + 每 worker 补 provider / 强制串行 meta | ❌ 否决 | 隐藏生命周期与重入问题，把并发缺陷转成性能缺陷 |
| C. 把 `ILLMProvider*` 临时塞入 `ToolCallContext`（无 resolver/双接口） | ❌ 否决 | 忽略 `ITurnProvider`/`ILLMProvider` 双接口与生命周期；会诱发第二次临时上下文设计 |
| D. 多个账本相加（HarnessRunResult + CostTracker + ToolUsage + 事件） | ❌ 否决 | 同一 provider 调用会被重复计数，审计/预算不可信 |
| E. 本轮直接做硬实时取消/强杀 provider | ❌ 否决 | `stop_token` 是协作式；强隔离需进程隔离方案，超出本轮 |
| F. 只做 per-invocation 预算上限（现状维持） | ❌ 否决 | run 总成本无界（`max_turns × per-invocation`），不满足可控性 |

## 后果 / 代价

**正面**
- provider/取消/预算/用量有单一跨层权威；并行 tool call 的 meta-loop 可用且可审计；
- 预算与账本可验证（单账本等式），并发/重入/取消有明确契约与测试；
- 为后续 ADR-0097 子引擎安全与可观测性提供上下文基础。

**负面 / 风险**
- 改造成本跨 `pdk/chat_session`、`pdk/loop_agent`、`src/modules/scheduler`、`src/core/types`；需要 additive 兼容与多个垂直切片；
- 强制 fail-fast 与取消修复会改变默认路径行为（与 ADR-0095 联动排期）；
- 协作取消无法强杀不配合的 provider；硬超时是用户可能需要另行立项的限制；
- 父子预算真值表若不完整会导致并发竞争/超额，必须以表驱动测试锁死。

**回滚**
- 回到显式 provider + per-invocation 独立预算（旧契约）而不回到 TLS；旧调用签名保留兼容层；
- 不双写两个长期权威账本；回滚期间以旧账本为唯一读源并明确迁移窗口。

## Verification（可勾选验收判据）

- [x] **V1 provider 矩阵**（E1 + E1.5 已证 ⇒ `.rddf/reviews/loop-runtime-execution-scope-e1-verify.md` AC-1..AC-7（AC-E1-1）+ AC-12（AC-E1-2：在途 run 延后释放/无 UAF；`src/common/llm/run_scope_provider.h:18-28,45` 非拥有视图）+ `.rddf/reviews/loop-runtime-execution-scope-e1-5-verify.md` AC-1（AC-E15-1 a–e：同 turn 并行 `loop/meta_loop`+`calculate` / 同 session 串行 `chat()` 切换（test_meta_loop_bridge.cpp:1413-1445）/ 嵌套 `loop/run`→`loop/execute_plan` / TLS 命中行白名单（现行实现编码 = 符号锚点，2026-12-31；5 符号 + occurrence 上界 1/1/4/2/2，见 `.rddf/reviews/e1-5-tls-whitelist-symbol-anchor-verify.md`；不重写已归档 E1.5 记录） / provider 切换+析构无悬垂（:1695-1705））；判别力 AC-E15-3 M3）：`set_llm_provider()` 同时满足 L3/L1；仅 `set_provider(ITurnProvider)` 时 harness 可用、meta-loop 返回 `ProviderNotConfigured`；同 turn 并行 `loop/meta_loop` + `calculate` 均成功；不同 session 的 run、以及同一 session 内**串行**的前后 `chat()` run 不串 provider；嵌套子引擎（至少覆盖 `loop/run` → `loop/execute_plan`）不串 provider；harness/chat 路径无 TLS 权威（legacy TLS 仅作显式 fallback）；provider 由宿主持有并存活至所有引用它的 run join，resolver / `RunScopeProvider` 仅为非拥有视图；以 provider 切换与析构顺序测试证明新旧 run 不互串 provider，且正常析构路径无悬垂。同一 session 并发 `chat()` 仍是**未支持**路径，不得据本项宣称合规；开放前须另立 change 并补并发 run 隔离判据。
- [x] **V2 取消（含 `L-C9`）**（E1 + E1.5 + 2026-12-23 补证 ⇒ E1 报告 AC-8..AC-13（AC-E1-2：external token / `request_stop()` × provider 中, `generate_subgraph` 生成中；`request_stop()` → 工具中；`dispose()`/零残留；不配合 provider 边界）+ E1.5 AC-E15-2 a–c（外部 token→工具 / DSL fork 分支 `tool_call`(loop/process_task) 取消 / 并行批次在途 provider；AC-E15-4 零残留 + `ProviderNotConfigured` 原文）+ `tests/test_chat_session_llm_scope.cpp`「request_stop() cancels parallel in-flight tool workers (V2 residual)」+ `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`「ChatSession::request_stop() cancels fork_join branch tool_call (V2 residual)」+ dsl_call 取消明确证据 `tests/test_dsl_call_realtime_streaming.cpp`「dsl_call surfaces cancellation as Cancelled, not normal EOF」）：外部 token 与 `request_stop()` 分别覆盖 provider 中、工具中、`generate_subgraph` 生成中、DSL fork 分支中的 `tool_call` / `dsl_call`（含 `loop/process_task` 内 provider 调用）以及并行 tool worker 批次中；`dispose()` 生效；不配合 provider 的边界有测试与文档；取消后无残留注册项。
- [x] **V3 预算真值表**（E2 ✅ 已闭合 2026-12-23 ⇒ `.rddf/reviews/loop-runtime-execution-scope-e2-verify.md` AC-E2-1/2/3 pass，verdict 11/11；design.md §4 规范真值表 T1-T16；`tests/test_run_ledger_truth_table.cpp`）：父子限额共存、扣减顺序/取 min/预留、`constraint_scope`/`constraint_kind`、局部优雅收尾 vs 全局失败、**同时触顶归因父 run**、`constraint_also`、`max_turns` 非错误；零/负/超大、恰好等于/超 1、重试、取消后释放、并发分支竞争均有表驱动测试；深度耗尽优雅收尾、llm/node 耗尽局部失败保持。
- [x] **V4 单账本**（**2027-01-01 覆盖限定**：本限定仅说明既有勾选证据的覆盖面，不改 V4 判据原句含义。已证面（限定维）= harness 自身 `llm_call` 的 **token 维**投影等式 / 不双写 / 精度四态（证据 `tests/test_chat_session_llm_scope.cpp`「AC-E2-4/V4 real projections」等）；**未覆盖** 子引擎 / `generate_subgraph` / `ProviderLLMTool` 面。`sum(provider_usage)` 按 run 内全部 provider 独立响应计量时，含未接内层调用的混合 run 在 as-built 下等式不成立（如 `test_meta_loop_bridge.cpp:417-424` 内层 7 token 未入投影，`tokens_used` 为 14）。保持 `[x]` 系用户 2027-01-01 裁决保留 E2 历史勾选并另案跟踪缺口，**不得引作『V4 原文判据对全 D4 已验证通过』**；USD 维未入账本见 D4 `:59` 订正注。勾选 `[x]` 不动；限定见 `.rddf/reviews/adr-0096-d4-ruling.md`。附：本句引 `chat_session.cpp:1192-1198` 为 E2 期 as-of 行号，现位 `:1204-1208`，不改写）（E2 ✅ 已闭合，含真实投影证据 ⇒ `.rddf/reviews/loop-runtime-execution-scope-e2-verify.md` AC-E2-4/5/6/7；`tests/test_chat_session_llm_scope.cpp`「AC-E2-4/V4 real projections」：真实 `AgentHarness::run`+真实 `RunLedger`，独立 U_d（provider 记录）== ledger entry/total == `HarnessRunResult` 投影（input/output/tokens/cost）逐维度一致、commit_count==1、不双写；同 case 挂账本窗口内 `BudgetController::projected_tokens_consumed()==18`（真实投影）且本地计数器==0，detach 后回退 0；同文件 wiring case：真实 `ChatSession` 路径 `ChatResult` 投影 + `BudgetController` 本地计数不双写 + detach 后投影回退语义。ToolUsage 为工具链聚合（`node_executor.cpp` 明示“不进 run 账本/不得与账本读数相加”），非 provider-usage 账本投影；事件 tokens 由 `chat_session.cpp:1192-1198` 直接携带 `result.total_tokens`（代码路径证据）。账本等式/幂等/四态见 `tests/test_run_ledger_single_ledger.cpp`、`tests/test_run_ledger_precision.cpp`）：`sum(provider_usage) == run_ledger == HarnessRunResult/ChatResult`（同一账本投影）；工具再次携带 usage 不双计；缺 usage/估算有 `estimated`/不可用标记。
- [x] **V5 兼容/回滚**（E1 + E1.5 + E2 已证 ⇒ E1 报告 AC-14..AC-18（AC-E1-3）+ E1.5 报告 AC-5（AC-E15-5）+ E2 AC-E2-5/AC-E2-4 真实投影不双写证据 `tests/test_chat_session_llm_scope.cpp`；ADR-0094 D4/D6/usage 语义已同步）⇒ `.rddf/reviews/adr-0096-e2-backfill-review.md`：旧签名与 per-invocation 预算模式可用；TLS 不再作为权威路径；回滚步骤演练通过；不双写权威账本。
- [x] **V6 构建与依赖**（E1 + E1.5 + E2 已证）⇒ E1 报告 AC-19..AC-24 + E1.5 报告 AC-7 + E2 报告 AC-E2-8/9/10：V6-c ABI 判定 `.rddf/reviews/loop-runtime-execution-scope-e2-abi.md`（基线 `2851bed2`，ABI breaking/source-compatible）；V6-d ADR-0094 D4/D6/usage 语义同步已落盘（`docs/adr/adr-0094-meta-loop-harness-bridge.md` E2 迁移注记）+ 测试断言迁移（AC-E2-8）。

### future tracker（由 ADR-0096 v1.1 amendment 移出的不可达子项）

- **FT-1 `meta_loop` 内递归创建子引擎** —— 仅该路径当前因子引擎工具面白名单而不可达（ADR-0094 D5；`pdk/loop_agent/src/pdk_entry.cpp:529-560` 只保留 `calculate` + `llama-default`）；**本项不得取代 V1 对既有 `loop/run` / `loop/execute_plan` 嵌套路径的判据**。触发条件：`meta_loop` 子引擎注册任何可创建 `DSLEngine` 的工具，或其模板出现此类调用。届时须另立 change 恢复对应 provider 隔离判据并验收后方可归档；该 change 同时引用 ADR-0097 的审批 / 审计 / 防递归清单（provider 判据仍归 ADR-0096）。
- **FT-2 fork 分支内的 `generate_subgraph`** —— 仅该节点组合当前被 L-C7 拒绝（`src/modules/parser/markdown_parser.cpp:45-86`）；**本项不得取代 V2 对既有 fork 内 `tool_call` / `dsl_call` 的取消判据**。触发条件：删除或绕过 `validate_no_generate_subgraph_in_fork`，或新增其它使该节点可执行的路径。届时须另立 change 恢复取消判据并验收后方可归档。

## 后续（不在本 ADR 内）

- 子引擎工具面/审批/审计 → ADR-0097；工具错误信封 → ADR-0023 amendment；结构化并发/Replay/ContextProjection 后续设计；
- `max_turns`/事件/重放等变更不得借本 ADR 顺带扩张；实施按 E1（provider+取消）→ E2（预算+账本）→ E3（安全切片，关联 ADR-0097）拆分。
