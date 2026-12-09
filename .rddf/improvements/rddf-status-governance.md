# rddf-status-governance

**优先级**: 🔴 P0（便宜且解锁后续所有跟踪） | **来源**: `.rddf/audits/2026-11-27-rddf-status-review.md`
**阶段**: pi-alignment Phase 0 | **分类**: governance | **类型**: debt-tracking
**主题**: 状态词表闭合、单一 Status 行、索引自动生成、ship 同 commit 更新
**Baseline items**: （无；流程治理）

## Status: ✅ SHIPPED（2026-12-09，change `2026-12-09-rddf-status-vocabulary` 归档）

**实施结果**：剩余 3 项全部落地 ——
① 词表收紧到 **8 类** + 词↔emoji 绑定（作者裁决；迁移 7 份文件，旧标记零残留）；
② `AGENTS.md` 增「archive 同 commit 更新提案状态与索引」（与「生效 spec 同 commit」**并列但分属两个面**）；
③ active change 出口规则三条成文。
机械守卫：`tools/rddf_status.py`（单一真源）+ `tools/check_rddf_status.py` +
CTest `housekeeping_rddf_status` / `housekeeping_improvement_index`（各带负向对照实证）。

## 治理记录（2026-12-09）—— 逐项实测核对

原提案列 6 项。**实测后 4 项已完成、1 项前提消解、2 项仍未做**：

| # | 原提案条目 | 实测状态 | 证据 |
|---|---|:---:|---|
| **1** | 状态词表闭合 8 类 | ❌ **未做** | 实测在用 **11+ 种**：除声明的 8 类外，还有 `🟡 PARTIAL-SHIPPED`(2) / `✅ CLOSED`(1) / `⛔ CLOSED`(1) / `⛔ DESCOPED`(1)；且声明的 `FUTURE-TRACKER` 实际写成 `FUTURE-CHANGE-TRACKER`(1)。`gen-improvement-index.py --stats` 已输出 11 类计数 |
| **2** | 每文件唯一 `## Status` | ✅ **已满足** | `for f in .rddf/improvements/*.md; grep -c '^## Status:'` ⇒ **103 个文件全部恰好 1 个**（0 个重复） |
| **3** | `improvement-suggestions.md` 改脚本生成 | ✅ **已实现** | `tools/gen-improvement-index.py`（`--check` / `--stats` 均可用，`--check` 现为 OK） |
| **4** | `AGENTS.md` ship gate 增一条：archive 同 commit 必须更新对应 improvement 状态与索引 | ❌ **未落地** | `grep "improvement.*状态.*索引" AGENTS.md` = **0 命中**。⚠️ 2026-12-09 只落了「archive 与**生效 spec** 同 commit」，**不含 improvement 状态**（两者不同面） |
| **5** | active change 出口规则 | 🟡 **前提消解，规则未成文** | `ls -d openspec/changes/*/ \| grep -v archive` = **0**（原提案说的 3 个无出口 change 已全部处置）⇒ 症状消失；但「已 ship 不 archive / cooling-off 过 30 天 → defer」的**规则文本仍未写进 AGENTS.md** ⇒ 下一个无出口 change 会重演 |
| **6** | spec 基线口径 | ✅ **已完成**（change `2026-12-09-spec-baseline-promotion`） | `.gitignore` 移除 `openspec/specs/`；`tools/check_spec_baseline.py` + ctest `housekeeping_spec_baseline`；`AGENTS.md` 两条硬规则（archive 与生效 spec 同 commit / 引用 spec 前先 `git ls-files \| grep -c`）；4 个近期能力已回填（+28 Requirements）；tracked 生效 spec **28 → 120+** |

**治理时顺带修正的真漂移**（原提案 AC 点名的一项，实测确认）：
`session-tree-tui` 标 `⛔ BLOCKED by session-tree-commands`，但两个依赖均已 SHIPPED
（`session-tree-commands` 2026-12-04 / `cli-args-cxxopts` 2026-10-14），且其 change 归档 **21/21 完成**、
`--fork`/`--name` 已实现（`cli_args_parser.cpp:32-33,87-88`）⇒ 已订正为 `✅ SHIPPED`。

**治理后剩余范围（本提案现在的真实范围）**：
1. **状态词表闭合**（第 1 项）—— 需要先**裁决**目标词表：是把 `PARTIAL-SHIPPED` / `CLOSED` / `DESCOPED` 并入 8 类，
   还是把 8 类扩到 11 类？**这是政策决定，不是实现细节**（`gen-improvement-index.py` 已实际按 11 类统计）。
2. **`AGENTS.md` 的 improvement 状态同 commit 规则**（第 4 项）—— 与已落的「spec 同 commit」并列。
3. **active change 出口规则的成文**（第 5 项的规则部分）—— 症状已消失，但规则缺位。

**数字全部过期（治理时订正）**：
| 原提案写 | 实测 |
|---|---|
| `improvement-suggestions.md` 只登记 7/78 | 已脚本生成，覆盖 **103/103** |
| 脚本输出计数 = 93（78 + 11 + 4） | 实测 **103** 份 |
| `openspec/changes/` 有 3 个 active change 无出口 | **0** 个 |
| `docs/active-status.md` 写 active=0，实际 3 | 现与实际一致（0） |
| `git ls-files openspec/specs` = 28 / 目录 116 | **120+** / 120（已提升） |

**与相邻提案的边界（避免重复做）**：
- `adr-index-audit-status-alignment`（P2）管的是 **ADR 面**（`adr_relationships.py` / `doc_metrics.py`
  对 ADR 状态与日期的解析）—— **与本提案的 improvement 面是两套文件、两套工具**，互补不重叠。
  ⚠️ 但两者**共享同一个根因**（「状态由文档自述、无机械校验」）⇒ 建议**同批做**（见该提案的「建议合并批次」）。
- `rddf-status-governance` 第 6 项（spec 基线）**已独立完成** ⇒ 不再是本提案的负担。

## Why（治理后订正：只保留仍然成立的部分）

- `.rddf/improvement-suggestions.md` 只登记 7/78，且 3 条状态与事实不符。
- 3 个文件有重复 `## Status` 标题，机器分类会取错。
- 7 个 Phase 7 文件状态写在正文 `> status:`，统计脚本数不到。
- `openspec/changes/` 有 3 个 active change 无出口（partial-shipped / closed-but-active / docs-fixed-未实施）。
- `docs/active-status.md` 写 active=0，实际 3。
- **`openspec/specs/` 被 `.gitignore` 定为每机临时物**（`.gitignore:44`），实测
  `git ls-files openspec/specs | wc -l` = **28** 而目录有 **116** 项 ⇒
  「生效 spec」绝大多数**不入 git**，且归档 change 的 spec delta **从未被提升**为生效契约
  （例：Phase 4.1 MCP 已 ship 并归档，`git ls-files openspec/specs | grep -ci mcp` = **0**，
  其唯一规范文本只活在 `openspec/changes/archive/2026-12-05-phase4-mcp-client/specs/**` 里）。
  后果：① 任何「生效 spec 已锁死 X」的论据都可能是**伪前提**（critic 2026-12-07 抓到一例）；
  ② 新 change 若对未提升的能力写 `## MODIFIED Requirements`，归档时基线不存在；
  ③ 换机器/清目录即丢契约，跨会话不可复现。

后果：路线图与 ship 汇报会持续基于错误状态（本项目已发生 ≥4 次 Pattern #10 drift）。

## What Changes（治理后：只列**剩余**范围）

> 原 6 项里 2/3/6 已完成（见上方治理记录），第 5 项症状已消解。**本提案现在只剩 3 件事**。

1. **状态词表闭合 —— 先裁决再实现**。
   现状：`gen-improvement-index.py` 已按 **11 类**统计（`SHIPPED / PARTIAL-SHIPPED / PARTIAL / OPEN /
   BLOCKED / GATED / SUPERSEDED / DESCOPED / CLOSED / CANCELLED / FUTURE-CHANGE-TRACKER`），
   而原提案声明的是 **8 类**。二选一：
   - **(a) 收紧到 8 类**：把 `PARTIAL-SHIPPED` → `PARTIAL`、`CLOSED` → `CANCELLED`/`SHIPPED`、
     `DESCOPED` → `CANCELLED`、`FUTURE-CHANGE-TRACKER` → `FUTURE-TRACKER`
     ⇒ 需改约 **10 个文件**的 Status 行 + 索引脚本的映射表；
   - **(b) 扩到 11 类**：承认现状，改提案与脚本注释的「8 类」定义
     ⇒ 改 0 个文件，只改文档口径。
   > ⚠️ **必须先裁决**：这不是实现细节 —— `PARTIAL-SHIPPED`（部分 ship）与 `PARTIAL`（接口在、行为不全）
   > 语义不同，合并会丢信息。
2. **`AGENTS.md` ship gate 增加一条**：archive 同 commit **必须**更新对应 improvement 的 `## Status` 与索引。
   ⚠️ 注意与**已落地**的「archive 与**生效 spec** 同 commit」区分 —— 那条管 `openspec/specs/`，本条管 `.rddf/improvements/`。
3. **active change 出口规则成文**（原第 5 项的规则部分）：
   已 ship 不 archive → 转 improvement tracker；已关闭 → archive；cooling-off 过 30 天无动作 → 标 defer 移入 roadmap 附录。
   现状 is 0 active change ⇒ **无症状但要防复发**。

## Acceptance Criteria（治理后：只留剩余 3 项的判据）

- [x] **词表裁决已记录**，且 `gen-improvement-index.py` 的映射表与裁决一致
      （若选 (a)）或提案/脚本的「N 类」定义与实测一致（若选 (b)）。
- [x] `grep -c '^## Status' .rddf/improvements/*.md` 每文件 = 1 —— **已满足**（103/103），保留为回归判据。
- [x] `AGENTS.md` 含「archive 同 commit 必须更新对应 improvement 状态与索引」，且与
      「archive 与生效 spec 同 commit」两条**并列可分**（不混淆两个面）。
- [x] active change 出口规则已写进 `AGENTS.md`（当前 active = 0，属防复发）。
- [x] **漂移扫描有机械判据**（2026-12-09 新增，源自本提案治理时发现 `session-tree-tui` 过期阻塞）：
      能检出「状态非终态、但同名归档 change 已 100% 完成」的提案。
      ⚠️ 注意 `🟡 PARTIAL` 带 `audit verification` 的条目**可能是合法的**（capability 仍 partial
      而 change 已完成）⇒ 该扫描只能作**提示**，不得直接判错（否则会误伤 5 个合法条目）。

## 已完成项（从原 AC 移出，保留作回归基线）

- [x] 索引脚本生成（`tools/gen-improvement-index.py`；`--check` OK，覆盖 103/103）
- [x] 每文件唯一 `## Status`（103/103 恰好 1 个）
- [x] 3 个 active change 全部处置（现 active = **0**）
- [x] `docs/active-status.md` 的 active 数与实际一致（均 0）
- [x] `session-tree-tui` 的错误 blocked-by 已修正（⇒ `✅ SHIPPED`，见治理记录）
- [x] spec 基线可判定（change `2026-12-09-spec-baseline-promotion` 全量落地）

## Capabilities

- 状态可信；ship 汇报不再自欺。
- 新路线图的进度表有唯一数据源。

## Impact

- **改动面**：仅文档与一个脚本；不改生产代码。
- **风险**：批量改 78 个文件的 Status 行会产生大 diff；建议分 3 批（格式统一 / 事实修正 / active change 处置）。
- **估时**：1.5 天。
- **依赖**：无。
