# RDDF 状态梳理与改进提案（2026-11-27）

> **触发**: 用户要求「重新梳理架构和目标，并以对齐 Pi coding agent 为目标给出新的 objective 路线图与改进提案」前的状态盘点。
> **方法**: 机器可判定优先。每条结论给出可复现命令或 `path:line`；不引用未实跑的结论。
> **范围**: `.rddf/improvements/`（78 文件）、`openspec/changes/`（active + archive）、`.rddf/roadmap/`（2 文件）、`docs/active-status.md`。
> **性质**: 只读盘点 + 处置建议。本文件不修改任何提案状态；实际状态修正按建议分批提交。

---

## 一、结论摘要

1. **78 个 improvement 里只有 6 个真 OPEN、11 个 PARTIAL**，其余为已 ship / 已关闭 / 已 gated。真正待办面比目录体量小得多。
2. **索引层已失效**：`.rddf/improvement-suggestions.md` 只登记 7/78，且其中 4 条状态与事实不符（详 §三 A 组）。
3. **状态字段不唯一**：3 个文件有重复 `## Status` 标题、7 个 Phase 7 文件用正文 `> status:`、1 个文件用裸 `## Status` 无值 —— 机器统计会漏。
4. **3 个 active OpenSpec change 都停在非标准状态**（partial-shipped / closed-but-active / docs-fixed-but-unimplemented），没有 `archive` 或 `cancelled` 的明确出口。
5. **与「对齐 Pi」相关的既有提案只有 4 条且分散**（streaming V2、UTF-8 切片、sink 生命周期、session-tree），没有统一 objective；本审计之后由新路线图接管（见 `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md`）。

---

## 二、状态分布（机器实测）

```bash
# 复现: 取每个文件首个 ## Status 行分类（见附录 A 脚本）
$ for f in .rddf/improvements/*.md; do ...; done | cut -d'|' -f1 | sort | uniq -c
```

| 状态 | 数量 | 说明 |
|------|------|------|
| ✅ SHIPPED | 38 | 已 ship 且已闭环（**36 = 脚本直读；+2 修正**：`parser-string-template-args` 因重复 `## Status` 被误分类、`harness-mutation-commit-real-llm` 因裸 `## Status` 被误分类，二者实际已 ship） |
| 🟡 PARTIAL | 11 | 部分 ship，残余子任务未完成 |
| 🔴 OPEN | 6 | 真待 ship |
| ⛔ BLOCKED | 1 | `session-tree-tui`（依赖已失效，见 §三 B2） |
| ⛔ CLOSED/SUPERSEDED/CANCELLED | 14 | 明确关闭或取代 |
| ⏸ GATED（正文 `status:`） | 7 | Phase 7 control-* |
| 🔍 FUTURE-CHANGE-TRACKER | 1 | `fork_join_dsl_migration` |
| **合计** | **78** | 38+11+6+1+14+7+1 |

> **脚本 vs 事实的差**：直接按「首个 `## Status` 行」分类会得到 36/11/6/1/16/7/1；差 2 条全部由重复/裸 `## Status` 标题造成。这正是 §三 A3 要修的问题——**分类脚本本身也会被坏格式骗**。

**真待办清单（OPEN 6 条）**：

| 提案 | 优先级 | 当前状态 | 与 Pi 对齐的关系 |
|------|--------|----------|------------------|
| `adr-0072-d1-stream-v2-true-streaming` | 🟠 P1 | 真流式未做（V1 切片回放） | **直接相关**（Pi 增量流式） |
| `fix-stream-handle-utf8-chunk-boundary` | P2 | 切片 UTF-8 边界未修 | 直接相关（流式正确性） |
| `fix-stream-handle-sink-lifecycle` | P2 | raw pointer UAF 风险 | 直接相关（流式安全） |
| `session-tree-commands` | P2 | `/tree` `/fork` `/clone` 主体未 ship | 直接相关（Pi 会话树 UX） |
| `h-d-m-transition-guard` | 🔴 | 未 ship | 无关（自进化治理） |
| `wave-3-finetune-base-model` | 🔴 | cooling-off 已过，未立项 | 无关（模型微调） |

---

## 三、逐项异常与处置建议

### A 组：索引与状态字段（影响所有统计）

| # | 异常 | 证据 | 建议动作 |
|---|------|------|----------|
| **A1** | 索引只覆盖 7/78 | `.rddf/improvement-suggestions.md` 全文件 37 行，Index 表 7 行；`grep -c '\.rddf/improvements/'` = 1 | 改为**脚本生成**（唯一写入口），或明确降级为「当前 Sprint 索引」并改标题；不要保留一个看起来全量实则 9% 的表 |
| **A2** | 索引状态与事实不符 3 条 | `harness-mutation-commit-real-llm` 标 `⚪ pending`，实际已 archive；`rsi-anti-cheat-real-llm` 标 `⚪ pending`，实际 `⛔ SUPERSEDED`；`r13-4-confidential-redaction-real-llm` 标 `⚪ pending`，实际 `⛔ SUPERSEDED` | 与 A1 一起修：索引由脚本从每个文件的 `## Status` 生成 |
| **A3** | 重复 `## Status` 标题导致分类错 | `harness-mutation-commit-real-llm.md:157`（裸 `## Status`）+ `:161`（`🔴 OPEN`）；`parser-string-template-args.md:59` + `:94`；`adr-0072-d4-env-vars-redaction.md:51` + `:153` | 每文件**只保留一个** `## Status: <emoji> <word> (<date>, <evidence>)`；补的说明移到 `### Status 说明` |
| **A4** | Phase 7 七文件状态位不在 `## Status` | `from-roadmap-phase-7-control-*.md` 首段 `> **status: GATED by ...**` | 统一为 `## Status: ⏸ GATED by Phase 7a/7b (2026-09-02)` |
| **A5** | 状态词表不闭合 | 现存：SHIPPED / PARTIAL / OPEN / CLOSED / SUPERSEDED / CANCELLED / DESCOPED / GATED / BLOCKED / FUTURE-CHANGE-TRACKER / PARTIAL-SHIPPED | 固化 8 类（见 §五 提案 R1），新增类别需在同 commit 更新词表 |

### B 组：单条状态漂移（事实错误）

| # | 提案 | 声明 | 事实 | 建议 |
|---|------|------|------|------|
| **B1** | `harness-mutation-commit-real-llm` | `🔴 OPEN`（P3 archive 待） | `openspec/changes/archive/2026-10-15-harness-mutation-commit-real-llm/` 存在；D4 等 4 commit 已 ship | 改 `✅ SHIPPED (2026-10-15, archive 已存在)` |
| **B2** | `session-tree-tui` | `⛔ BLOCKED by cli-args-cxxopts + session-tree-commands` | `cli-args-cxxopts` 已 ✅ SHIPPED（`examples/pdk_chat_demo/cli_args_parser.cpp:2,27` 已用 cxxopts） | 改为 `⛔ BLOCKED by session-tree-commands`（依赖减半），或直接并入新路线图 |
| **B3** | `from-roadmap-phase-7-control-*` | ⏸ GATED（2026-09-02） | 仍成立，但 6 个文件从未被任何索引提及 | 保留 GATED；在路线图 §非目标 里显式引用，避免重复立项 |
| **B4** | `pdk-chat-demo-followups` | `🟡 PARTIAL`，D1-D8 | D2（provider/switch 接线）在 Pi 对齐里是 P0 能力 | 抽出 D2 进新路线图 P2；其余保留 |
| **B5** | `l2-release-metrics-real-llm-drop-ratio` / `self-evolution-9-stage-*` | PARTIAL | 与 coding agent 对齐无关 | 保留，不并入新路线图；在路线图 §非目标 声明 |

### C 组：Active OpenSpec changes（3 个，均无出口）

| Change | 当前声明 | 问题 | 建议 |
|--------|----------|------|------|
| `2026-10-09-std-expected-monadic-ops` | `🟡 Partial-Shipped` + 「不 archive」 | 显式决议，但永久占用 `openspec/changes/` active 槽位，使 `active = 0` 的看板无法成立 | 二选一：① 归档为 `archive/…` 并在 proposal 写明「范围缩减为 1 refactor + 1 rename」；② 移入 `.rddf/improvements/` 作为 tracker 并从 `openspec/changes/` 删除。**建议 ②**（它不是待实施的 change） |
| `2026-10-15-env-vars-redaction-protocol` | improvement 已 `⛔ CLOSED`，change 仍 active | 状态双轨：提案关闭、change 未关闭 | `git mv` 到 `archive/` 并在 proposal 首段注明 CLOSED 理由 + 重新激活条件 |
| `2026-10-15-r13-4-real-bug-fixes` | 文档已按 Oracle B4/B5 重写，未实施 | 24h cooling-off 已过（2026-10-16T09:48Z），无立项动作 | 要么进新路线图 P3（与 coding agent 无关，建议不排），要么标注 `⏸ defer to post-Pi-alignment` 并移入 roadmap 附录 |

### D 组：看板与路线图

| # | 文档 | 问题 | 建议 |
|---|------|------|------|
| **D1** | `docs/active-status.md` | 写 `OpenSpec active = 0`，实际 3 个；写 ctest 279/279（2026-10-17），未刷新 | 把「active changes」改为**链接到脚本输出**，不写死数字；或每次 ship 同 commit 更新（已在文件头声明，但未执行） |
| **D2** | `.rddf/roadmap/2026-09-21-pre-wave3-to-wave3-execution-plan.md` | 已完成（4-Gate + Wave 3 Phase 1 全 ship） | 标 `✅ COMPLETED 2026-09-23`，从「当前」降为历史 |
| **D3** | `.rddf/roadmap/2026-10-07-post-l2-real-llm-roadmap.md` | G4 已 ship（archive 存在），G5/G6 已 superseded，G8 blocked | 同 commit 更新状态表；否则与新路线图并存会造成 3 套「下一步」 |
| **D4** | `docs/roadmap/2026-09-16-pdk-chat-demo-evolution-roadmap.md` | Master Plan 覆盖 Sprint 34-36，已完结 | 标 `✅ COMPLETED`，新 objective 由 `2026-11-27-pi-alignment-roadmap.md` 接管 |

---

## 四、与新 objective 路线图的交接

新路线图（`.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md`）**接管**以下既有提案，避免双轨：

| 既有提案 | 交接方式 |
|----------|----------|
| `adr-0072-d1-stream-v2-true-streaming` | 并入路线图 **P1-3（真实流式）** 的范围，保留原提案作为子项 |
| `fix-stream-handle-utf8-chunk-boundary` | 并入 **P1-3** 的验收条件（UTF-8 边界 case） |
| `fix-stream-handle-sink-lifecycle` | 并入 **P1-3** 的验收条件（RAII / TSan） |
| `session-tree-commands` | 并入 **P1-4（会话 UX）**；`session-tree-tui` 解除错误阻塞后同批 |
| `pdk-chat-demo-followups` D2 | 并入 **P2-2（provider 运行时切换）**；D1/D3-D5/D7/D8 留在原文件 |
| `adr-0072-d4-env-vars-redaction` | 已 CLOSED，不接管；仅归档 change |
| `h-d-m-transition-guard` / `wave-3-finetune-base-model` / `l2-*` / `self-evolution-9-stage-*` | **不接管**，保持在 `.rddf/improvements/`，路线图 §非目标 显式列出 |

---

## 五、治理改进提案（可执行，不引入新流程）

### R1 — 状态词表与写入格式（docs-only，0.5 day）

- 词表闭合为 8 类：`SHIPPED | PARTIAL | OPEN | BLOCKED | GATED | SUPERSEDED | CANCELLED | FUTURE-TRACKER`。
- 每文件**唯一** `## Status: <emoji> <word> (<date>, <one-line evidence>)`；禁止第二个 `## Status`。
- `improvement-suggestions.md` 改为脚本生成（读 78 文件首行状态），或删除 Index 表只留维护规则。

**验收**：`grep -c '^## Status' .rddf/improvements/*.md` 每文件 = 1；脚本输出计数 = 78。

### R2 — Ship 时同 commit 更新状态（流程约束，0 commit）

在 `AGENTS.md` 的 ship gate 清单加一项（与 Reverse Indicator 并列）：

> 任何 OpenSpec change archive 的同 commit，必须更新对应 `.rddf/improvements/<name>.md` 的 `## Status` 与 `.rddf/improvement-suggestions.md`（若保留）。缺失则 ship gate 不通过。

**依据**：本审计的 3 条事实错误（B1/B2/A2）全部来自「archive 了但提案没改」。

### R3 — Active change 出口规则（流程约束）

`openspec/changes/` 只允许两种状态：`待实施` 或 `实施中`。以下任一命中的 change 必须在同 Sprint 内移出 active：

- 已 ship 但决定不 archive（→ 转 `.rddf/improvements/` tracker）
- 提案已 CLOSED/SUPERSEDED（→ `archive/` + 首段注明）
- cooling-off 已过 30 天仍无实施动作（→ 标 `⏸ defer` 并移入 roadmap 附录）

**验收**：`ls openspec/changes/ | wc -l` 中非 `archive` 目录 ≤ 实际在做的 change 数。

### R4 — 看板数字去手写（0.5 day）

`docs/active-status.md` 的 ctest / active changes 数字改为「命令 + 日期」或直接链接到 `ctest -N` 输出；禁止只写数字。

---

## 附录 A：分类脚本（可复现）

```bash
cd /workspace/main/HydraForge
for f in .rddf/improvements/*.md; do
  b=$(basename "$f" .md); s=$(grep -m1 '^## Status' "$f")
  if   [ -z "$s" ] && grep -q 'status: GATED' "$f"; then echo "GATED|$b"
  elif [ -z "$s" ]; then echo "NOSTATUS|$b"
  elif echo "$s" | grep -q '✅'; then echo "SHIPPED|$b"
  elif echo "$s" | grep -q '🟡'; then echo "PARTIAL|$b"
  elif echo "$s" | grep -q '🔴'; then echo "OPEN|$b"
  elif echo "$s" | grep -q 'BLOCKED'; then echo "BLOCKED|$b"
  else echo "CLOSED|$b"; fi
done | cut -d'|' -f1 | sort | uniq -c
```

## 附录 B：本审计未做的事

- 未修改任何提案文件（处置建议需逐条执行）。
- 未验证 7 个 GATED 提案的业务价值，仅验证状态一致性。
- 未重跑 ctest（状态梳理不依赖测试结果；测试状态见 `docs/active-status.md` 与 AGENTS.md §FULL REGRESSION TEST FLOW）。
