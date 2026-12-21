# 对齐审计：4 份 Loop 架构证据文档 + ADR 草案 vs 既有架构文档/ADR（2026-12-21）

## 结论（先回答用户的问题）

**要先做一次「有界的对齐清理」，但不必等所有历史文档清零才签 ADR。** 建议分成两层门：

1. **签批前门（blocker）**：只修/裁决会污染决策依据或造成口径冲突的内容 ——
   - ADR 草案与已签批 ADR / 实际代码的矛盾（已修 2 项，见 F1/F2）；
   - ADR-0094 的状态处置（0096/0097 的前置引用，待作者裁决）；
   - 用户三项裁决（默认翻转时间窗、父子预算同时耗尽优先级、错误码 lossless 表示方式）。
2. **实施前/随实施门（non-blocking debt）**：活跃文档的过期段落（as-built、spec、guides、快照）与历史快照归档/重写 —— 可以带 banner 先隔离，列入各实施 change 的文档同步 AC 或独立 doc-sync change；不必阻塞 ADR 签批，但**不得在实施时把过期文档当权威依据**。

原因：ADR 的价值就是解决歧义；若等 30+ 份历史文档全部重写才签批，会把架构决策拖进文档考古。相反，若不先修「已签批 ADR / 实现 / 草案」之间的硬矛盾，签出来的 ADR 会悬空或自相矛盾 —— 这类必须先修。

## 审查范围与命令

- 文件：4 份 loop 证据文档、4 份 ADR 草案（0095/0096/0097/0023 amendment）、相关架构文档（`docs/architecture/*.md`）、规范（`docs/specs/architecture.md`）、指南（`docs/guides/usage-flow-architecture.md`、`agent-collaboration-patterns.md`）、ADR（0060/0068/0090/0091/0092/0094/0023）与索引（`docs/README.md`、`docs/active-status.md`、`docs/architecture/README.md`、`docs/adr-management/relationships.md`）。
- 检索关键词：`enable_turn_loop`、`loop.*` 事件族（`loop.turn/decision/done/error`）、`loop/meta_loop`、`loop/plan_execute`、`loop/fork_join`、`max_steps`、`uncensored`、`ProviderNotConfigured`、`meta.error_code`、`error.code`、`生产桥/生产入口`、`ADR-0094`。
- 校验：`python3 tools/adr_lint.py`、`python3 tools/check_adr_status_parity.py`、`python3 tools/docs_drift_audit.py`、`python3 tools/adr_relationships.py --check`、`git diff --check`。

## 发现与处置

### 已修（签批前 blocker 类）

| ID | 严重度 | 证据 | 处置 |
|---|---|---|---|
| F1 | **签批前 blocker（ADR-0023 amendment）** | ADR-0023 §1.1 文档信封写 `{"ok":false,"error":{"code":...,"message":...}}`，但实现 `src/core/types/tool_result.h:204-221,227-265` 为 `ToolResult::error` 双写 `meta.error_code`、`to_json` 顶层 `error_code`（可选）；ADR-0023 实施调整注记已登记「§1.1 信封与实现不一致」（约 :718）。初版 amendment 直接称 `meta.error_code` 为「现有规范字段」，与 ADR-0023 原文冲突；且优先级遗漏 legacy `error.code` | 重写 ADR-0023 v1.1 amendment D1–D3/V3/V5/选项/关系：canonical wire 写入 = `meta.error_code`（无损）+ `meta.error_message`；顶层 `error_code` = 已知值 typed mirror；`error:{code,message}` 与 raw `error` 降为 legacy 读取路径（明确解决已登记不一致）；优先级 `meta.error_code` > 顶层 `error_code` > legacy `error.code` > legacy `data.error_code` > string `error`（仅消息）。同步 `loop-cleanup-plan` L-C3 与 `loop-contracts-observability` L-I6 |
| F2 | **签批前 blocker（ADR-0095）** | ADR-0095 初版 D1 写「未显式设置 `enable_turn_loop` 走 harness；显式 false 走 legacy」，但现有字段是 `bool enable_turn_loop=false`（`include/agenticdsl/pdk/chat_session.h:174`；`chat_session.cpp:142` 解析缺省 false）⇒ 无法区分「未设置」与「显式 false」，决策不可实现 | 改为可实现语义：把 `AgentConfig.enable_turn_loop` 默认值与 JSON 缺省解析**翻为 `true`**；仅 C++/配置显式 `false` 走 legacy；明确不引入 `optional<bool>` tri-state；V1 矩阵同步。清理计划 L-C1 同步 |
| F3 | SHOULD_FIX（0096/0094 关系） | ADR-0096 正文「修订 ADR-0094 D4/D6/V7」在 0094 仍 Proposed 时是悬空修订；「L-C9 随之修复」与独立小修先行冲突 | 0096 改为条件式前瞻（两者均签批后取代）；D1 允许 L-C9 独立小修先行、本文只管取消域语义与 E1 回归验收 |
| F4 | **事实冲突（Active spec）** | `docs/specs/architecture.md`：Mode C 图把 `harness.turn.start/run.done` 归 `LoopAgent` 发射（与 ADR-0090「harness 单点发射」冲突）；§9.3 表列 `loop/plan_execute, loop/fork_join` 为 loop_agent 工具（`pdk_entry.cpp` 实际注册 9 个 loop 工具，无这两个名字 —— 与 L-C8 manifest 漂移同源） | 加 2026-12-21 事实对齐注（Mode C 读作 harness turn loop；`loop.*` 已退役）；工具表改为「`loop/run`、`loop/meta_loop` 等 9 个 loop 工具（以注册表为准；manifest 对齐见 L-C8）」 |
| F5 | 过期活跃指南/快照 | `docs/guides/usage-flow-architecture.md`（2026-09-04）整篇描述旧 `ChatSession → loop/run` 3b 单路径与 `loop.*` 事件；`docs/architecture/usage-flow-issues.md` 同基线；`docs/guides/agent-collaboration-patterns.md` §2.4 事件表列旧 `loop.*`；`docs/architecture/layer-based-missing-capabilities-analysis.md`（2026-07-31 快照）含 `loop.turn/decision` 发射与 TLS provider 旧描述 | 加显式过期/退役提示 banner 并指向 `loop-architecture-2026-12.md` / ADR-0090/0068。**未重写正文**（记入下表 P1 债务） |
| F6 | 治理规则自相矛盾 | `docs/architecture/README.md` 写「ADR 状态一律引用 `adr-implementation-status-gap-analysis.md`，禁止维护状态副本表」，与 `docs/README.md` 的「各 ADR 文件状态字段 = 唯一事实源，视图层滚动更新」冲突；且后者文件自身已 2026-09-01 过期 | 改为唯一事实源 = ADR 文件 `## 状态`；视图层（active-status、README 表、relationships、gap-analysis）冲突时以 ADR 文件为准；禁止新增重复副本 |
| F7 | 机械索引过期 | `docs/adr-management/relationships.md` 未含 ADR-0095/0096/0097/0023 amendment（`adr_relationships.py --check` 退出 1） | 重新生成（119 个 ADR）；parity 检查通过 |

### 已确认无冲突 / 已在前轮修正（不重复）

- `loop/meta_loop` 桥接实现已落地但 ADR-0094 仍 🔍 Proposed：`meta-loop-architecture-2026-12.md`、`turn-loop-example-2026-12.md`、4 份新文档均已按「实现已落地 / ADR Proposed」区分；oracle/metis 前轮指出的「生产桥/生产入口」「解析错误无修复回路」已修。
- ADR-0090/0091/0092/0094/0023 的父决策引用与状态口径：未见无修订流程的冲突；0090 运行时开关承诺已在 ADR-0095 解释为「开关保留、只改默认值」。
- `max_steps`、`loop.*` 事件 grep、fork 重建（按入口取证）、`uncensored`、用量多源不得相加、`ToolCallExecutor`/Coordinator 固定 `Unknown`/`tool.error`/`nullopt` 等前轮修正仍与源码一致。
- `loop-cleanup-plan` L-C8 记录与 `docs/specs/architecture.md` 工具表同源 —— 待 manifest 修复时一并对齐。

### 未修（登记为架构/文档债务，不阻塞 ADR 签批但不能当权威依据）

| ID | 级别 | 内容 | 建议处置 |
|---|---|---|---|
| D1 | P0 签批前依赖（用户裁决） | **ADR-0094 状态**：实现已落地（commit `38d0ae04`，V1–V8 已勾），ADR 仍 🔍 Proposed；ADR-0096/0097 引用它作为前置 | 签批 0096/0097 前由作者裁决：建议 as-built 签批；若拒绝/superseded，按 0096 D5 调整迁移清单，0097 需复核 D5 关系 |
| D2 | P1（实施前同步） | `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md:89` 写「`enable_turn_loop` 默认 false、只在 harness 路径生效」；ADR-0095 签批/实施后过期 | 纳入 ADR-0095 V6 文档同步 AC；在 as-built 中更新默认值事实或标注 as-of 快照 |
| D3 | P1（文档重写） | `docs/guides/usage-flow-architecture.md`、`docs/architecture/usage-flow-issues.md`、`docs/guides/agent-collaboration-patterns.md`、`layer-based-missing-capabilities-analysis.md` 的旧 loop 路径/事件/provider 叙述（现已有 banner，但正文仍会误读） | 独立 doc-sync change：按 ADR-0090/0095 重写多轮对话主路径与事件表，或归档为历史快照（`docs/archive/`） |
| D4 | P1（既有 ADR 跨引用） | `docs/adr/adr-0060-agent-composition.md` 事件表仍是旧 `loop.*` 模型，无指向前向退役/改派的注记（ADR-0068 已记录，但 0060 自身缺少） | 按 ADR 描述性修订流程（只 oracle）加前向注记：事件契约以 ADR-0068/0090 为准 |
| D5 | P2（滚动视图） | `docs/architecture/adr-implementation-status-gap-analysis.md` 头部计数（102/82 等）与 2026-09-01 内容已大幅过期；`docs/architecture/capability-application-map-2026-08.md` v2.6（2026-09-20）未覆盖 ADR-0090/0094/0095/0096/0097 | 作为视图层更新到当前计数/能力或增加「2026-09 快照，非当前」banner；不得作为落盘决策依据 |
| D6 | P2（规范/示例） | `docs/specs/architecture.md` 仍有 2026-07 示例（如 ReactLoop 节点示例）与部分旧循环叙述，本次仅修两处直接冲突；`docs/architecture/loop-contracts-observability-2026-12.md` 的 I7/I8 等为后续方向 | 后续 spec 对齐审阅单独立项，不混入本批 ADR 签批 |
| D7 | P2（实现债，已登记在清理计划） | L-C7 两入口取证、L-C8 manifest 清理、L-C9 取消断链、`ProviderNotConfigured`/wire code 实现等 | 按 `loop-cleanup-plan-2026-12.md §四` 顺序执行；实施 change 的 AC 必须包含对应文档同步 |

## critic 第 2 轮（增量核对）

- session：`ses_d68662ec6ffeBzrzWO2vdwxc8u`
- 结论：`APPROVE` / `mergeable: yes` / `scope_exceeded: false` / **0 新增 BLOCKER / 0 SHOULD_FIX**；上一轮 3 SHOULD_FIX + 2 NITS 确认闭合。
- 唯一 NIT：`turn-loop-example-2026-12.md` 的 `data.error_code` 断言在 ADR-0023 amendment 兼容期结束后需迁移 —— 已在该文档加注（指向 amendment D4 兼容期），不构成本轮冲突。

## 建议的推进顺序（回答「是否先清理再批准/实施」）

1. **现在（签批前）**：本审计已列 blocker 修正（F1–F7 已做，critic round 2 已 `APPROVE` / 0 新增 BLOCKER）+ 作者裁决 4 项（ADR-0094 状态 + 3 项用户决策）→ 通过后即可签批 4 份 ADR 草案。**不需要先重写所有历史文档**。
2. **签批后、实施前/并行（doc-sync 门）**：处理 D2–D5 的活跃文档同步（尤其 `2026-11-30...as-built`、`docs/specs/architecture.md`、guides 重写/归档）；在默认路径翻转（ADR-0095 阶段 B）与 `loop/meta_loop` 默认暴露前必须完成，且不得引用过期文档作实现依据。
3. **实施**：按 ADR-0095/0096/0097 与清理计划 §四 的垂直切片推进；每个 change 的 AC 带入对应文档同步项（如 L-C8 对齐 spec/manifest）。
