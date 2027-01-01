---
revision_count: 1
last_feedback_id: feedback-20261231-001
last_feedback_at: '2026-12-31T09:44:13+00:00'
feedback_status: resolved
状态: "✅ **已完成并归档**（2027-01-01 归档）"
---

# adr-0096-d4-run-ledger-wiring-gap-audit

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: tooling-debt
**主题**: ADR-0096 D4「同 run ledger」决策正文 vs RunLedger 实际接线落差核查（先经 architect 判定改接线/改口径）
**Baseline items**: （无）
**架构依据**: [ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md) D4（`:57-62`「单账本、多投影」；决策正文 `:59`「harness、子引擎、`generate_subgraph`、ProviderLLMTool 都写入同一 run ledger」）+ V4 已勾项（`:104`）+ D3（`:47`/`:50` 原子预留）/ D5（`:66` 适用范围清单，含同四类调用面）+ [ADR-0094](../../docs/adr/adr-0094-meta-loop-harness-bridge.md) `:67`/`:80`（2026-12-23 E2 迁移注记）与 `:91`/`:109`（2026-12-31 现行口径注）+ `.rddf/reviews/arch-governance-backfill-2026-12-31-review.md`（oracle 首轮发现 + 移交项）

<!-- ledger-required -->

## Status: ✅ SHIPPED（2027-01-01 归档：ADR-0096 D4 接线落差核查报告 `.rddf/reviews/adr-0096-d4-wiring-gap-audit.md`（as-of `51caccbc`；AC-1..AC-12；`## 核查表`/`## 三方矛盾`/`## 选项对比`/`## 待裁决问题清单`/`## 边界声明`/`## 后续分叉`）+ feedback `feedback-20261231-001`（kind=ac-fail，交 architect 裁决 Q1–Q5）；零生产/零 ADR/零测试改动；归档 `openspec/changes/archive/2027-01-01-adr-0096-d4-run-ledger-wiring-gap-audit/`；**核查交付完成 ≠ 裁决完成 —— Q1–Q5 待 architect 裁决**）；**2027-01-01 更新**：architect 裁决已落 commit `ef27f48e`（Q1=C：先 B 后另案 A；`.rddf/reviews/adr-0096-d4-ruling.md`），`feedback-20261231-001` 已 resolved（H5））

## metis 结论（2026-12-31 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 真交付物 = **一条可供 Gate 3 放行评审引用的现行有效口径**（消除「实现缺口派 vs 口径注释派」两套读法），不是又一份「发现了很多不一致」的开放式审计；用户隐含三件事：① 本轮**一次裁决不要来回绕**（核查须把选选项所需事实一次备齐）② **不得变成 Gate 3 或 T1/T2 的新阻塞项** ③ 不得顺手扩到 ADR-0097 / E3 / D1-D3；且 oracle 已发现过这些 ⇒ 本切片增量是「复核 oracle 摘要与 HEAD 一致 + 转成可裁决问题清单」，不是重新考古 | Why / Capabilities 改写为以「单一口径交付」为主语；AC-6 要求一次把裁决输入备齐（选项对比 + 待裁决问题清单）；边界段明写不做开放式审计、不加 Gate 3/T1/T2 前置 |
| 歧义（P0） | ① In Scope 说核 `:61`/`:62`，AC-2 只覆盖 `:59`/`:60`；② Out of Scope「除非证明同源」对 D3 `:50`/D5 `:66` 是同源自明（D5 `:66` 逐字列同样四类调用面），留「除非」= 让 builder 自判扩范围；③ 「已接/未接/部分接」无操作性定义；④ 「过度声称」无判据（AC-3）；⑤ 选项 C 是时序不是第三方案；⑥ `agent_harness.cpp:543-544` 锚点已过时（HEAD 上为 `:616-637`，`:620` submit / `:626` 投影读账本 / `:633-635` legacy 累加）；⑦ 切片形态（openspec change / 轻量 / 报告直出）未定；⑧ objective §11/§9.2 无路径（实际 `.rddf/roadmap/objectives/objective-loop-runtime-hardening.md`）；⑨ 过时表述「不阻塞 E1.5 立项」（E1.5 已 SHIPPED） | ① AC-2 补 `:61/:62` 处置口径（引既有 V4 证据不重核）；② 显式把 D3 `:47/:50` 与 D5 `:66` 的**子引擎面**纳入核查表（只引用不裁决）；③ AC-2 写死判定表（已接 = 生产路径有 admit/submit 调用点且 file:line 可达 / 部分接 = 仅透传·仅投影读·仅测试调用 / 未接 = 生产零引用）；④ AC-4 改逐行三态判定并逐字摘引 V4 证据句做子句级比对；⑤ 选项改 **A/B 二选 + C 标「序贯（先 B 后另案 A）」**，删「≥3」下限；⑥ 全文行号按 HEAD 实测改正（含 `agent_harness.cpp:449/:620/:621/:626/:633-635`、`ProviderLLMTool` `pdk_entry.cpp:60/:63/:127/:571/:637/:839/:1339`）；⑦ 切片形态写明（零生产改动的纯核查；**省略 `**delta**`**（无需 spec delta））；⑧ 全文补全 objective 路径；⑨ 改为「不阻塞 T1/T2 或在飞切片」 |
| 歧义（P1） | ① AC-1 与 AC-6/Impact 自相矛盾（允许写集未含 planner-handoff）；② `<change-base>` 未钉具体 SHA；③ AC-5 要求评估 per-invocation 兼容性 = 实质选型评估（越位）；④ AC-6 反馈落点泛指；⑤ 报告无强制小节结构 | ① AC-1 把允许写集**枚举化**（报告 + 本提案文件 + objective §11 + `.rddf/state/.planner-handoff.json` + 可选 feedback 落点），并显式排除 `src/ pdk/ include/ tests/ examples/ lib/ CMakeLists.txt docs/adr/`；② `<change-base>` = builder 开工时 `git rev-parse HEAD` 实测；③ AC-5 兼容性列限「是/否/待证 + 证据」不给解法；④ AC-6 写明 CLI（`rddf feedback add adr-0096-d4-run-ledger-wiring-gap-audit --from rdd-builder --kind ac-fail --body ...`，HEAD 实测存在）+ 退化落点；⑤ AC-11 规定报告必含小节标题（`## 核查表` / `## 三方矛盾` / `## 选项对比` / `## 待裁决问题清单`）+ 每条结论三要素（`file:line` + 可复跑命令 + 精确计数）+ 头部 as-of HEAD SHA |
| 歧义（P2/边界） | ① `ToolCallContext.run_ledger` 透传点不止 `:403/:435`（还有 `:634/:653` 构造入口）；② `pdk/loop_agent` 零引用 ≠ 内层不触达账本（`BudgetController::projected_tokens_consumed()` 读账本；`budget_controller.cpp:98-108` 挂账本时 `record_llm_call` 不再累加 `tokens_consumed`）；③ `loop/run`→`loop/execute_plan` 嵌套、`ProviderLLMTool` 在两处装配（`:637`/`:839`，另 `:1339` 处使用）；④ `admit(kind, SubengineBudget*)` 生产无调用方是公共 API + 真值表单测（`tests/test_run_ledger_truth_table.cpp`）⇒ 不可被读成「可删」 | 全部写入「边界与夹具约束」段；AC-2 表格固定列 `{调用面 | 判据 | admit/submit 调用点 file:line | 透传点 | 判定}`；AC-2 增「token 静默丢弃」后果分级项（`budget_controller.cpp:98-108` + `cost_tracking_decorator.cpp` `decorate_generate` → `record_llm_call` 链路） |
| AI slop 风险 | ① 伪三选项凑数；② 泛泛审计（无复跑命令/无判定规则/无 as-of）；③ 把「API 存在」当「已接」、把「透传」当「消费」；④ 替 architect 拍板；⑤ 把口径注当决策已改 / 把 V4 `[x]` 当全文已证；⑥ 顺手改代码/ADR/测试（原 AC-1 白名单漏 `examples/ lib/`）；⑦ 只 grep 不追间接路径；⑧ 把「单 run 已接」推及并行批次 | ①② AC-5 改 A/B + C 序贯、AC-11 强制报告小节与三要素；③ AC-2 表格强制「透传点」列非空或写「无」+ 固定判定表；④ AC-5 兼容性限「是/否/待证」+ AC-6 只交裁决输入；⑤ AC-12 禁写「V4 已证 / D4 已改 / V4 作废」断言，只写「覆盖面判定 + 交 architect」；⑥ AC-1 枚举允许写集 + 显式排除列表；⑦ AC-2 要求追透传点（含 `:634/:653`）与投影读路径（`projected_tokens_consumed`）；⑧ 边界段写「不把单 run 已接推及并行批次，不涉 API 删除建议」 |
| 缺失的验收标准 | 缺：① D4 名单是否穷尽 provider 调用面（HEAD 另有 `chat_session.cpp:2087/:2256`、`node_executor.cpp:682`、`skill_interpreter.cpp:862`、`simple_orchestrator.cpp:127`、`gepa_loop.cpp:123` 等 `generate(` 调用点）② token 静默丢弃实证（不是仅投影不全）③ ProviderLLMTool 具体锚点 ④ D3 `:50`/D5 `:66` 引用判定 ⑤ Gate 3 影响判定（是/否 + 引 §9.2 原文）⑥ 报告结构化小节与可复跑三要素 ⑦ examples 树 ledger 引用口径声明（HEAD 实测 `examples/` 对 RunLedger/run_ledger 零引用，须在报告写明为何不计入生产） | AC-2 增「D4 `:59` 四类是否穷尽」行 + token 链路分级行 + ProviderLLMTool 锚点；AC-3 加 D3/D5 引用判定 + Gate 3 影响结论（是/否 + 引 §9.2）；AC-11 强制报告小节与三要素 + examples 口径；AC-12 加禁止项 |
| 边界情况 | ① 透传点数（`:403/:435` 赋值 + `:634/:653` 构造）② 读账本投影路径（`budget_controller.cpp:123-132` `projected_tokens_consumed`）③ 嵌套子引擎 `loop/run`→`loop/execute_plan`、`ProviderLLMTool` 两处装配（`:637`/`:839`）④ 公共 API 不可删 ⑤ `RunLedger` API 线程安全但核查不跑并发实验 ⑥ `docs/architecture/2026-11-27-coding-agent-objective.md` 无 §9.2/§11（防写错文件）⑦ Oracle 摘要可能与 HEAD 漂移（`agent_harness.cpp` 行号已被 E2 后移） | 全部写入「边界与夹具约束」段；AC-2 要求每条锚点 `grep -n` 实测并头部写 as-of HEAD SHA |
| 建议修改 | P0 8 条 / P1 6 条 / P2 2 条 | 全部采纳并落入本文件：P0-1..8、P1-9..14、P2-15..16 对应上表各行处置列；AC 编号 AC-1..AC-12 |

## Why

- **交付目标（单一口径，不是开放式审计）**：ADR-0096 D4 决策正文（`:59`）声称「harness、子引擎、`generate_subgraph`、ProviderLLMTool 都写入同一 **run ledger**」，
  而 as-built 接线只覆盖 harness 自身 `llm_call`；2026-12-31 又补了临时口径注对冲（ADR-0094 `:91`/`:109`）。
  两面并存 ⇒ 后续 change 按 ADR 判据时会有两套读法；Gate 3 放行评审（objective §9.2 条件 2/3 引用）也会同时读到两面。
  **本切片的交付物是「可供 architect 一次裁决的核查凭据 + 待裁决问题清单」，最终落成一条单一现行有效口径**。
- **实测事实（oracle 2026-12-31 发现，`.rddf/reviews/arch-governance-backfill-2026-12-31-review.md`；需按 HEAD 复核）**：
  - `grep -rn "admit(\|submit(" src/ pdk/ include/`（排除 `src/common/runtime/run_ledger.*` 自身与 `tests/`、`examples/`）
    仅命中 `pdk/chat_session/src/agent_harness.cpp:449`（`ledger->admit("llm_call")`）与 `:620`（`ledger->submit(...)`）；
  - `pdk/loop_agent/` 对 `run_ledger` / `RunLedger` / `SubengineBudget` / `admit(` / `submit(` 引用 **0 处**
    ⇒ 子引擎（`loop/meta_loop`、`loop/run`、`loop/execute_plan`）、`generate_subgraph`、`ProviderLLMTool`
    均**未接** RunLedger 准入/结算；
  - `RunLedger::admit(kind, SubengineBudget* child)` 的 `child` 参数（D3 父子限额真值表）生产代码**无调用方**
    （仅 `tests/test_run_ledger_truth_table.cpp`）；
  - `include/agenticdsl/tools/tool_call_executor.h:221/:403/:435`（另有 `:634/:653` 构造入口）把 `run_ledger`
    透传进 `ToolCallContext`，但全仓无 `admit`/`submit` 消费点；
  - `HarnessRunResult.tokens_used` 投影来自 `agent_harness.cpp:621-626`（`:626` = `out.tokens_used = out.input_tokens + out.output_tokens`），
    不含 meta-loop token（ADR-0094 `:80` 既有记载、`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:414-421`）。
- **为何构成「需裁决」而非只是「记一笔」**：
  - ADR-0096 V4（`:104`）已 `[x]`，但证据句围绕单次 `AgentHarness::run`+账本构造 ⇒ 对 D4 `:59` 全部调用面是否成立存疑；
  - ADR-0094 `:67`/`:80`（2026-12-23 E2 迁移注记）与 `:91`/`:109`（2026-12-31 现行口径注）互相口径不同
    （一句说「E2 后在 run scope 路径由 RunLedger 统一准入/结算与投影」，一句说「meta-loop 子引擎内层 `generate_subgraph`
    调用尚未接入 RunLedger 准入」）；
  - 另一处潜在后果：`src/modules/budget/budget_controller.cpp` 挂账本时 `record_llm_call` **不再累加 `tokens_consumed`**
    （`:98-108`）—— 若内层 provider 经 `CostTrackingDecorator::decorate_generate`（`src/common/llm/cost_tracking_decorator.cpp`）
    回调父 `BudgetController`，未接 ledger 的内层 token 可能**从所有 token 投影消失**（不只是 `tokens_used` 不含）⇒ 缺口后果须分级（仅投影不全 vs token 静默丢弃）。
- **为什么现在做**：D4 是 2026-12-21 已签批决策；临时口径注 2026-12-31 补；Gate 3 放行评审在 2027-01 临近。
  **不阻塞** T1/T2 或在飞切片；但应在 Gate 3 放行评审前给单一口径。
- **增量定位**：oracle 已发现这些事实 ⇒ 本切片不是重新考古，而是**复核 oracle 摘要与 HEAD 一致**（行号已随 E2/切片后移）+ 转成可裁决问题清单。

## What Changes

**In Scope（纯核查 + 裁决输入；本切片先不写生产代码）**：
- 逐条把 **ADR-0096 D4 `:59` 四类调用面**（harness / 子引擎 / `generate_subgraph` / `ProviderLLMTool`）对照 **as-built 接线**，
  判定「已接 / 部分接 / 未接」并给 `file:line` + 复现 `grep` 命令与输出摘要：
  - **判定表（写死）**：`已接` = 生产路径（非 `tests/`/`examples/`）存在 `admit`/`submit`（或等价记账 API）调用点且 `file:line` 可达；
    `部分接` = 仅透传 / 仅投影读 / 仅测试调用；`未接` = 生产零引用。
  - 表格固定列：`{调用面 | 判据 | admit/submit 调用点 file:line | 透传点 | 判定}`；**「透传点」列强制非空或写「无」**。
- 对 D4 其余子句给出处置：
  - `:60` 投影清单（`HarnessRunResult` / `ChatResult` / `CostTracker` 兼容视图 / 事件 / ToolUsage 聚合）逐项判「已接投影 / 仅 harness 面 / 未接」；
  - `:61`（工具链再携带 usage 不得重复收费）与 `:62`（精度四态）—— **引既有 V4 测试证据覆盖、本切片不重核**（注明 `tests/test_run_ledger_single_ledger.cpp` / `tests/test_run_ledger_precision.cpp` 对应测试名）。
- 核对 **D4 `:59` 四类是否穷尽 provider 调用面**：给出 HEAD 实测的 `->generate(` 生产调用点清单
  （至少含 `pdk/chat_session/src/agent_harness.cpp:612`、`pdk/chat_session/src/chat_session.cpp:2087/:2256`、
  `src/modules/executor/node_executor.cpp:682`、`src/modules/skill_interpreter/skill_interpreter.cpp:862`、
  `src/modules/cognitive/simple_orchestrator.cpp:127`、`src/modules/cognitive/gepa_loop.cpp:123`、
  `pdk/loop_agent/src/pdk_entry.cpp:127/:571`；以 `grep -rn -- "->generate(" src/ pdk/ include/` 实测为准），
  标注哪些在 D4 `:59` 名单内/外；**不逐一裁决**，只列出供选项 B 修订措辞时确定范围。
- 追 **间接路径**：`ToolCallContext.run_ledger` 全部透传/构造点（`tool_call_executor.h:221/:403/:435/:634/:653`）
  与投影读路径（`budget_controller.cpp:123-132` `projected_tokens_consumed`、`budget_controller.cpp:98-108` 挂账本时抑制 `tokens_consumed` 累加），
  区分「不写账本」与「读账本投影」。
- **token 静默丢失链路核查**：`CostTrackingDecorator::decorate_generate` → `budget_->record_llm_call` →
  挂账本时不再累加 `tokens_consumed`；给出**后果分级**（仅投影不全 vs token 静默丢弃），附代码链路与行号。
- **同源面只引用不裁决**：D3 `:47`/`:50`（并发/重试从同一 run ledger 原子预留；`SubengineBudget child` 无生产调用方）
  与 D5 `:66`（适用范围清单逐字列同类调用面）纳入核查表并标注「同源面 · 引用不裁决」。
- **三方矛盾**：把 ADR-0096 D4 决策正文 ↔ ADR-0094 `:67`/`:80`（2026-12-23 E2 迁移注记）与 `:91`/`:109`
  （2026-12-31 现行口径注）↔ ADR-0096 V4（`:104`）勾选证据逐句比对，**逐行三态判定**
  （`过度声称` / `已限定为 as-of 历史` / `准确`）+ 触发条件；V4 证据句**逐字摘引**后做子句级比对。
- **Gate 3 影响**：给出「该缺口是否构成 objective `.rddf/roadmap/objectives/objective-loop-runtime-hardening.md` §9.2 Gate 3
  条件 2/3 的缺口」的判定（`是`/`否` + 引 §9.2 原文），不自行改 Gate 3 条件定义。
- 产出**方向建议**（供 architect 裁决；**不替 architect 拍板**）：
  - **选项 A（改接线）**：子引擎 / `generate_subgraph` / `ProviderLLMTool` 接入同一 `RunLedger` 的 `admit`/`submit`
    （含 `SubengineBudget` 父子真值表）；评估改动面、风险；兼容性列只答「与既有 per-invocation 预算是否冲突：是/否/待证 + 证据」；
  - **选项 B（改口径）**：修订 ADR-0096 D4 决策正文（是否需 amendment / v1.2 由 architect 判）或收窄 D4 为
    「harness 自身 `llm_call` 为当前已接面，其余列 future tracker / 不可达项」，同步 V4 措辞与 ADR-0094 注记；
  - **选项 C（序贯：先 B 后另案 A）**：不是第三互斥方案，而是 B 落地后另立实现切片的时序建议。
- 产出**待裁决问题清单**（每个问题：具体问句 + 需要 architect 给什么 + 选项 A/B/C 对应后果）。
- 裁决渠道：以 `rddf feedback add adr-0096-d4-run-ledger-wiring-gap-audit --from rdd-builder --kind ac-fail --body "<5项>"` 提交
  （CLI 实测存在；`--ref-change` 视 change 是否已立）；不可用时退化为报告内「待 architect 裁决」段 + 本提案文件状态行登记。
- 方向结论后：若裁决为 A/C 的 A 段 ⇒ 由 planner 另立具名实现类 improvement（本改进提案只列候选名与前置，不预支实现 AC）。

**Out of Scope（明确不做）**：
- **零生产改动**：不改 `src/`、`pdk/`、`include/`、`tests/`、`examples/`、`lib/`、`CMakeLists.txt`；不接线、不改预算语义。
- **不改 ADR**：`docs/adr/` 零 diff（ADR-0096 D4/V4、ADR-0094 注记均属 architect 写集）；不代勾/退勾 V4；
  **不得宣称「V4 作废」「D4 已改」**（只写「覆盖面判定 + 交 architect」）。
- **不重复核既有测试覆盖**：`:61`/`:62` 引 V4 既有测试证据，不重跑/不重写。
- **不扩至 ADR-0097 / E3 / D1/D2 其余条款**；D3/D5 仅限上述子引擎面引用。
- 不删改既有测试断言、不新增 API/事件/枚举。
- 不把本切片当成 Gate 3 / T1 / T2 的新阻塞项（报告结论也不得出「须先完成本切片」式前置）。

## 关键场景

1. **D4 `:59` 四类调用面逐条判定**：harness 自身 `llm_call`（已接，`agent_harness.cpp:449/:620`）/
   子引擎 `loop/meta_loop`・`loop/run`・`loop/execute_plan`（`pdk/loop_agent` 零引用 ⇒ 未接）/
   `generate_subgraph`（未接）/ `ProviderLLMTool`（未接，锚点 `pdk_entry.cpp:60/:63/:127/:571/:637/:839/:1339`）
   ⇒ 核查表与 `grep` 输出一致，判定按固定判定表。
2. **透传 ≠ 消费**：`ToolCallContext.run_ledger` 透传/构造点（`tool_call_executor.h:221/:403/:435/:634/:653`）全列，
   消费点实测 0 ⇒ 判 `部分接` 时须说明「仅透传」。
3. **现状 V4 证据覆盖面**：读 `.rddf/reviews/loop-runtime-execution-scope-e2-verify.md` 与
   `tests/test_chat_session_llm_scope.cpp`「AC-E2-4/V4 real projections」⇒ 逐字摘引 V4 `:104` 证据句做子句级比对，
   判其是否覆盖 D4 `:59` 四类调用面；结论标注「交 architect 裁决是否改 V4 措辞」。
4. **三方矛盾逐句**：ADR-0096 D4 `:59`（都写入同一 ledger）vs ADR-0094 `:67`/`:80` E2 迁移注记 vs
   `:91`/`:109` 2026-12-31 现行口径注 ⇒ 逐行三态判定（过度声称 / as-of 历史 / 准确）。
5. **token 静默丢弃链路**：`CostTrackingDecorator::decorate_generate` → `record_llm_call` →
   `budget_controller.cpp:98-108`（挂账本时不累加 `tokens_consumed`）⇒ 若内层未接 ledger，token 可能从所有 token 投影消失；
   给出后果分级（`仅投影不全` vs `token 静默丢弃`）。
6. **D4 名单穷尽性**：列全 HEAD 的 `->generate(` 生产调用点并标 D4 `:59` 名单内/外；不作为裁决，只供选项 B 修措辞的范围依据。
7. **同源面引用**：D3 `:47`/`:50`（`SubengineBudget child` 无生产调用方但 API+单测存在，不可读成可删）与
   D5 `:66`（适用范围四类调用面）⇒ 标注「同源面 · 引用不裁决」。
8. **Gate 3 影响判定**：报告给「是否构成 §9.2 Gate 3 条件 2/3 缺口」的 `是`/`否` + 引 §9.2 原文；不新增 Gate 3 先决条件。
9. **选项表**：A（改接线）/ B（改口径）/ C（序贯：先 B 后另案 A，非互斥第三方案）；每项「改动面 / 风险 / 与既有 per-invocation 预算是否冲突（是/否/待证 + 证据）」；
   最终定夺标注「属 architect 裁决」。
10. **一次裁决备齐**：报告含「待裁决问题清单」小节（每问句 + 需 architect 给什么 + 选项后果），
   通过 `rddf feedback add` 提交（含 5 项正文）；不来回追问、不开放式审计。
11. **不越界**：`docs/adr/`、`src/`、`pdk/`、`include/`、`tests/`、`examples/`、`lib/` 零 diff；
    不改既有断言；不写「V4 已证 / D4 已改 / V4 作废」断言。
12. **切片形态**：零生产改动的纯核查/报告类切片（**省略 `**delta**`**，无 spec delta；P0 走 rdd-builder P0 既有流程，
    可选 openspec change 留审计痕迹或轻量报告直出——按 P0 既有惯例判定，不在本提案强制）。

## Acceptance Criteria

- [ ] **AC-1（范围锁 · 枚举写集）**：`<change-base>` = builder 开工基线（`git rev-parse HEAD` 实测，planner 本轮提交后）；
  `git diff --name-only <change-base> -- src/ pdk/ include/ tests/ examples/ lib/ CMakeLists.txt docs/adr/` **全空**；
  允许改动**仅限**：`.rddf/reviews/adr-0096-d4-wiring-gap-audit.md`（新核查报告）、本提案文件
  `.rddf/improvements/adr-0096-d4-run-ledger-wiring-gap-audit.md`（Status/反馈指针）、
  `.rddf/roadmap/objectives/objective-loop-runtime-hardening.md`（§11 台账 append-only +1 行）、
  `.rddf/state/.planner-handoff.json`（登记，如 P0 流程要求）、`.rddf/improvements/<this>.md` 的 `Feedback` 段（`rddf feedback add` 单写）。
- [ ] **AC-2（D4 `:59` 调用面 as-built 核查表）**：报告含 `## 核查表` 小节；每条结论三要素（`file:line` + 可复跑命令 + 精确计数）且头部写 as-of `git rev-parse HEAD` SHA；
  表格固定列 `{调用面 | 判据 | admit/submit 调用点 file:line | 透传点 | 判定}`；判定用固定三态表（已接/部分接/未接）；
  覆盖四类调用面 + 透传点全列（`tool_call_executor.h:221/:403/:435/:634/:653`）+ 投影读路径（`budget_controller.cpp:98-108`、`:123-132`）；
  `admit`/`submit` 生产调用点须与 `grep` 实测一致（当前 `agent_harness.cpp:449/:620`；如 HEAD 已变则按实测并注明差异）；
  增行「D4 `:59` 四类是否穷尽 provider 调用面」并列出 HEAD 实测 `->generate(` 生产调用点清单（名单内/外）。
- [ ] **AC-3（D4 其余子句处置 + 同源面）**：报告写 `:60` 投影清单逐项判定、`:61`/`:62` 显式声明「引 V4 既有证据不重核」（列测试名）；
  D3 `:47/:50` 与 D5 `:66` 的子引擎面入表并标「同源面 · 引用不裁决」；给出是否构成 objective §9.2 Gate 3 条件 2/3 缺口的判定（`是`/`否` + 引 §9.2 原文）。
- [ ] **AC-4（V4 覆盖面 + 三方矛盾逐行判定）**：报告含 `## 三方矛盾` 小节；逐字摘引 ADR-0096 V4 `:104` 证据句并做子句级比对 D4 `:59`；
  对 ADR-0094 `:67`/`:80`（E2 迁移注记）与 `:91`/`:109`（现行口径注）逐行三态判定（过度声称 / 已限定为 as-of 历史 / 准确）+ 触发条件；
  每条带行号；结论为「交 architect 裁决」，不含「V4 作废 / D4 已改」断言。
- [ ] **AC-5（token 静默丢失链路 + 后果分级）**：报告给出 `CostTrackingDecorator::decorate_generate` → `budget_->record_llm_call` →
  挂账本时不再累加 `tokens_consumed` 的代码链路（行号），并明确后果分级（`仅投影不全` vs `token 静默丢弃`）与证据。
- [ ] **AC-6（选项对比 + 待裁决问题清单 + feedback 提交）**：报告含 `## 选项对比` 与 `## 待裁决问题清单` 小节；
  选项 A/B + C 标「序贯（先 B 后另案 A，非互斥第三方案）」，每项给改动面 / 风险 / 与既有 per-invocation 预算是否冲突（**是/否/待证 + 证据**，不给解法）；
  经 `rddf feedback add adr-0096-d4-run-ledger-wiring-gap-audit --from rdd-builder --kind ac-fail --body "<5项>"` 提交（5 项：kind / 阻塞点 / 需要什么决策 / 已完成未完成 / 建议下一步）；
  CLI 不可用时退化为报告内「待 architect 裁决」段 + 本提案 Status 登记（写明原因）。
- [ ] **AC-7（不改实现 / 不改 ADR）**：`docs/adr/`、`src/`、`pdk/`、`include/`、`tests/`、`examples/`、`lib/` 零 diff；
  不删改既有断言；不新增 API/事件/枚举；不改 Gate 3 四条件定义。
- [ ] **AC-8（客观门禁）**：核查过程若跑测试取证 ⇒ 记录命令与 rc（并注明默认门禁口径 `-LE must_realllm`、并发走 `$HOME/.config/opencode/scripts/build-budget.sh`）；
  `python3 tools/gen-improvement-index.py --check`、`python3 tools/check_improvement_ledger.py`、`python3 tools/check_rddf_status.py` 全绿；
  未运行实现类门禁不宣称实现已验证。
- [ ] **AC-9（后续分叉）**：报告末给出依裁决结果分叉的下一步：
  A ⇒ 建议 planner 另立实现类 improvement（候选名 + 前置）；B ⇒ architect 修订 ADR-0096 D4（或 v1.2 amendment）+ 同步 V4 措辞 +
  ADR-0094 注记，objective §11 登记闭合；C ⇒ A/B 两段各列候选。本切片不预写实现 AC、不预设立项。
- [ ] **AC-10（Gate 3/T1/T2 不被阻塞）**：报告结论不得得出「须先完成本切片才可推进 Gate 3/T1/T2」式前置；
  不新增 objective §9.2 Gate 3 条件或 Gate 4 约束。
- [ ] **AC-11（报告结构）**：报告必含固定小节标题：`## 核查表`、`## 三方矛盾`、`## 选项对比`、`## 待裁决问题清单`、
  `## 边界声明`（含 examples 树 ledger 引用口径：HEAD 实测 `examples/` 对 RunLedger/run_ledger 零引用 ⇒ 不计入生产判定）、
  `## 后续分叉`；头部写 as-of HEAD SHA 与引用文件行号 as-of 说明。
- [ ] **AC-12（禁止性断言）**：报告与 objective §11 台账行**不得**出现「V4 已证（对全 D4）」「D4 已改」「V4 作废」这类断言性结论
  （可写「覆盖面判定 + 交 architect」）；不替 architect 作最终裁决；不把「API 存在」写成「已接」、不把「透传」写成「消费」；
  不把「单 run 已接」推及并行批次；不提出删除 `RunLedger::admit` 的 `SubengineBudget*` 参数等 API 删除建议
  （公共 API + `tests/test_run_ledger_truth_table.cpp` 真值表覆盖）。

## 边界与夹具约束（必须遵守）

- **只读为主**：核查阶段除报告与台账外不改仓；跑测试取证时用 `-LE must_realllm`、并发走预算脚本。
- **`grep` 口径**：排除 `src/common/runtime/run_ledger.*` 自身定义、`tests/**`、`examples/**` 的测试调用；
  `pdk/chat_session/src/chat_session.cpp:939-984` 只负责建/关账本与投影，不算 `admit/submit` 消费点。
- **间接路径必追**：`ToolCallContext.run_ledger` 不只 `tool_call_executor.h:403/:435` 赋值，还有 `:634/:653` 构造入口；
  下游消费点须实测（不得只引两行赋值就下「无消费」结论）。
- **`pdk/loop_agent` 零引用 ≠ 内层不触达账本**：`BudgetController::projected_tokens_consumed()`（`budget_controller.cpp:123-132`）读账本；
  `budget_controller.cpp:98-108` 挂账本时 `record_llm_call` 不再累加 `tokens_consumed` —— 须区分「不写账本」与「读账本投影」。
- **嵌套子引擎**：`loop/run` → `loop/execute_plan` 嵌套；`ProviderLLMTool` 两处装配（`pdk_entry.cpp:637`/`:839`，另 `:1339` 使用）⇒ 逐处给锚点。
- **API 存在 ≠ 可删**：`RunLedger::admit(kind, SubengineBudget* child)` 在公共头 `src/common/runtime/run_ledger.h:87`，`tests/test_run_ledger_truth_table.cpp` 有覆盖 ⇒ 不建议删/改 API。
- **口径注 ≠ 决策正文**：ADR-0094 `:67`/`:80` 是 2026-12-23 E2 迁移注记，`:91`/`:109` 是 2026-12-31 现行口径注（as-of 注记）；
  `:91` 的「现行口径」本身也是被核查对象（是否过度声称），不可直接当结论依据。
- **别把 V4 `[x]` 当 D4 全文已证**：V4 勾选证据须逐条读（测试名 + 断言对象）再判定覆盖面。
- **行号 as-of**：所有引用行号须 `grep -n` 实测并头部写 `git rev-parse HEAD`（oracle 摘要中的 `agent_harness.cpp:543-544` 已随 E2 后移；投影现为 `:621-626`，legacy 累加 `:633-635`）。
- **`docs/architecture/2026-11-27-coding-agent-objective.md` 无 §9.2/§11**：objective 指 `.rddf/roadmap/objectives/objective-loop-runtime-hardening.md`。
- **并发不推及**：`RunLedger` API 线程安全 ≠ 单 run 已接可推及并行批次（核查不跑并发实验 ⇒ 报告只陈述单调用点事实）。
- **裁决落点**：ADR 写集属 architect（`docs/adr/`）；本切片只写 `.rddf/reviews/` 报告（builder 侧）、`.rddf/improvements/` 本提案（planner 侧改）、objective §11 行。
- **不做开放式审计**：报告须收束到「待裁决问题清单」，不无限列举不一致；不新增范围外议题（有则列「范围外发现」一段交 planner，不自己裁决）。
- **不引入新阻塞**：不把本切片结论写成 Gate 3/T1/T2 前置。

## Capabilities

- D4「单账本、多投影」的现行有效口径从「决策正文 / 口径注 / V4 证据」三方矛盾收敛为**单一裁决口径**（交付物 = 供 architect 一次裁决的核查凭据 + 待裁决问题清单）。
- 为 Gate 3 放行评审提供可引用核查凭据（避免现场同时读到「全部写入同一 ledger」与「子引擎未接入」）。
- 把 oracle 摘要复核为 HEAD 实测事实（行号 as-of + 可复跑命令 + 精确计数），并转成可裁决问题清单（A/B/C 选项后果）。
- 若裁决为改接线（A/C）⇒ 可直接派生具名实现切片（planner）；若裁决为改口径（B）⇒ architect 有据修订 ADR-0096 D4 / V4 措辞与 ADR-0094 注记，不再依赖临时口径注对冲。

## Impact

- **改动面**：`.rddf/reviews/adr-0096-d4-wiring-gap-audit.md`（新核查报告）+ 本提案 Status/feedback 指针 + objective §11 台账行 + 可选 `.rddf/state/.planner-handoff.json` 登记。**零生产代码、零 ADR 改动、零测试改动、零 examples/lib 改动**。
- **风险**：① 只 grep 不追间接路径 ⇒ 误判「未接」；AC-2/边界段已要求追透传与投影读；② 若 V4 措辞被判定过度声称 ⇒ 可能触发 ADR-0096 V4 勾选/措辞修订（architect 写集，不在本切片）；③ 方向建议引出实现类 change（可能涉 `pdk/loop_agent`、`generate_subgraph`，风险中高）—— 本切片只列选项与前置；④ oracle 摘要行号可能已漂移（`agent_harness.cpp:543-544` → `:621-626`）⇒ 强制 as-of 实测。
- **估时**：小～中（只读核查 + 结构化报告）。
- **依赖**：oracle 发现已落 `.rddf/reviews/arch-governance-backfill-2026-12-31-review.md`；用户 2026-12-31 已选「另案立项核查 improvement」；architect 裁决为后置门（AC-6）。

## Feedback

### feedback-20261231-001

- **source**: rdd-builder
- **kind**: ac-fail
- **created_at**: 2026-12-31T09:44:13+00:00
- **ref_change**: adr-0096-d4-run-ledger-wiring-gap-audit
- **resolution**: resolved

#### Body

① kind = ac-fail（design_drift：ADR-0096 D4 决策正文 vs as-built 接线/口径冲突，需 architect 裁决；非实现 bug）
② 阻塞点：ADR-0096 D4 `:59` 正文声称 harness/子引擎/`generate_subgraph`/`ProviderLLMTool` 都写入同一 run ledger，但生产 `admit`/`submit` 仅 `pdk/chat_session/src/agent_harness.cpp:449/:620`（harness 自身 llm_call）；`pdk/loop_agent` ledger 引用 0；`generate_subgraph`（`node_executor.cpp:682`）/`ProviderLLMTool`（`pdk_entry.cpp:127`）未接；`SubengineBudget` 生产调用方 0；ADR-0094 `:67`/`:80` E2 注记与 `:91`/`:109` 现行口径注互相冲突。详见核查报告 `.rddf/reviews/adr-0096-d4-wiring-gap-audit.md`（as-of HEAD `51caccbc`）。
③ 需要什么决策：见报告 `## 待裁决问题清单` Q1–Q5 —— Q1 选 A（改接线）/ B（改口径）/ C（先 B 后另案 A）；Q2 V4 `:104` 措辞是否加限定/改；Q3 ADR-0094 `:67`/`:80` 是否同步修订；Q4 token 静默丢失链路（`cost_tracking_decorator.cpp:42` → `budget_controller.cpp:104-106` → 未 submit 内层调用）是否纳入 A 或另案；Q5 选项 B 修订时 D4 `:59` 名单穷尽性（另有未点名的 provider 调用点）。裁决后再由 planner 按 A/B/C 分叉。
④ 已完成 / 未完成：已完成 AC-1..AC-12 —— 报告（`## 核查表`/`## 三方矛盾`/`## 选项对比`/`## 待裁决问题清单`/`## 边界声明`/`## 后续分叉`）+ objective §11 台账行 + 本 feedback；未完成：architect 裁决（Q1–Q5）及裁决后的下游动作（A ⇒ planner 另立实现切片；B ⇒ architect 修订 ADR-0096 D4/V4 + ADR-0094 注记）。
⑤ 建议下一步指令草案：`切 architect，对 adr-0096-d4-run-ledger-wiring-gap-audit 的 Q1–Q5 裁决（核查报告 .rddf/reviews/adr-0096-d4-wiring-gap-audit.md）；按裁决 A/B/C 分叉并登记 objective §11；不阻塞 Gate 3 / T1 / T2`。

- **resolved_at**: 2027-01-01T02:22:05+00:00
- **resolved_by**: human