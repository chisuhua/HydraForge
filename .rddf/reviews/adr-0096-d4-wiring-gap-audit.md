# adr-0096-d4-wiring-gap-audit — ADR-0096 D4「同 run ledger」决策正文 vs RunLedger 实际接线落差核查报告

- **change**: `adr-0096-d4-run-ledger-wiring-gap-audit`
- **date**: 2026-12-31
- **change-base / as-of HEAD**: `51caccbc`（`git rev-parse HEAD` 实测；本报告全部 `file:line` 均以此 commit 为准）
- **范围**: 只读核查 + 报告（零生产代码改动、零 ADR 改动；AC-1 / AC-7）
- **触发**: oracle 2026-12-31 发现（`.rddf/reviews/arch-governance-backfill-2026-12-31-review.md`）+ 用户 2026-12-31 选择「另案立项核查 improvement」
- **判定表（写死，AC-2）**: `已接` = 生产路径（非 `tests/`/`examples/`）存在 `admit`/`submit`（或等价记账 API）调用点且 `file:line` 可达；`部分接` = 仅透传 / 仅投影读 / 仅测试调用；`未接` = 生产零引用。

---

## 核查表

### D4 `:59` 四类调用面

| 调用面 | 判据 | admit/submit 调用点 file:line | 透传点 | 判定 |
|---|---|---|---|---|
| harness 自身 `llm_call` | `agent_harness.cpp:449` `ledger->admit("llm_call")`；`:620` `ledger->submit(ledger_call_id, to_ledger_usage(resp.usage))`（`ledger` 来自 `AgentHarness::run(..., ledger)` `agent_harness.h:219-224`；`:308` 解包） | `pdk/chat_session/src/agent_harness.cpp:449` / `:620` | 无（直接参数传入：`pdk/chat_session/src/chat_session.cpp:956` / `:965` 把 `run_ledger` 传入 `harness_->run`；`chat_session.cpp:939-953` 创建并 `set_run_ledger`） | **已接** |
| 子引擎 `loop/meta_loop`、`loop/run`、`loop/execute_plan` | `grep -rnE 'run_ledger\|RunLedger\|SubengineBudget\|admit\(\|submit\(' pdk/loop_agent \| wc -l` ⇒ **0** | 无 | 无（`ToolCallContext.run_ledger` 由 executor 透传 `tool_call_executor.h:403/:435`，但 `pdk/loop_agent` 无读取/消费点） | **未接** |
| `generate_subgraph` | `src/modules/executor/node_executor.cpp:639` 定义 `execute_generate_subgraph`；`:682` `llm_provider_->generate(req, {})`；文件内 `run_ledger`/`RunLedger` 引用 **0** | 无 | 无 | **未接** |
| `ProviderLLMTool` | `pdk/loop_agent/src/pdk_entry.cpp:60` 类定义；`:127` `provider_.generate(req, cancellation_token_)`（`pdk_entry.cpp:60/:63/:127/:571/:637/:839/:1339` 无 ledger 引用） | 无 | 无 | **未接** |

### 非 D4 `:59` 调用面的相关路径（同表附列）

| 调用面 | 判据 | admit/submit 调用点 file:line | 透传点 | 判定 |
|---|---|---|---|---|
| `ToolCallContext.run_ledger`（透传路径，非调用面） | `include/agenticdsl/tools/tool_call_executor.h:221`（字段）/`:403`、`:435`（赋值）/`:634`（参数）/`:653`（构造 ctx 传入） | 无（全仓无 `admit`/`submit` 消费） | `tool_call_executor.h:221/:403/:435/:634/:653` | **部分接（仅透传）** |
| `BudgetController` 投影读（非调用面） | `src/modules/budget/budget_controller.cpp:123-133` `projected_tokens_consumed()` 读 `run_ledger_->total()`；`:104-106` 挂账本时 `record_llm_call` **不再累加** `tokens_consumed` | 无（`BudgetController` 不调 `admit`/`submit`） | 无（`chat_session.cpp:953`/`:984` 挂/摘 `run_ledger`；只读投影） | **部分接（仅投影读）** |

### 复跑命令与精确计数（as-of `51caccbc`）

```bash
# ① 生产 admit/submit 调用点（排除 RunLedger 自身定义）⇒ 2 hits
grep -rnE '(->|\.)(admit|submit)\(' src pdk include --include='*.cpp' --include='*.h' | grep -v 'src/common/runtime/run_ledger'
#   pdk/chat_session/src/agent_harness.cpp:449 / :620   （唯一两处）

# ② SubengineBudget 生产引用（排除 run_ledger 自身声明）⇒ 0
grep -rn 'SubengineBudget' src pdk include --include='*.cpp' --include='*.h' | grep -v 'run_ledger' | wc -l     # 0

# ③ pdk/loop_agent 的 ledger/admit/submit 引用 ⇒ 0
grep -rnE 'run_ledger|RunLedger|SubengineBudget|admit\(|submit\(' pdk/loop_agent | wc -l     # 0

# ④ ToolCallContext.run_ledger 透传点全列 ⇒ 5 行
grep -n 'run_ledger' include/agenticdsl/tools/tool_call_executor.h
#   221（字段） / 403 / 435（赋值） / 634（参数） / 653（构造 ctx 传入）

# ⑤ generate_subgraph 的 ledger 引用 ⇒ 0
grep -rn 'run_ledger\|RunLedger' src/modules/executor/node_executor.cpp | wc -l     # 0

# ⑥ examples 树 ledger 引用 ⇒ 0
grep -rln 'RunLedger\|run_ledger' examples/ | wc -l     # 0
```

### D4 `:59` 四类是否穷尽 provider 调用面

**结论：否** —— D4 `:59` 只列 4 类，HEAD 实测另有未列入的 provider 调用点（只列供选项 B 定修订范围，不裁决）。

`->generate(`/`.generate(` 生产调用点（`grep -rnE '(\.|->)generate\(' src pdk include --include='*.cpp' --include='*.h' | grep -vE ':[0-9]+:\s*(//|\*)'` ⇒ **24 行**；仅列非流式 `generate(`，流式 `generate_stream(` 不在本表）：

| 分类 | file:line | 说明 |
|---|---|---|
| D4 名单内 | `pdk/chat_session/src/agent_harness.cpp:612` | harness turn `provider_->generate` |
| D4 名单内 | `pdk/loop_agent/src/pdk_entry.cpp:127` | `ProviderLLMTool::generate` 内 `provider_.generate` |
| D4 名单内 | `pdk/loop_agent/src/pdk_entry.cpp:571` | 子引擎 `run_process_task` 直调 `provider->generate` |
| D4 名单内（子引擎辅助） | `include/agenticdsl/pdk/agent_loops/loop_phases.h:59`、`:126` | `loop/run_plan` / `loop/run_verify` 经 `tls_parent_provider` 传入的 `llm.generate` |
| D4 名单内 | `src/modules/executor/node_executor.cpp:682` | `generate_subgraph` 内 `llm_provider_->generate` |
| 装饰器/适配器（非独立响应面） | `src/common/llm/illmprovider_decorator.cpp:31`、`src/common/llm/run_scope_provider.h:32`、`src/common/llm/serializing_decorator.cpp:46`、`src/common/llm/routing_provider.cpp:231`、`src/common/llm/orchestration_illm_provider.cpp:93`、`src/common/llm/turn_provider_adapter.cpp:75`、`src/common/llm/llama_adapter_provider.cpp:103`、`:131`、`src/common/llm/llama_adapter.cpp:38`、`src/common/llm/llama_tool.cpp:50` | inner/adapter 透传或底层传输，不是 D4 `:59` 点名面 |
| 名单外独立调用面 | `src/core/context_compactor.cpp:104`、`src/modules/cognitive/gepa_loop.cpp:123`、`src/modules/cognitive/simple_orchestrator.cpp:127`、`src/modules/skill_interpreter/skill_interpreter.cpp:862`、`pdk/chat_session/src/chat_session.cpp:2087`、`:2256`（legacy DSL `turn_provider_->generate`） | D4 `:59` 未点名；仅列出供选项 B 修订措辞时定范围 |
| 非 LLM provider 面 | `src/common/tools/registry.cpp:363`、`:397` | `ILLMTool::generate` 工具接口调用（非 `ILLMProvider` 响应） |

### D4 `:60` 投影清单逐项判定

| 投影 | 判定 | 证据（file:line / 测试） |
|---|---|---|
| `HarnessRunResult` | **已接投影（仅 harness 自身 `llm_call` 面）** | `agent_harness.cpp:621-626`：挂账本时 `out.input_tokens/output_tokens` 读 `ledger->total()`，`tokens_used = input + output`；未挂账本才走 `:633-635` 就地累加。**不含 meta-loop token**：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:414-421` 断言 `tokens_used == 14`（2 个 harness turn），子引擎那次 7 token 不计入 |
| `ChatResult` | **已接投影（读同一 `run_ledger`）** | `chat_session.cpp:968-975`（`result.input_tokens/output_tokens` 来自 `run_ledger->total()`）；`:990` `result.total_tokens = hres.tokens_used`（继承上项限制） |
| `CostTracker` 兼容视图 | **部分（仅投影读；挂账本时本地 tokens 计数被抑制）** | `budget_controller.cpp:104-106`（挂账本时 `tokens_consumed.fetch_add` 跳过）；`:123-133` `projected_tokens_consumed()` 改读 `run_ledger_->total()` |
| 事件（tokens） | **部分（取自 `ChatResult.total_tokens`，不独立读账本）** | `chat_session.cpp:1208` `conversation.assistant_message` 的 `{"tokens", result.total_tokens}`；`:1174-1181` usage entry 同取 `result.total_tokens`（ADR V4 原文 `:1192-1198` 为旧 as-of 行号，现位 `:1204-1208`） |
| `ToolUsage` 聚合 | **非账本投影（工具链聚合）** | `src/modules/executor/node_executor.cpp:1062-1070`：注释明示「它**不进** run 级单账本……也**不得**与账本读数相加」，`tool_result.usage = ToolUsage{chain_usage.tokens_in, chain_usage.tokens_out}`（`tool_call_executor.h:531` 同类） |

### `:61` / `:62` 处置（引既有 V4 证据，不重核）

- `:61`（工具链再次携带 usage 不得向根账本重复收费）与 `:62`（provider 不返回 usage / 只能估算时逐项标记 `estimated` / unavailable，不得用 0 或默认价格伪装精确值）：**引既有 V4 测试证据，不重核**（本轮不重跑/不重写）：
  - `tests/test_run_ledger_single_ledger.cpp`：`AC-E2-4 单账本等式：三独立来源（U_d / 账本 / 投影）+ commit_count==1`、`AC-E2-5 不双写负向断言：不适用标 not_applicable；缺失 ⇒ 无条目`、`AC-E2-6 重复投递不二次扣费（读数与 commit_count 均不变）`、`AC-E2-9/AC-E2-10 提交后 close 拒绝；estimated→exact 修订一次`
  - `tests/test_run_ledger_precision.cpp`：`AC-E2-7 四态精度：exact 行` / `estimated 行（不与精确值混算）` / `unavailable 行（断言枚举，不是数值 == 0）` / `not_applicable 行`

### D3 `:47` / `:50` 与 D5 `:66`（同源面 · 引用不裁决）

| 条款 | 原文要点 | 实测 | 归属 |
|---|---|---|---|
| D3 `:47` | 「每次子调用从父预算 reservation/扣减，子引擎新建**不重置**总预算；并发分支共享剩余预算需原子 reservation，无重复扣费」 | 生产接线仅 harness `:449/:620`；子引擎未接；`RunLedger::admit(kind, SubengineBudget* child)` 生产调用方 **0**（`grep -rn 'SubengineBudget' src pdk include --include='*.cpp' --include='*.h' \| grep -v 'run_ledger' \| wc -l` ⇒ 0；API 在 `src/common/runtime/run_ledger.h:86-88`，真值表单测 `tests/test_run_ledger_truth_table.cpp`） | 同源面 · 引用不裁决（不改 API、不建议删 `SubengineBudget*` 参数） |
| D3 `:50` | 「有效额度 = `min(父 run 剩余, 子调用剩余)`；并发/重试从同一 run ledger 原子预留，禁止各自扣减后汇总」 | 同上：`SubengineBudget` 无生产调用方；子引擎无 `admit`/`submit` | 同源面 · 引用不裁决 |
| D5 `:66` | 适用范围：「harness turn loop、`loop/meta_loop`、`loop/run`/`loop/execute_plan` 等子引擎调用，以及 `generate_subgraph` 内部 provider 调用」 | 同一四类调用面接线判定见 §核查表（1 已接 / 3 未接） | 同源面 · 引用不裁决 |

### Gate 3 影响判定（AC-3 / AC-10）

引 objective `.rddf/roadmap/objectives/objective-loop-runtime-hardening.md` §9.2（`:115-118`）原文：

> 2. 阶段 A 观察窗口 ≥ 5 个工作日，**取消无回归**（ADR-0095 V4 证据）**且条件 3 同一矩阵 target 持续全绿**；
> 3. ADR-0095（含 v1.1 amendment 口径）V2 全部子句、V3 全部子句（含 `false` 分支弃用信号与 direct `loop/run` 兼容），以及 V1 全量 126 格路由矩阵在测试字面量常量 `kExpectedDefaultTurnLoop` 等于**当前阶段默认值**（阶段 B 前为 `false`）下，于**离线 spy/Recording Provider 默认测试门禁**（根 `tests/` target，`-LE must_realllm`，无 `SKIP` / `[.]` / `must_realllm` 豁免）中全绿。

**判定：否** —— 本 D4 接线落差不构成 §9.2 Gate 3 条件 2 或条件 3 的缺口：
- 条件 2 判据 = 取消无回归（ADR-0095 V4 证据）+ 条件 3 矩阵 target 持续全绿；二者不涉及 ADR-0096 D4 用量账本的跨层接线（`docs/adr/adr-0095-*` 的 V4 与路由矩阵测试 `tests/test_pdk_chat_session_route_matrix.cpp` 无 RunLedger 调用面依赖）。
- 条件 3 判据 = ADR-0095 V2/V3 子句 + V1 126 格矩阵在默认门禁全绿；ADR-0095 V1/V2/V3 文本不含「子引擎写入同一 run ledger」判据。
⇒ 本核查**不需**新增 Gate 3 条件/前置，也不把本切片写成 Gate 3 放行障碍（AC-10）；仅作为 D4 口径/实现方向裁决输入。

### token 静默丢失链路（AC-5）

代码链路（HEAD 实测）：

1. `src/common/llm/cost_tracking_decorator.cpp:32-44` `CostTrackingDecorator::decorate_generate` → 成功响应时 `:42` `budget_->record_llm_call(total_tokens, req.params.model)`（`total_tokens = r.prompt_tokens + r.completion_tokens`）。
2. 该装饰器由 `src/core/engine.cpp:284-288` 强制装配（`decorate_provider`：`std::make_unique<CostTrackingDecorator>(std::move(inner), budget)`，`budget` = `budget_controller_` 的 `shared_ptr`），`engine->get_llm_provider()` 返回它的最外层；demo 主程序 `examples/pdk_chat_demo/main.cpp:1062-1064` 把同一个已装饰 provider 注入 `session.set_llm_provider(*provider, ...)`。
3. `ChatSession::chat` 的 harness 路径：`src/modules/budget/budget_controller.cpp:104-106` —— 挂上 `run_ledger` 时 `record_llm_call` **跳过** `cost_tracker_.tokens_consumed.fetch_add(tokens, ...)`（`if (!run_ledger_)` 才累加）；`:109-111` 仍累加 `total_cost_usd`。
4. `BudgetController::projected_tokens_consumed()`（`budget_controller.cpp:123-133`）在有 `run_ledger_` 时只读 `run_ledger_->total()`；而 `agent_harness.cpp:621-626` 的 `HarnessRunResult` 投影、`chat_session.cpp:968-975/:990` 的 `ChatResult` 投影、`chat_session.cpp:1208` 事件 tokens、`:1174-1181` usage entry 均源自同一 `run_ledger` / `HarnessRunResult.tokens_used`。

**后果分级**：
- **条件性 token 静默丢弃**（严重级）：当同时满足 ① `run_ledger` 挂上（`ChatSession::chat` harness 路径 `chat_session.cpp:939-953`）② 内层 provider 调用经 `CostTrackingDecorator` 且绑定同一父 `BudgetController`（`engine.cpp:284-288` + demo `main.cpp:1064` 的注入方式；或任何宿主把 engine 的已装饰 provider 传给 `set_llm_provider`）③ 内层调用（子引擎 `generate_subgraph`/`ProviderLLMTool`）未 `RunLedger::submit` ⇒ 该响应的 token 既不进 `run_ledger`（只有 harness `agent_harness.cpp:620` submit）也不进 `cost_tracker_.tokens_consumed`（`:104-106` 跳过）⇒ `run_ledger.total()` / `HarnessRunResult.tokens_used` / `ChatResult.total_tokens` / `projected_tokens_consumed()` / 事件 tokens 全部不含它 ⇒ **token 从所有 token 投影消失**（而 USD 成本仍可能经 `:109-111` 记入 `total_cost_usd`）。
- **仅投影不全**（较轻形态）：当不满足条件 ②（如 `ChatSession` 的 `engine == nullptr` 且宿主注入未装饰的裸 provider，`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:328` 的 `ScopeChatFixture` 走 `session->set_llm_provider(mock)` 裸 `MockLLMProvider`；此时 `CostTrackingDecorator` 不在链上）⇒ 内层 token 不进 `run_ledger`（不满足 `run_ledger_->total()` 口径），但也没有「本地计数被抑制」的二次消失；盘点口径 = 「仅投影不全/未入账」。
- 说明：未做改造性实验（本切片零生产改动；上述为代码路径证据分级，不是运行时实验结论）。若需消融/运行时实证，在裁决选 A（改接线）的另案切片中做。

---

## 三方矛盾

### V4 `:104` 证据句逐字摘引

> `- [x] **V4 单账本**（E2 ✅ 已闭合，含真实投影证据 ⇒ `.rddf/reviews/loop-runtime-execution-scope-e2-verify.md` AC-E2-4/5/6/7；`tests/test_chat_session_llm_scope.cpp`「AC-E2-4/V4 real projections」：真实 `AgentHarness::run`+真实 `RunLedger`，独立 U_d（provider 记录）== ledger entry/total == `HarnessRunResult` 投影（input/output/tokens/cost）逐维度一致、commit_count==1、不双写；同 case 挂账本窗口内 `BudgetController::projected_tokens_consumed()==18`（真实投影）且本地计数器==0，detach 后回退 0；同文件 wiring case：真实 `ChatSession` 路径 `ChatResult` 投影 + `BudgetController` 本地计数不双写 + detach 后投影回退语义。ToolUsage 为工具链聚合（`node_executor.cpp` 明示“不进 run 账本/不得与账本读数相加”），非 provider-usage 账本投影；事件 tokens 由 `chat_session.cpp:1192-1198` 直接携带 `result.total_tokens`（代码路径证据）。账本等式/幂等/四态见 `tests/test_run_ledger_single_ledger.cpp`、`tests/test_run_ledger_precision.cpp`）：`sum(provider_usage) == run_ledger == HarnessRunResult/ChatResult`（同一账本投影）；工具再次携带 usage 不双计；缺 usage/估算有 `estimated`/不可用标记。`

### 子句级比对 D4 `:59`

D4 `:59` 原文：「每次真实 provider 响应只记一次；harness、子引擎、`generate_subgraph`、ProviderLLMTool 都写入同一 **run ledger**。」

| V4 证据子句 | 覆盖对象 | 对应 D4 `:59` | 判定 |
|---|---|---|---|
| 「真实 `AgentHarness::run`+真实 `RunLedger`，独立 U_d == ledger == `HarnessRunResult` 投影」 | `tests/test_chat_session_llm_scope.cpp:317` `TEST_CASE("AC-E2-4/V4 real projections…")` 的 `UsageProvider : ITurnProvider` + `AgentHarness harness(registry, bus.get())`；`harness.set_provider(provider)`（只有 harness 自身 `llm_call`） | harness | 仅覆盖 harness 面 |
| 「`ChatSession` 路径 `ChatResult` 投影 + `BudgetController` 本地计数不双写 + detach 后投影回退」 | 同文件 wiring case（`ChatSession` harness 路径的 `ChatResult`） | harness（经 ChatSession 投影） | 仅覆盖 harness 面 |
| 「`ToolUsage` 为工具链聚合（非 provider-usage 账本投影）」 | 工具链聚合，非 provider 响应 | 无 | 不构成四类调用面覆盖 |
| 「事件 tokens 由 `chat_session.cpp` 直接携带 `result.total_tokens`」 | harness 投影的下游事件 | 无（投影侧） | 不构成四类调用面覆盖 |
| 未出现子引擎/`generate_subgraph`/`ProviderLLMTool` 的 `RunLedger::admit/submit` 证据 | `grep -n 'meta_loop\|loop/\|generate_subgraph\|ProviderLLMTool' tests/test_chat_session_llm_scope.cpp` 在 V4 用例无相关调用；`pdk/loop_agent` ledger 引用 0 | 子引擎 / `generate_subgraph` / `ProviderLLMTool` | **未覆盖** |

**结论**：V4 勾选证据覆盖 harness 自身 `llm_call` 面与相关真实投影；**未覆盖** D4 `:59` 的另三类调用面（子引擎 / `generate_subgraph` / `ProviderLLMTool`）。V4 措辞是否构成过度声称、是否需收窄/加限定 ⇒ **交 architect 裁决**（本报告不对 V4 勾选效力下结论、不改勾选、不改 ADR）。

（附：`tests/test_chat_session_llm_scope.cpp:317` 用例构造代码见 `:322-339`：`UsageProvider` 仅实现 `ITurnProvider::generate`，无子引擎工具。）

### ADR-0094 逐行三态判定

| 行 | 原文要点（摘录） | 三态判定 | 触发条件 | 依据 |
|---|---|---|---|---|
| `:67`（E2 迁移注记，2026-12-23） | 「`loop-runtime-execution-scope-e2` 已落地 run 级单账本（`RunLedger`）+ 父子预算真值表 + 原子准入/结算（V3/V4 闭合）。… E2 后在 run scope 路径上由 RunLedger 统一准入/结算与投影，父子限额按 ADR-0096 D3 真值表裁决。本条 per-invocation 上限语义仍保留为子引擎局部约束（`/` 子限额），但不再是唯一权威。」 | **过度声称** | 若按字面「run scope 路径（含子引擎）由 RunLedger 统一准入/结算」读：实测 `pdk/loop_agent` 零 ledger 引用；子引擎 `loop/meta_loop` / `loop/run` / `loop/execute_plan`、`generate_subgraph`、`ProviderLLMTool` 均无 `admit`/`submit`；与 `:91`/`:109` 自述「子引擎内层未接入」冲突 | `agent_harness.cpp:449/:620`；`pdk/loop_agent` 零引用；`:91`/`:109` |
| `:80`（E2 迁移注记，2026-12-23） | 「E2 引入单 run ledger + 多投影后，HarnessRunResult/ChatResult/CostTracker 投影从同一 RunLedger 读取（V4 已闭合，真实投影证据见 ADR-0096/`tests/test_chat_session_llm_scope.cpp`）；`test_meta_loop_bridge.cpp` 中 D4/usage 断言已按 E2 迁移（AC-E2-8，改写不删）。本段保留 E2 前口径分裂的历史描述，现行口径以 ADR-0096 D4 为准。」 | **过度声称**（「V4 已闭合」按全 D4 读） | 若按字面「V4 已闭合」覆盖 D4 `:59` 四类调用面：V4 证据仅覆盖 harness 自身 `llm_call`（见上表）；`test_meta_loop_bridge.cpp:414-421` 仍断 `tokens_used == 14`（不含 meta-loop token） | `tests/test_chat_session_llm_scope.cpp:317`；`agent_harness.cpp:621-626`；`test_meta_loop_bridge.cpp:414-421` |
| `:91`（M2 行，含 `:109` 口径注引用） | 「**仅 per-invocation 成立**（2026-12-21 as-built；跨层 Q6 当时未解决，见 D4）→ **2026-12-23 E2 起现行口径**：harness 自身 `llm_call` 在 run scope 路径按 ADR-0096 D3 父子限额真值表 / 原子预留执行（父 run 限额按启用项生效，默认未启用时不构成跨层硬上限）；meta-loop 子引擎内层 `generate_subgraph` 调用尚未接入 RunLedger 准入，仍按子引擎 per-invocation 局部预算、跨层 Q6 未闭合（见 `:109` ③ 现行口径注）；scope 未命中与显式 legacy 兼容路径仍按原口径」 | **准确** | —（与 as-built 一致：仅 harness 接入；子引擎 per-invocation 局部预算；父 run 限额按启用项） | `agent_harness.cpp:449/:620`；`pdk/loop_agent` 零引用；`chat_session.cpp:939-953`（按 `AgentConfig` 启用项设限额） |
| `:109`（2026-12-31 现行口径注，行号 as-of `64089ff7`） | 「③「harness 用量账本 / 总成本跨层上限（Q6）」：RunLedger 单账本与父子预算机制已落地（ADR-0096 V3/V4 已闭合），但生产接线目前仅覆盖 harness 自身 `llm_call` 的准入/结算（`pdk/chat_session/src/agent_harness.cpp:449,620`），meta-loop 子引擎内层 `generate_subgraph` 调用尚未接入 RunLedger 预留/入账 ⇒ run scope 路径下 `tokens_used` 投影仍不含 meta-loop token（同本 ADR V2 与 `test_meta_loop_bridge.cpp:414-421`），meta-loop 用量仍只经 `CostTrackingDecorator` 累加父 `CostTracker` USD 成本；…跨层 Q6 对 meta-loop 内层调用仍未闭合」 | **准确**（as-of 2026-12-31 现行口径注；未覆盖 token 静默丢失属信息不全，非错误声称） | — | 实测同上；`:109` 亦标明自「非解除全部已知限制」；其引用的两处 harness 行号与 HEAD 实测一致（`agent_harness.cpp:449/:620`） |

**三方矛盾结论**：D4 `:59`（「都写入同一 run ledger」）vs ADR-0094 `:67`/`:80`（E2 注记把 E2 的覆盖写成 run scope 统一口径）vs `:91`/`:109`（现行口径注明确仅 harness 已接、子引擎未接）⇒ 不能同时按字面成立；**口径是否改、改哪一侧 ⇒ 交 architect 裁决**（本报告不对 D4 或 V4 作改写/失效结论）。

---

## 选项对比

> 最终定夺属 architect 裁决。以下只列改动面/风险/与既有 per-invocation 预算是否冲突（`是`/`否`/`待证` + 证据），不给解法。

| 选项 | 结论定位 | 改动面 | 风险 | 与既有 per-invocation 预算是否冲突 |
|---|---|---|---|---|
| **A. 改接线**：子引擎 / `generate_subgraph` / `ProviderLLMTool` 接入同一 `RunLedger` 的 `admit`/`submit`（含 `SubengineBudget` 父子真值表） | 候选（实现侧） | 生产代码：`pdk/loop_agent` 的 `run_process_task`（`pdk_entry.cpp:571`）、`ProviderLLMTool::generate`（`:127`）、`loop/run_plan`/`loop/run_verify` 的 `loop_phases` 调用（`loop_phases.h:59/:126`）、`node_executor.cpp:682` `generate_subgraph` 需拿到 run ledger 并 `admit`（child=`SubengineBudget`）/`submit`；`ToolCallContext.run_ledger` 消费点；`SubengineBudget` 生产接线（目前 0 调用方）；可能需 `ChatSession`/`AgentHarness`/`AgentConfig` 传参变更 | 高：跨子引擎 + executor + pdk 插件；配额/判据行为变化；与 D4「每次真实 provider 响应只记一次 / 不得重复收费」的投影/事件不双写要求需同时满足；`generate_subgraph` 的 `max_llm_calls` 局部预算（`node_executor.cpp:659`）与 run ledger 父子真值表需对拍；黑盒回归面大 | **待证**：`SubengineBudget` 父子真值表已有单测（`tests/test_run_ledger_truth_table.cpp`）但生产 `admit(kind,&child)` 调用方 0 ⇒ per-invocation `SubengineBudget` + 父 run 限额如何合并执行「待证」（D3 `:47`/`:50` 真值表已定义 `min(父剩余,子剩余)`，但接线尚未落地；见同源面表） |
| **B. 改口径**：修订 ADR-0096 D4 决策正文（是否需 v1.2 amendment/签批由 architect 判），或收窄 D4 为「当前已接面 = harness 自身 `llm_call`；其余列 future tracker / 不可达项」，并同步 V4 措辞 + ADR-0094 `:67`/`:80` 注记 | 候选（文档侧） | 文档：`docs/adr/adr-0096-loop-execution-scope-authority.md` D4/V4；`docs/adr/adr-0094-meta-loop-harness-bridge.md` `:67`/`:80`（+ 可能 objective §11 登记）；无生产代码 | 中低：需 architect 判定 amendment/签批；避免读者继续引旧字面；不改运行行为 | **否**：不改运行时预算语义，仅口径收敛（与现有 per-invocation 局部预算行为一致） |
| **C. 序贯（先 B 后另案 A）**：非互斥第三方案 —— 先按 B 定现行有效口径，再由 planner 另立 A 的实现类 improvement（候选名与前置见 `## 后续分叉`） | 时序建议 | B 文档 + 另案 A 实现（同 A 行） | 与 A/B 同；阶段化把「口径矛盾」与「实现改动」解耦，避免 A 拖住 Gate 3 评审 | **否**（B 段）/ **待证**（A 段，同 A 行） |

---

## 待裁决问题清单

1. **Q1（口径归属）**：D4 `:59`「harness、子引擎、`generate_subgraph`、ProviderLLMTool 都写入同一 run ledger」与 as-built（仅 harness `agent_harness.cpp:449/:620`）+ ADR-0094 `:91/:109` 现行注记冲突 ⇒ 选 **A（改接线）**、**B（改口径）** 还是 **C（先 B 后另案 A）**？  
   - 需 architect 给：选定选项 +（若 B/C）是否走 ADR-0096 D4 修订/amendment（及审稿路径/签批/cooling-off 要求）+（若 A/C）是否授权 planner 另立实现类 improvement。  
   - 选项后果：A ⇒ 生产改动跨 pdk/executor，需另立 implementation change；B ⇒ docs-only、口径立即收敛；C ⇒ 先 B 消歧，再另案 A（不阻塞 Gate 3）。
2. **Q2（V4 措辞）**：始于 `:104` 的 V4 勾选证据句只覆盖 harness 自身 `llm_call`（`tests/test_chat_session_llm_scope.cpp:317`）—— 保持 V4 `[x]` 不动但加「已证面 = harness `llm_call`；子引擎面未覆盖（待裁决）」限定，还是退勾/改 V4 措辞？  
   - 需 architect 给：对 V4 措辞的处置决定。  
   - 选项后果：仅加限定注 ⇒ 不动勾选、不改判据；退勾/改措辞 ⇒ 需按 architect 流程处理 V4 证据与 ADR 文本。
3. **Q3（ADR-0094 `:67`/`:80` 注记）**：两行 E2 迁移注记在 `:91`/`:109` 现行口径下是否需同步限定（「run scope 路径」→「harness 自身 `llm_call` 面」）？（属 architect 写集；本切片不改）  
   - 需 architect 给：是否在 B/C 动作中一并修订（含是否需审稿）。
4. **Q4（token 静默丢失链路）**：`CostTrackingDecorator::decorate_generate`（`cost_tracking_decorator.cpp:42`）→ `record_llm_call`（`budget_controller.cpp:104-106` 挂账本时不累加 `tokens_consumed`）→ 未 `submit` 的内层调用 ⇒ **条件性 token 静默丢弃**（USD `total_cost_usd` 仍累加 `:109-111`）。是否将「token 投影黑洞」列为选项 A 的必修范围（或先另案修复 `record_llm_call` 的 gating）？  
   - 需 architect 给：优先级/归属（A 内一并做还是另立小切片）。  
   - 选项后果：不修且选 B ⇒ 口径需如实承认该后果；选 A ⇒ 接线后内层 token 进入账本，链路自动闭合（仍需验证 `record_llm_call` 抑制逻辑的兼容性）。
5. **Q5（D4 `:59` 名单穷尽性）**：HEAD 实测另有未在 `:59` 点名的 provider 调用点（`context_compactor.cpp:104`、`gepa_loop.cpp:123`、`simple_orchestrator.cpp:127`、`skill_interpreter.cpp:862`、`chat_session.cpp:2087/:2256` legacy 等，见 §核查表）—— 选项 B 修措辞时是否把它们纳入/排除范围（本报告不裁决）？  
   - 需 architect 给：选项 B 修订措辞时点名的范围。

---

## 边界声明

- **examples 树 ledger 引用口径**：HEAD 实测 `grep -rln 'RunLedger\|run_ledger' examples/ | wc -l` ⇒ **0**（examples 树无 `RunLedger`/`run_ledger` 引用；不计入生产判定，`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:414-421` 的 token 断言只作既有证据引用，不是账本接线证据）。
- **单 run 不推及并行批次**：`RunLedger` API 线程安全（`src/common/runtime/run_ledger.h:75+`），但本核查未跑并发实验；「harness 单 run `llm_call` 已接」不得推及并行批次/多 session 的不变量。
- **不外推 API 删除**：`RunLedger::admit(kind, SubengineBudget* child)` 是公共头 `src/common/runtime/run_ledger.h:86-88` 的 API，且有 `tests/test_run_ledger_truth_table.cpp` 真值表覆盖；不建议删除/改签名（`SubengineBudget` 生产调用方 0 ≠ 可删）。
- **不把 API 存在当已接、不把透传当消费**：已按判定表二分（`RunLedger` API/真值表存在 = 机制存在；生产 `admit`/`submit` 调用点 = 接线判定依据；`ToolCallContext.run_ledger` 5 处 = 透传点，消费 0）。
- **不作越权结论**：本报告不宣称 V4 对全 D4 已闭合 / 不宣称 D4 改写 / 不宣称 V4 失效；只作「覆盖面判定 + 交 architect」。
- **不改实现/不改 ADR**：`docs/adr/`、`src/`、`pdk/`、`include/`、`tests/`、`examples/`、`lib/` 零 diff；不改 Gate 3/4 条件定义；不新增 API/事件/枚举。
- **引用的 `:60`/V4 证据行号**：ADR 正文中 `chat_session.cpp:1192-1198` 为 E2 当时 as-of 行号；当前 HEAD 对应位置 `chat_session.cpp:1204-1208`（已按 HEAD 实测注明，不改 ADR 文本）。
- **未运行实现类门禁**：本切片无生产改动，不宣称实现已验证；仅跑文档/台账守卫（见 §验收对照）。

---

## 后续分叉

- **若裁决 = A（改接线）**：建议 planner 另立具名实现类 improvement —— 候选名 `run-ledger-subengine-wiring`（待 planner/用户命名）；前置：architect 确认 A 及范围（四类调用面 + `SubengineBudget` 真值表接线 + `record_llm_call` token 抑制语义），并确认是否需先按 B 收敛口径。候选验收方向（不预写实现 AC）：`pdk/loop_agent` / `node_executor` 接 `admit`/`submit`；`SubengineBudget` 生产调用；`HarnessRunResult` / `ChatResult` / 投影含内层 token；不双写；回归 `test_meta_loop_bridge` / `test_chat_session_llm_scope` / `test_run_ledger_*`。
- **若裁决 = B（改口径）**：architect 修订 ADR-0096 D4（或 v1.2 amendment）措辞 + 同步 V4 措辞 + ADR-0094 `:67`/`:80` 注记（按 architect 审稿流程）；objective §11 登记闭合；**不需要**另立实现类 improvement（除非随后另案选 A）。
- **若裁决 = C（序贯：先 B 后另案 A）**：B 段同「裁决 = B」；A 段列为另案候选（同「裁决 = A」候选名/前置）。本切片不预写实现 AC、不预设立项。
- **不阻塞**：本切片结论不构成 Gate 3 / T1 / T2 的前置条件（见 Gate 3 影响判定 = 否）。

---

## 验收对照（AC-1..AC-12 证据）

- **AC-1（范围锁）**：`<change-base>` = `51caccbc`；`git diff --name-only 51caccbc -- src/ pdk/ include/ tests/ examples/ lib/ CMakeLists.txt docs/adr/` ⇒ 空（实测）；允许改动仅本报告 + `.rddf/improvements/adr-0096-d4-run-ledger-wiring-gap-audit.md`（feedback 指针）+ objective §11 台账 +（如 P0 要求）`.rddf/state/.planner-handoff.json`。
- **AC-2**：见 `## 核查表`（固定列 + 判定表 + 四类 + 透传点全列 `tool_call_executor.h:221/:403/:435/:634/:653` + 投影读路径 + 穷尽性行 + 24 个 `generate(` 调用点分类）；复跑命令见文内。
- **AC-3**：`## 核查表` 的 `:60` 投影逐项 + `:61`/`:62` 引 V4 证据 + D3 `:47/:50` & D5 `:66` 同源面引用不裁决 + Gate 3 影响判定 = 否（引 §9.2 原文）。
- **AC-4**：见 `## 三方矛盾`（V4 `:104` 逐字摘引 + 子句级比对 + ADR-0094 四行三态 + 行号）。
- **AC-5**：见 `### token 静默丢失链路`（链路行号 + 后果分级 `条件性 token 静默丢弃` / `仅投影不全` + 证据）。
- **AC-6**：见 `## 选项对比` / `## 待裁决问题清单`；feedback 经 `rddf feedback add` 提交（见 `.rddf/improvements/adr-0096-d4-run-ledger-wiring-gap-audit.md` `## Feedback` 段；5 项正文在 feedback body）。
- **AC-7**：`docs/adr/`、`src/`、`pdk/`、`include/`、`tests/`、`examples/`、`lib/` 零 diff（同 AC-1 命令）；未删改断言；不新增 API/事件/枚举；Gate 3 四条件未改。
- **AC-8**：未跑实现类门禁（无生产改动）；文档/台账守卫 `gen-improvement-index --check` / `check_improvement_ledger` / `check_rddf_status` 结果见实现提交说明。
- **AC-9**：见 `## 后续分叉`。
- **AC-10**：Gate 3 影响判定 = 否（§9.2 原文引用）；报告无「须先完成本切片才可推进 Gate 3/T1/T2」前置；未新增 Gate 3/Gate 4 约束。
- **AC-11**：报告头部 as-of SHA（`51caccbc`）；固定小节齐：`## 核查表` / `## 三方矛盾` / `## 选项对比` / `## 待裁决问题清单` / `## 边界声明` / `## 后续分叉`。
- **AC-12**：报告与 objective §11 行未作 D4 改写 / V4 对全 D4 的闭合性断言 / V4 失效类结论（只写覆盖面判定 + 交 architect）；不替 architect 裁决；不把 API 存在写已接、不把透传写消费；不把单 run 已接推及并行批次；不建议删 `SubengineBudget*` 参数。

---

## 附：本次追加到 objective §11 的台账行（append-only）

见 `.rddf/roadmap/objectives/objective-loop-runtime-hardening.md` 末尾新增行（1 行）。
