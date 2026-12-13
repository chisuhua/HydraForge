# improvement-creation-ledger-wiring

**优先级**: 🟠 P2（工具链：新建提案后的台账接线无定义 ⇒ 漏一步就让两个 housekeeping 门禁变红）
**来源**: 2026-12-13 关闭 `add-improve-format-conflict` 时拆出的本仓部分（critic B3）
**阶段**: governance | **分类**: governance | **类型**: tooling-debt
**主题**: 新建提案后「补 `## Status:` + 跑索引生成 + 更新手写表」缺单一入口
**Baseline items**: （无；流程治理）

## Status: ✅ SHIPPED（2026-12-13：守卫 `tools/check_improvement_ledger.py`（ctest
`housekeeping_improvement_ledger`）+ 入口 `tools/new-improvement.py` 均已落地；6 条 AC 全部实测通过）

## Why

本仓的提案台账是**两处写入 + 两组门禁**，而「新建一份提案」这件事目前**没有单一入口** ——
每一步都靠人记得做，漏任一步立刻让门禁变红。

### 1. 两处写入

| 落点 | 谁写 | 形态 |
|---|---|---|
| 每个提案文件的 `## Status:` 行 | **手工**（无工具） | 恰好 1 行，token ∈ 8 类白名单 |
| `.rddf/improvement-suggestions.md` 生成段（`<!-- BEGIN GENERATED INDEX -->` … `END`） | `tools/gen-improvement-index.py` | 从各提案 Status 行生成 |
| 同名文件的**手写表**（L15 起「当前路线图工作流」） | **手工** | Phase / 优先级 / Status / 主题 |

### 2. 三组门禁，每个都独立会红

- `tools/gen-improvement-index.py --check`：某提案**缺或多了** `## Status:` ⇒ **exit 2**；
  生成段与提案不一致 ⇒ exit 1。
- `tools/check_rddf_status.py`：Status 行 token 不在白名单 / emoji 与词不绑定 / 行数 ≠ 1 ⇒ 违规。
- 手写表：**零门禁**。它写的是 `🔴 OPEN` 而提案已改 `⛔ CANCELLED` 也没人拦。

### 3. 这个缺口是实测出来的，不是推测

2026-12-13 关闭 `add-improve-format-conflict` 时**立刻踩到**：
提案 `## Status:` 改成 CANCELLED 后，手写表那一行仍是 `🔴 OPEN` —— 手工同步才补上。
同一批还发现手写表里存在**过期状态**（`session-tree-tui` 原标 `⛔ BLOCKED` 实为已 ship、
`wave-3-finetune-base-model` 原标 `🔴 OPEN` 实为已归档），都与提案文件不一致。

### 4. 与上游 skill 的关系（为什么本仓必须自己解决）

上游 `add-improve` skill 的产出模板**不写 `## Status:`**（上游它自己的状态在 frontmatter `状态:`）。
⇒ 即使上游门禁被放宽到能用（已被 `add-improve-format-conflict` 的结案记录否决），
**产出的文件在本仓仍然 exit 2**。这一段只能在**本仓**解决，不能等上游。

### 后果（若不修）

新建提案的 agent 只有三种做法，都很差：
1. 忘了补 `## Status:` ⇒ `gen-improvement-index --check` exit 2；
2. 补了但忘更新手写表 ⇒ 无人发现，**台账静默漂移**（已有实际案例，见上 §1.3）；
3. 每一步都手工做对 ⇒ 依赖记忆，会话一换就丢。

## What Changes

**核心（守卫）：把「手写表覆盖」从隐式契约变成可机判。**

- 在 `tools/gen-improvement-index.py`（或新脚本 `tools/check_improvement_ledger.py`）增加一条校验：
  `.rddf/improvements/*.md` 的文件名集合 **必须** 全部出现在手写表中（或：手写表每一行的链接目标必须存在，
  且新增提案必须在手写表里有一行）。不满足 ⇒ exit ≠ 0。
- 至少要能抓住「新提案只进了生成段、没进手写表」这一形态。

**便利（入口）：一个新提案骨架生成器。**

- `tools/new-improvement.py <name> --priority <P> --topic <...>`：
  1. 按本仓 Pattern #10 头部写骨架，**含恰好一行** `## Status: ✅ SHIPPED（2026-12-13：守卫 `tools/check_improvement_ledger.py`（ctest
`housekeeping_improvement_ledger`）+ 入口 `tools/new-improvement.py` 均已落地；6 条 AC 全部实测通过）`；
  2. 跑 `tools/gen-improvement-index.py` 刷新生成段；
  3. 在手写表末尾插入一行（链接 + Status + 优先级 + 主题）。
- `AGENTS.md` 的提案创建说明指向它（文档单一真源）。

**明确不做**（边界）：

- 不碰上游 `rdd-workflow`（`add-improve` / `pre_create_brainstorm_check.sh` / 两套 SKILL.md 模板）。
  那条路已由 `add-improve-format-conflict` 结案记录否决（oracle BLOCK + critic REJECT，涉及跨仓 ADR
  修订与 CI clone 上游）。
- 不批量重写 110 份历史提案的头部格式（存量不追溯）。
- 不改手写表的既有列结构（只加「必须覆盖新提案」这一条约束）。

## Acceptance Criteria

- [x] 用 `tools/new-improvement.py` 新建一份测试提案后，
      `python3 tools/gen-improvement-index.py --check` 与 `python3 tools/check_rddf_status.py`
      **均 exit 0**，且该提案同时出现在生成段与手写表中。
- [x] **负向对照 A（守卫判别力）**：把新提案从**手写表**删掉一行（保留文件与生成段）
      ⇒ 校验必须 exit ≠ 0；还原后必须 exit 0。
      ⚠️ **判据改写（留推导）**：原判据是「把新提案从手写表删掉一行 ⇒ 校验 exit ≠ 0」，隐含「手写表覆盖**全部**提案」。实测**不成立**：111 份提案只有 15 行在手写表，非终态 25 份里 **20 份不在**（历史选择，非缺陷）⇒ 若按「全量覆盖」实施，守卫**从第一天起就红**；而「删掉本来就没进表的行」与「删掉该有的行」无法区分。
      ⇒ 改为**标记法**：`new-improvement.py` 在骨架写 `<!-- ledger-required -->`，守卫检查「带标记的提案必须在手写表」。存量不追溯（同 ratchet 惯例），但**新提案漏登记可机判** —— 这正是本 AC 的本意。
- [x] **负向对照 B（不假绿）**：骨架里删掉 `## Status:` 行 ⇒
      `gen-improvement-index.py --check` 必须 exit 2（证明新入口没有绕过既有硬契约）。
- [x] 手写表每行的链接目标都必须存在于 `.rddf/improvements/`（抓悬空链接）；实测当前 110 份基线
      并记录结果 —— 若基线本身有悬空链接，须先列出再决定是否纳入本次修复。
- [x] `AGENTS.md` 的提案创建段落指向该入口；新入口的使用说明含「三步各是什么、漏了会红在哪」。
- [x] 变更后全门禁绿：`ctest -R "housekeeping_rddf_status|housekeeping_improvement_index"`
      + 新增的 ledger 用例 + `python3 tools/adr_lint.py` + `python3 tools/docs_drift_audit.py`。

## Capabilities

- 「新建提案」从「靠记忆做对三步」变成「一条命令 + 一条机判守卫」。
- 手写表的**静默漂移**（新提案漏登记、链接悬空）从无人发现变成门禁红。
- 台账口径仍是单一真源：提案 Status 行 → 生成段（脚本）；手写表 → 被守卫要求覆盖。

## Impact

- **改动面**：`tools/gen-improvement-index.py`（或新增 `tools/check_improvement_ledger.py`）+
  新增 `tools/new-improvement.py` + `tests/CMakeLists.txt`（若把校验注册为 ctest）+
  `AGENTS.md`（指向入口）。**不改** `.rddf/improvements/*.md` 的存量头部。
- **风险**：新增「手写表必须覆盖」的守卫会让**存量漂移**立刻变红（§1.3 已实测到 3 处过期状态）。
  ⇒ 缓解：先跑一次基线统计，把**存量**问题作为同批修复列出（与 `housekeeping` 类守卫的
  「只减不增」ratchet 一致），不得靠放宽守卫绕过。
- **估时**：0.5 天（守卫 0.25 + 入口 0.2 + 基线清理 0.05）。
- **依赖**：无。与 `add-improve-format-conflict`（已 CANCELLED）是**拆分关系**，不是替代关系。
