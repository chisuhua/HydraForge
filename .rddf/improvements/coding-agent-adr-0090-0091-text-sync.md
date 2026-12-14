# coding-agent-adr-0090-0091-text-sync

**优先级**: 🟠 P1 | **来源**: ADR-0090 / ADR-0091 的 2026-11-30 Status 翻牌审稿（critic 第 2 轮 SHOULD_FIX）
**阶段**: pi-alignment Phase 1 收尾（治理面） | **分类**: governance | **类型**: chore
**主题**: ADR-0090 / ADR-0091 **决策章**里 3 处与实现现状不一致的表述 —— 修订决策文本须切 architect + 作者批准 + 24h cooling-off，故本提案只登记、不擅自改。

## Status: ✅ SHIPPED（2026-11-30：T1/T2/T3 全部闭合；T1 的裁决结论 = 裁决为否，见 ADR-0090「修订记录 2026-11-30」）

> **收尾**（2026-11-30）：T2/T3 随 commit `cd9013f` 落地；T1 先对齐为「延后裁决」（commit `cd9013f`），
> 随后由作者裁决 **C（不落 transcript）** 并写入 ADR-0090 §二.6（commit `f662225`，含三条理由 + 机判守卫指针 + 决策变更留痕）。
> 承接载体 `coding-agent-harness-transcript-topics` 已 ✅ CLOSED；D 条另立 `coding-agent-transcript-enablement`。（已登记：coding-agent-transcript-enablement）
> 本提案的 AC（含「Status 转 ✅ SHIPPED」）全部满足。

> **2026-11-30 收尾记录**：T2（`entry_tool` 归属订正）与 T3（ADR-0091 V10 载体表述）已随 commit `cd9013f` 落地，
> 审稿链见 `.rddf/reviews/adr-0090.md` §六 / `.rddf/reviews/adr-0091.md` §八（oracle 首轮 REJECT 的 4 项已闭环）。
> **T1 只能算「文本对齐」**：ADR-0090 §七.2 已按 §二.6 改为「延后裁决」，但**裁决本身**（`harness.*` 是否落盘 transcript）
> 是一次行为变更，已按 oracle 建议转入独立承接载体 `coding-agent-harness-transcript-topics`（🔴 OPEN）⇒
> 本提案**不按 SHIPPED 关闭**（AC 原「三项完成即 SHIPPED」按 oracle 意见修正为「T1 文本对齐 + 载体建立后才 SHIPPED」，
> 现已满足）；待裁决落定后由该载体收尾。

> **来源链路**：2026-11-30 ADR 状态翻牌（❌ Not Implemented → 🟡 Partial）批次的审稿链：
> oracle 第 1 轮 APPROVE → critic 第 1 轮 REJECT（1 BLOCKER + 7 SHOULD_FIX + 5 NIT）→ critic 第 2 轮
> APPROVE_WITH_CONDITIONS（0 BLOCKER + 4 SHOULD_FIX + 3 NIT）。留痕：`.rddf/reviews/adr-0091.md` §七。
>
> **为什么是独立提案而不是本批直接改**：3 处待改全部落在 **ADR 决策章**（§二 / §七），而本批的授权是
> 「**决策内容一字未改**」⇒ 改它们 = 决策变更，须切 architect + 作者批准 + 24h cooling-off。

## Why

翻牌批次的策略是「不改决策文本，只做事实登记 + 勾选兑现 + 把矛盾登记为待办」。但**待办没有载体**：
3 项待办只以散文形式写在 ADR 的「实现现状」小节与审稿记录里，`.rddf/improvements/` 下无对应条目
⇒ 排期层看不到它们 ⇒ 同一策略下产生新的漂移形态（AGENTS.md 模式 #10）。

## What Changes

3 项独立待办（**各自可独立完成，互不依赖**）：

| # | 位置 | 现状 | 要改成什么 | 触发条件 |
|---|------|------|------------|----------|
| **T1** | ADR-0090 §二.6（`:134`）与 §七.2（`:282`） | §二.6 写「**不要动** `session_writer` 白名单，`harness.*` 是否落盘 transcript **另行裁决**，本 ADR 不要求」；§七.2 却列一行「session transcript topic 白名单 ⇒ **同步新 topic**」⇒ **同一份 ADR 内部自相矛盾** | 二者对齐（要么删 §七.2 那行，要么把它改写为「延后裁决，另立 change」）—— **属决策章修订** | 需要一次「transcript 是否记录 harness.* 主题」的**独立裁决**（会改变 session transcript 内容 ⇒ 行为变更，需同步 `session_writer.cpp` + 回归） |（已登记：本提案 T1 裁决 = 否，见 ADR-0090 修订记录 2026-11-30）
| **T2** | ADR-0090 §二.11（`:160`）+ §七.2（`:284`） | §二.11 写「ADR-0082 目前搁置」，§七.2 写「ADR-0082 搁置中」；而 ADR-0082 实为 **✅ Approved**（2026-08-21）⇒ **状态误述**；且 ADR-0082 全文 0 次提及 `entry_tool`（该契约的真实落点是 `include/agenticdsl/pdk/manifest.h:38` + `src/modules/pdk/manifest_validator.cpp:227-236`）⇒ **归属误判** | 把「ADR-0082 搁置中」改为准确表述（状态 + 归属），并把 `entry_tool` 修订的真实归属写清 | 低风险（纯事实订正），但仍属决策章 ⇒ 走 architect + 作者批准 + cooling-off |
| **T3** | ADR-0091 §二.5（`:135-136`） | §二.5 把声明集载体钉死在 `AgentConfig::tools`（「该结构**必须**能表达『暴露哪些 + deferred/hidden』，与 tiering 的活动集是**同一个数据结构**」+「1.4 再收窄 … 把**该结构**扩为可表达 deferred/hidden」）；而 1.4 的实际落点是 `ToolMetadata::exposure`（4 档）+ `ToolExposurePolicy` + `HarnessConfig::tools`（`chat_session.cpp:315` 把 `agent_cfg.tools` 拷进 `hcfg.tools`） | §二.5 加一行**就地指针**（指向 §五 V10 的事实订正）+ 把 V10 勾选项正文改成实际载体表述。**注意**：功能要求与「同一来源」性质实际成立（活动集唯一来源仍是 `AgentConfig::tools`，经 `:315` 拷贝）⇒ 这不是决策反转，是**载体表述订正** | 低风险（同 T2 的流程） |

## Acceptance Criteria

- [x] T1/T2/T3 各有一条决策章修订记录（作者批准 + 24h cooling-off 的审计留痕）。
  > **2026-11-30**：作者批准 = 用户指令「切 architect 处理 T1/T2/T3」，并**明确覆盖 24h cooling-off**；
  > 留痕见 commit `cd9013f` 与 `.rddf/reviews/adr-0090.md` §六 / `.rddf/reviews/adr-0091.md` §八。
  > ⚠️ **T1 只闭环了「文本对齐」**：裁决（`harness.*` 是否落盘）转入 `coding-agent-harness-transcript-topics`。
- [x] 修订后 `docs/adr/adr-0090-*.md` 与 `adr-0091-*.md` 内部不再有「§二 与 §七.2 互相矛盾」的表述。
- [x] ADR-0091 §五 V10 的勾选正文与实际载体一致（不再字面写 `AgentConfig::tools` 能表达 deferred/hidden）。
- [x] `python3 tools/adr_lint.py` / `python3 tools/docs_drift_audit.py` 仍全绿（2026-11-30 实测）。
- [x] 本提案的 `## Status` 在全部 3 项完成后转 ✅ SHIPPED（per AGENTS.md 模式 #10）。
  > **2026-11-30 已勾**：T1 的裁决已由作者落定（C = 不落盘，ADR-0090 §二.6 + 修订记录），T2/T3 已 ship ⇒ 三项全闭。

## Capabilities

- 治理面：让「不改决策、只登记待办」这个策略**有排期层载体**，避免待办消失在散文里。
- ADR-0091 §二.5 的载体表述与实现对齐后，读者不必交叉查 §五 与 §二才能判断声明集来源。

## Impact

- **改动面**：`docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md`、`docs/adr/adr-0091-native-tool-calling-protocol.md`（仅 §二 / §五 / §七 的表述）。
- **兼容性**：零代码改动（T1 若被裁决为「同步新 topic」则例外 —— 那是行为变更，单独立项）。
- **估时**：T2 + T3 各 0.5 天（纯文档 + 审稿流程）；T1 取决于裁决结论（可能需要 1 天实现 + 回归）。
- **依赖**：无（可独立于任何 Phase 推进）。
