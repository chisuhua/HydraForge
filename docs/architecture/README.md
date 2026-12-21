# docs/architecture/ — 架构工作组文档

> **定位**: ADR 的**证据输入**（工作文档，非决策本身）。架构分析、分层模型、缺失能力评估在此沉淀；
> 决策结论必须提升为 `docs/adr/` 的 ADR 才具备执行效力。治理规则见 [`../GOVERNANCE.md`](../GOVERNANCE.md) §一.5。
>
> **最后更新**: 2026-12-21 | **Owner**: Architecture Working Group

---

## 一、文档索引

| 文件 | 议题 | 状态 | Last-Verified | Update-Trigger |
|------|------|------|---------------|----------------|
| ~~`agent-as-plugin-architecture-v1.2.md`~~ → [`../specs/architecture.md`](../specs/architecture.md) | Agent-as-Plugin 五层架构规范 (L0~L4 + R1~R5) | ✅ Approved — **已晋升为 specs 契约层** (2026-07-31, D1 决议) | 2026-07-31 | 层模型变更 / 新 ADR 影响 R1~R5 |
| `agent-evolution-pipeline.md` | Agent 四阶段进化管线 (SKILL→DSL→C++→Wasm) | ✅ Approved — **ADR-0061 设计附件** (2026-07-31 D6；§八 路线图已切除, 排期归 active-status) | 2026-07-31 | ADR-0061 子项实施推进 |
| `application-layer-sota-positioning-v2.md` | 应用层 SOTA 定位分析 v2 | 🟡 Proposed | 2026-07-16 | SOTA 调研刷新 / 应用层新插件 |
| `adr-implementation-status-gap-analysis.md` | ADR 实施状态基线 (**ADR 状态权威参照**，最终以 `docs/adr/*.md` `## 状态` 为准；本表为滚动视图层) | 🔄 滚动更新 | 2026-09-01 | 任何 ADR 状态翻转 / ship gate |
| `layer-based-missing-capabilities-analysis.md` | 五层缺失能力分析 + Wave 1-4 执行计划 | ✅ v1.2.1 (数据修正版) | 2026-07-31 | Wave 1 完成 / 缺失能力 ship |
| [`2026-11-27-coding-agent-objective.md`](2026-11-27-coding-agent-objective.md) | **Pi 对齐目标与架构**（L3.5 Harness（与五层不冲突）+ 关键决策 + 非目标 + 差异能力） | ✅ Active | 2026-12-07 | 阶段目标变更 / 关键决策签批 |
| [`2026-11-30-coding-agent-phase1-as-built.md`](2026-11-30-coding-agent-phase1-as-built.md) | **Phase 1–4.2 as-built**（逐条能力 × 证据 × 遗留 + 覆盖率复算账本 + 辩论式口径变更记录） | 🔄 滚动更新 | 2026-12-07 | 任何 Phase 出口 / 能力条目状态翻转 |
| [`2026-12-04-pi-alignment-phase3-closure.md`](2026-12-04-pi-alignment-phase3-closure.md) | **Phase 3 出口判定**（四项判据 + 9 个 change + 质量债诚实登记 + 下一阶段） | ✅ 已收口 | 2026-12-07 | Phase 3 之后仅作历史参照 |
| ~~`defect-truth-table-2026-08.md`~~ → [`archive/architecture/defect-truth-table-2026-08.md`](../../archive/architecture/defect-truth-table-2026-08.md) | 架构缺陷真相表（**已归档** 2026-08-24 — 11 真实缺陷 + 3 盲点 × 代码 × ADR 真相） | ⛛ Superseded → `capability-application-map-2026-08.md` | 2026-08-24 | 历史审计追溯，不再维护 |
| `capability-application-map-2026-08.md` | 架构能力-应用地图（**32 项已 ship 能力** + 9 项 open gap + 17 类应用场景 + 23 个工程任务 T1-T22 + T26 解锁映射 + Phase 6c MetaRSI-v1 关键路径 (C2 ADR-0086 ✅ / C3 h-d-m-transition-guard unblocked / C4 harness-rsi-pilot 待填) + Oracle 评审蒸馏+自进化专题 §八） | ✅ Active (v2.6.0) | 2026-09-20 | 新增能力 ship / open gap 闭合 / 新应用类型立项 / Oracle 评审输入 / 自进化架构边界与 T14-T22 推进 / ADR-0083 状态修正 + ADR-0084 文件创建 / Sprint 24 审计闭环 5 commits (20735dc/29c5b7c/45db64f/5e0bc7c/07b81ca) / ADR-0086 v1.0+v1.1 ship 5 commits (5819f55+9deca7d+53396cf+798b6c6+886def1) |
| `self-evolution-architecture-2026-08.md` | **自进化架构 Source of Truth v1.5**（9 段闭环 + 4 支撑平面 + 3 阶段路线 + S0-S4 promotion criteria；v1.5 升档 2026-09-23 反映 11 项 ship + C2/C3/C4 + Pre-Wave3 4-Gate + Wave 3 Phase 1；**§十二 Verification Matrix** 反向指标门 (R8) + 反作弊三模式 (R9) + **§十二.9 上下文驱动约束 (R13)**） | ✅ **Approved (v1.5)** | 2026-09-23 | ADR 状态翻转 / Pre-Wave3+Wave 3 阶段 ship / "超出 v1.5 范围"立项 / 配套 harness-architecture / rsi-architecture 三方同步 / R8+R9+R13 ship gate |
| `harness-architecture-2026-09.md` | **Harness 架构 Source of Truth v1.0**（Harness 作为自进化核心变异对象的数据模型 + 装配 + 变更能力 (apply_harness_mutation) + 5-tier 守门 (Gate 0/1/2/2.5/3 + H→D) + IGenomeRegistry 持久化纵深内容；**§十二 Verification Matrix** H1-H6 红线 + 5-tier gate 反向校验 + **§十二.9 上下文驱动约束 (R13)** + trace JSONL 必含 `meta.context_id`） | ✅ **Approved (v1.0)** | 2026-09-23 | C4 / G1 / G4 后续 ship / 新 Gate tier / 新 Harness 事件 / self-evolution / rsi 同步 / R8+R9+R13 ship gate |
| `rsi-architecture-2026-09.md` | **RSI 架构 Source of Truth v1.0**（原 `rsi-three-operators-hydraforge-mapping-2026-09.md` 2026-09-18 调研 + 2026-09-23 research → architecture 升档；Harness/Data/Model 三算子叠加策略 + 5 阶段 ship 实施路径 + 2 阶段未 ship 候选立项；**§十二 Verification Matrix** R1-R4 真 RSI 三判据 + 反作弊三模式 + **§十二.9 上下文驱动约束 (R13)** + **§11.8.8 上下文驱动治理**） | ✅ **Approved (v1.0)** | 2026-09-23 | Data-RSI / Harness-RSI / Model-RSI 阶段 ship / S4 立项 / Wave 3 Phase 2 立项 / self-evolution / harness 同步 / R8+R9+R13 ship gate |
| ⚠️ **三方 SoT 基线声明**（2026-09-23 升级）：**HydraForge 自进化方向架构以 `self-evolution-architecture-2026-08.md` v1.5 + `harness-architecture-2026-09.md` v1.0 + `rsi-architecture-2026-09.md` v1.0 三方一致为 Source of Truth**。每份含 **§十一 pdk_chat_demo traceback** (静态) + **§十二 Verification Matrix** (动态判据 + 红线) + **§十二.9 上下文驱动约束** (R13 ContextRequest 触发)。任何变更任一方必须同步另外两方边界段 + AGENTS.md "Reverse Indicator Rule" commit 字段 (per Single-Developer Mode)。 | — | — | — | — |
| 📋 **SoT 治理四件套配套**: 上述 3 份 SoT + [AGENTS.md §REVERSE INDICATOR RULE](../AGENTS.md) (commit 强制 [Reverse Indicator] 段 + R13 context_ids) + [`openspec/changes/pdk-chat-demo-evolution-reference-example/`](../openspec/changes/pdk-chat-demo-evolution-reference-example/) (L2 spec R8 + R9 + **R13 ContextRequest 零 hardcode**) = Source of Truth 完整治理闭环。 | — | — | — | — |
| 📐 **L2 零 hardcode 契约** (per R13): `examples/pdk_chat_demo_evolution/` 是 reference example 入口 (UI/CLI/5-tier gate/trace JSONL), **不**是 autonomous evaluator. 任何 harness-rsi / data-rsi / model-rsi 验证 **必须** 由用户提供 ContextRequest (--context-file flag, ≥ 3 类 code/research/debug) 触发. L2 ship 时附 `examples/pdk_chat_demo_evolution/fixtures/contexts/{code,research,debug}-class-context.jsonl` 3 reference file. | — | — | — | — |
| `pdk-chat-demo-distill-source-survey-2026-08.md` | pdk_chat_demo Session JSONL 临时数据源调研（推荐 SessionWriter JSONL 而非 pdk JSON） | ✅ Active (v1.0) | 2026-08-24 | SessionWriter 升级 / D10 v1.2 ship |
| `pdk-chat-demo-distill-source-survey-2026-08.md` | pdk_chat_demo Session JSONL 临时数据源调研（推荐 SessionWriter JSONL 而非 pdk JSON） | ✅ Active (v1.0) | 2026-08-24 | SessionWriter 升级 / D10 v1.2 ship |
| `defect-fix-roadmap-2026-08.md` | 架构缺陷修复路线图（12 个 rdd-workflow 提案节点 + Mermaid 依赖图） | ✅ Active (v1.0) | 2026-08-20 | 提案 ship / Sprint 收官交叉检查 |
| `agent-orchestration-architecture-2026-08.md` | **多智能体编排架构总览**（5 层编排模型 + 5 种编排单元 + Loop×Pattern 行为矩阵 + 认知/领域协同 + 17 类应用场景映射 + LLM 编排蓝图 + 断链清单） | 🔍 Proposed (v1.5) | 2026-08-30 | 横切架构 / PDK Agent 家族 / Cognitive-Domain 协作演进（断链修复 P0 落地 / 场景智能体 P1 ship / Axis6 Phase 0+1 ship）|
| [`meta-loop-architecture-2026-12.md`](meta-loop-architecture-2026-12.md) | **Meta-loop 架构定位**（turn loop 为核心架构；meta-loop 为 turn 内正交子能力；两套 loop 对照 + 使用场景判据 + 不变量 M1–M7 + as-built 消费者盘点） | 🔍 Proposed | 2026-12-18 | `generate_subgraph` 行为/文档变更 / ADR-0090 修订 / 真实消费者落地 |
| [`turn-loop-example-2026-12.md`](turn-loop-example-2026-12.md) | **turn_loop 示例架构与验收**（turn loop + harness → `loop/meta_loop` 组合；场景矩阵 S1–S10 + AC-1..AC-14 验收判据 + as-built 装配约束） | 🔍 Proposed | 2026-12-19 | `loop/meta_loop` 桥接行为变更 / `ChatSession` 装配面变更 / 示例实现落地 |
| [`loop-architecture-2026-12.md`](loop-architecture-2026-12.md) | **Loop 体系架构梳理**（三层循环模型、启动面矩阵、组合矩阵与结构性缺口索引） | 🔍 Proposed | 2026-12-21 | loop 归属/桥接/组合契约变化；组合矩阵或缺口索引更新 |
| [`loop-cleanup-plan-2026-12.md`](loop-cleanup-plan-2026-12.md) | **Loop 结构性风险清理（P0）**（默认路径、legacy 语义陷阱、错误码、TLS provider、预算/取消/策略穿透、fork 语义、deprecated/清单漂移、`L-C9` 取消断链） | 🔍 Proposed | 2026-12-21 | `L-C1`–`L-C9` 路由裁决 / 清理项 ship / 新结构性风险发现 |
| [`loop-contracts-observability-2026-12.md`](loop-contracts-observability-2026-12.md) | **Loop 组合契约与可观测性改进（P1）**（ExecutionContext、事件/Trace/Replay、子引擎契约、meta 硬化、结构化并发、上下文/记忆、evolution 集成） | 🔍 Proposed | 2026-12-21 | `L-I1`–`L-I8` 落地/拆分；事件主题/契约变更 |
| [`sota-agent-engine-principles-2026-12.md`](sota-agent-engine-principles-2026-12.md) | **SOTA Agent 引擎原则与路线**（十条架构原则、目标参考架构、Phase 0–4 路线、指标与反模式） | 🔍 Proposed | 2026-12-21 | 架构原则/目标架构/路线图更新；Phase 出口评估 |
| `axis6-chain-workflow-architecture-2026-08.md` | **Axis6 Chain 完整工作流程架构**（双图宇宙第一性原理 + 6 阶段工作流程 + EvolutionReadinessGate + WorkflowMaterializer + GenerateSubGraph×Axis6 关系 + 7 项缺口 G1-G7） | 🔍 Proposed (v1.0) | 2026-08-31 | G1-G7 缺口修复 / ADR-0061-08 v1.1 Approved / GenerateSubGraph 断链修复 |
| [`engineering-patterns.md`](engineering-patterns.md) | **工程模式库**（根 `AGENTS.md` `## ENGINEERING PATTERNS` 迁出的判据正文，16 条模式，编号沿用原编号；ADR-0093 D3 的判据落点） | ✅ Approved（ADR-0093 2026-12-13 签批；形态守卫已在默认门禁） | 2026-12-13 | 新模式沉淀 / 模式编号变更（须同步 `AGENTS.md` 索引表与守卫 `EXPECTED_PATTERN_IDS`） |
| `multi-domain-agent-architecture.md` | **多领域智能体架构与服务协作**（Cognitive/Domain 分层 + IInteractionBus 事件驱动 + PDK 工具注册 + DSL DAG 直传） | ✅ Active (v1.0, 2026-08-30 从 `docs/guides/` 迁入) | 2026-08-30 | ADR-0020 / 0082 状态变化, 或 Cognitive-Domain 协作机制演进 |

> 归档版本（v1.0/v1.1 架构、v1 SOTA 定位）见 [`../archive/architecture/`](../archive/architecture/)。

---

## 二、文档头元数据规范（强制）

本目录每份文档头部必须包含以下四字段，缺失视为不合规：

```markdown
**生成日期**: YYYY-MM-DD
**最后验证**: YYYY-MM-DD（数据修正版 vX.Y.Z，验证命令见文末/附录）
**作者**: Architecture Working Group
**状态**: <限定词汇>
```

- **状态词汇**：✅ Approved / 🔍 Proposed / 🟡 Proposed(禁用, 用 🔍) / 🔄 滚动更新 / ⛔ Superseded。
  与 `docs/adr-management/STATUS-GLOSSARY.md` 对齐；Superseded 文档必须当 Sprint 归档至 `docs/archive/architecture/`。
- **Last-Verified 规则**：文档中所有**计数类数据**（ADR 数、ctest 数、emit 数、百分比）必须可用命令复现，
  并在文末给出验证命令表（参考 `layer-based-missing-capabilities-analysis.md` 附录 B）。
  优先使用 `python3 tools/doc_metrics.py` 输出。
- **Update-Trigger**：每份文档在索引表中声明触发更新的事件；Sprint 收官时检查 Last-Verified 距今是否超过 30 天。

---

## 三、写作与合并条件

| 项 | 要求 |
|----|------|
| 谁可以写 | 任何人（Architecture Working Group 评审） |
| 合并条件 | ① 头部四字段齐全 ② 计数数据可复现（附验证命令）③ 不与现有 ADR 结论冲突（冲突须先改 ADR） |
| 数据引用 | ADR 状态唯一事实源 = `docs/adr/*.md` 的 `## 状态` 字段；`docs/active-status.md` / `docs/README.md` / `docs/adr-management/relationships.md` / `adr-implementation-status-gap-analysis.md` 为滚动视图层（与 ADR 文件冲突时以 ADR 文件为准）；禁止新增重复状态副本表 |
| 生命周期 | 结论被 ADR 吸收 → 文档标注承接关系保留；被新分析替代 → ⛔ Superseded → 归档 |
| 审查频率 | 每月 1 次（与 GOVERNANCE.md 季审视并行，本目录单独月度档） |

---

## 四、待架构组决策清单（2026-07-31 审计产出）

| # | 决策项 | 背景 | 建议路径 |
|---|--------|------|---------|
| D1 | ~~`docs/specs/architecture.md` v2.2 处置~~ | ✅ **已决议并执行 (2026-07-31)**：采用方案①低成本变体——v2.2 归档至 `archive/specs/architecture-v2.2.md`，v1.2 晋升为 `docs/specs/architecture.md`；D1b 同步宣告"第二大脑"产品愿景归档 | 见 §五 变更记录 |
| D2 | ~~ADR-0068 (Event Emission Contract) 立项~~ | ✅ **已起草 (2026-07-31)**：[`adr-0068-event-emission-contract.md`](../adr/adr-0068-event-emission-contract.md) 🔍 Proposed — 管辖运行时生命周期事件，与 0019/0046 划界；含 22 主题 Registry + 7 幻影主题发射点 + EventBuilder + 测试契约 | 待架构组评审转 Approved |
| D3 | ~~ADR-0069 (ToolCoordinator Hook) 立项~~ | ✅ **已起草 (2026-07-31)**：[`adr-0069-tool-coordinator-hooks.md`](../adr/adr-0069-tool-coordinator-hooks.md) 🔍 Proposed — pre/post 双列表 + IToolHookRegistry L3 契约 + HookErrorPolicy；layer check/审批硬门不动 | 待架构组评审转 Approved |
| D4 | ~~ADR-0070 (DECLARE_COMMAND) 立项~~ | ✅ **已起草 (2026-07-31)**：[`adr-0070-declare-command.md`](../adr/adr-0070-declare-command.md) 🔍 Proposed — Command≠Tool 概念界定 + DECLARE_COMMAND 宏 + ICommandRegistry；shortcut 契约先行实现 defer | 待架构组评审转 Approved |
| D5 | loop_agent bypass (L4-1) 修复路径 | 分析文档建议 OpenSpec change，但 Phase 6 已决议 plan+commit 模式 | 按 Phase 6 plan+commit 修复，后补 ADR 追溯（已写入分析文档 §十三） |
| D6 | ~~`agent-evolution-pipeline.md` 定位~~ | ✅ **已决议并执行 (2026-07-31)**：选项①——保留为 ADR-0061 设计附件（✅ Approved），§八 实施路线图切除（排期归 active-status/Master Plan），双向链接补齐 | 见 §五 变更记录 |

---

## 五、变更记录

| 日期 | 变更 |
|------|------|
| 2026-07-31 | 初始化本索引（文档治理审计产出）；v1 SOTA 定位归档；元数据规范与待决策清单建立 |
| 2026-07-31 | **D1 决议执行**：v2.2 八层规范归档（`archive/specs/architecture-v2.2.md`），v1.2 晋升为 `docs/specs/architecture.md`；D1b"第二大脑"愿景归档宣告；全库 15 处引用修正 |
| 2026-07-31 | **D2/D3/D4 立项**：ADR-0068/0069/0070 草案创建（🔍 Proposed）+ 3 份改进提案注册 proposal-suggestions.md（待审查） |
| 2026-07-31 | **D6 决议执行**：`agent-evolution-pipeline.md` 保留为 ADR-0061 设计附件（✅ Approved），§八 路线图切除改指针，双向链接补齐。**D1~D6 决策清单全部关闭** |
| 2026-08-20 | 新增 `defect-truth-table-2026-08.md`（架构缺陷真相表 v1.0）：14 项缺陷与已有 ADR 全文交叉审计；识别 5 项已通过 ADR-0020/0022/0069 解决，1 项属工程债；修正 4.1/5.1/6.1 状态，合并 1.2/1.3/1.5 进 ADR-0079 v1.2 修订计划 |
| 2026-08-24 | **架构治理转型**: `defect-truth-table-2026-08.md` 归档至 `archive/architecture/`（⛛ Superseded by `capability-application-map-2026-08.md`）；新建 `capability-application-map-2026-08.md`（22 项已 ship 能力 + 9 项 open gap + A/B/C 三类应用场景矩阵 + T1-T13 工程任务解锁映射）；视角从"缺陷清单"转向"能力-应用地图"。P1-P12 + 7.1-7.3 全部 ship 后文档完成其历史使命 |
| 2026-08-24 | **v1.1 Oracle 评审输入**: `capability-application-map-2026-08.md` §八 新增 Agent 蒸馏+自进化专题（Oracle session ses_fcba5e477ffeG9wEBHVhU64J0o 识别 6 项架构层缺口 G10-G15）；§一/§二/§三/§四/§五 全部对齐 v1.1；新增 T14-T22 任务映射（E 轨工程 + R 轨研究双轨） |
| 2026-08-24 | **v1.1.2-1.1.3 任务推进**: T14 行为回归套件 ship（6 cases PASS, 183/183 ctest 0 回归, OpenSpec validate --strict PASS）；3 个新 ADR 草案（ADR-0083 IEvaluator + ADR-0080 v1.2 amendment + ADR-0061-13 蒸馏输出格式）；新建 pdk-chat-demo-distill-source-survey 调研报告（推荐 SessionWriter JSONL 作为过渡数据源） |
| 2026-09-20 | **v2.6.0 / Phase 6c MetaRSI-v1 关键路径 ship**: ADR-0086 v1.0+v1.1 ✅ Approved (2026-09-20) — `agenticdsl::evolution` 命名空间 `attribution_record.h` + `attribution_version_pair_diff.h` + `src/evolution/` (新增 `agenticdsl_evolution` 静态库) + `tests/test_credit_assignment.cpp` 12 cases / 40 assertions PASS + 4 atomic commits (5819f55 feat + 9deca7d docs ADR + 53396cf docs C3 + 798b6c6 chore archive) + merge commit `886def1`。`capability-application-map-2026-08.md` §一 +#32 (31→32 项能力, L4 12→13, v2.4+v2.5 新增行) + §六 6.1 验证附录 + ADR-0086 grep 验证命令。`self-evolution-architecture-2026-08.md` §1.3 信用分配契约 + §五 ADR-0086 行 + §七 #6 Approved 翻牌 + 头部 v1.2→v1.3。`docs/README.md` ADR 表 ADR-0086 行状态翻牌 🔍 Proposed → ✅ Approved (v1.1, 2026-09-20) + 字段扩展 (HarnessChange + kMinBaselineSamples + judge_data_freshness + GenomeVersion)。**G16 Closed, C3 h-d-m-transition-guard unblocked, C4 harness-rsi-pilot 待填**。 |
| 2026-12-21 | **Loop 体系文档组沉淀**：新增 `loop-architecture-2026-12.md`（三层循环、启动面、组合矩阵、缺口索引）、`loop-cleanup-plan-2026-12.md`（P0 结构风险 `L-C1`–`L-C9`，含 oracle 复核新增 `L-C9` 取消断链）、`loop-contracts-observability-2026-12.md`（P1 改进 `L-I1`–`L-I8`）、`sota-agent-engine-principles-2026-12.md`（SOTA 原则/路线）；均为 🔍 Proposed 证据输入，决策仍归 ADR/OpenSpec。同批 ADR-0095/0096/0097 + ADR-0023 v1.1 amendment 起草并于同日经作者签批（✅ Approved）；ADR-0094 同日 as-built 签批；对齐审计见 `.rddf/reviews/loop-doc-alignment-2026-12-21.md`。 |
