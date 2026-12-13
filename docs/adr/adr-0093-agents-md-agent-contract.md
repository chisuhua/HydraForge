# ADR-0093: AGENTS.md 定位为 agent 运行时契约（不再承载流水账）

## 状态

🔍 Proposed（2026-12-13 起草；oracle 第 1 轮给出根因 R1–R7 已逐条处置，见各节 ⚠️ 标记）

## 元数据

| 项 | 值 |
|---|---|
| Status | **🔍 Proposed** |
| Date | 2026-12-13 |
| Author | HydraForge（草案由 build 会话产出，签批人 = 作者） |
| Parent | 无（新决策）。**不取代** `docs/GOVERNANCE.md` §一 的 5 层分层，但**要求**其增补 §1.6（见 D4） |
| 关联 change | 无 OpenSpec change（治理面直接实施）。已落地：`f8ab3317`（第 1 期）/ `4b2fd742`（守卫）/ `fa713c39`（第 2 期）/ `dee51e33`（第 3 期）/ `f2f994c9`（防复发）。**未落地项见 §Verification** |
| 影响 baseline | 无（Pi 能力清单 #n 不涉及文档治理） |

## 背景与问题

### 1. 实测规模（2026-12-13，按 `##` 节统计 2154 行）

| 内容块 | 行数 | 占比 | 性质 |
|---|---:|---:|---|
| 稳定契约（结构/符号/约定/构建/MCP 工具） | 224 | 10% | agent **每轮**都读 |
| ENGINEERING PATTERNS | 608 | 28% | 判据正文 |
| 操作手册 | 366 | 17% | 按需查阅 |
| **Recent Changes** | **628** | 29% | ship 流水账（62 条） |
| **散落会话记录（6 节 `## <日期>`）** | **237** | 11% | 工作日志 |

⇒ **流水账 865 行 = 40%**，每轮上下文成本全背。

### 2. 结构性原因

`docs/GOVERNANCE.md` §一 已定义 5 层，**AGENTS.md 不在其中** ⇒ 第 6 个**未受治理的落点**，
且此前无任何机械校验。

### 3. Recent Changes 是第 4 套真源（3 处已有且有守卫）

抽样 3/3（`tool-execution-update-streaming` / `l2-evolution-real-llm-provider` /
`tool-registry-read-safety`）三处齐备：commit `[Reverse Indicator]` / `openspec/changes/archive/` /
提案 `## Status:`。⇒ AGENTS.md 那份是**第 4 套且无守卫**。漂移实证：`tool-registry-read-safety`
曾标 `🔴 OPEN`，靠人工审计修回。

### 4. 迁移的硬约束：引用的两个方向

| 方向 | 数量 | 后果 |
|---|---:|---|
| **出向**：「AGENTS.md 模式 #N」 | 268 处 | 搬移必须**保留原编号**（已用索引表锚定） |
| **入向**：`AGENTS.md §X` 形式 | **214 处**，其中约 55 处已 dangling（`§Recent` 22 / `§ENGINEERING` 22 / `§FULL` 8 / `§Sprint` 3 / `§模式` 25 等） | ⚠️ **初稿完全漏量**（oracle R5）⇒ 见 §Verification 缺项 A |

### 5. 复发源不止一处

初稿把它写成「4 处文本订正」，被 oracle 判为**枚举错位**：其中 3 处是 trigger 已烧完的
历史记录，而唯一「每 Sprint 必读」的活指令源没进表 ⇒ D5 已改为 live / 历史二分。

## 决策

### D1 — AGENTS.md 的职责（闭合清单）

**承担**：① agent 每轮都要读的运行时契约（结构/符号/约定/反模式/构建/硬规则）；
② **入口索引**（指向分层的正确落点）。

**不承担**（每类都有指定落点，见 D3）：

- ship 流水账、会话工作日志
- 判据正文（→ `docs/architecture/engineering-patterns.md`）
- 操作手册正文（→ `docs/guides/testing.md`）
- 模块/测试目录专属陷阱（→ 各自的 `AGENTS.md`）
- **计数类状态快照**（`ctest N/N`、ADR 总数等 → `docs/active-status.md`）← ⚠️ 初稿缺此条（oracle R6）

### D2 — 形态：ADR 给「强度」，不给「漂移值」

三层，各司其职：

1. **规则（可判）**：有上限、**只减不增**、三条形态判据（行数 / 禁止 `## <日期>` 节 /
   `## Recent Changes` 条目数应为 0）。执行者 = `tools/check_agents_md_shape.py`
   （ctest `housekeeping_agents_md_shape`）。
2. **硬顶（本 ADR 的决策值，不随迁移订正）**：**任何时刻 ≤ 400 行**。
3. **快照（显式可漂移，非约束）**：2026-12-13 实测 **371 行**。**与脚本冲突时以脚本
   的 `MAX_LINES` 为准**，本 ADR 不因其下调而订正。

> ⚠️ **自我修正（oracle R3）**：初稿宣称「刻意不写具体行数」，正文却写了 3 处 371
> ⇒ 规则说 A、正文做 B。现改为三层：决策值是**硬顶 400**（稳定、不订正），371 明确标注为
> **可漂移快照**。既不产生元数据膨胀，读者也能看到约束强度。

### D3 — 落点路由表

| 内容 | 落点 |
|---|---|
| agent 每轮要读的契约 | `AGENTS.md` |
| ship 记录 | commit `[Reverse Indicator]` / `openspec/changes/archive/` / 提案 `## Status:` |
| 判据正文（可复用工程模式） | `docs/architecture/engineering-patterns.md` |
| 操作手册 | `docs/guides/testing.md` |
| 模块/测试目录专属陷阱 | `src/**/AGENTS.md` / `tests/AGENTS.md` |
| 会话工作日志 | `.rddf/audits/` / `.rddf/handoffs/`（**不进 AGENTS.md**） |
| 计数类状态快照 | `docs/active-status.md` |

### D4 — 分层归属：**要求** GOVERNANCE 增补 §1.6

**裁决**：AGENTS.md 属「Agent 契约层」，该层必须在 `docs/GOVERNANCE.md` §一 中可见。

**要求（由后续 change 执行，不由本 ADR 执行）**：GOVERNANCE 增补 `### 1.6 Agent 契约层`
（定位 / 合并条件 = 三判据全绿 / 数据纪律 = 不得维护状态副本），并在 `## 修订记录` 追加一行
（GOVERNANCE §五.1「Amend 而非 Replace」）。

> ⚠️ **自我修正（oracle R7）**：初稿 D4 说「不改变 GOVERNANCE」，§Verification 未完成项 5
> 又说「§一 增补一句指针」—— 两者打脸。现把未完成项 5 **并入本节**，以「要求」形态表达：
> ADR 决定方向，实施由 change 完成（这也符合 `ads/` 的既有分工）。
>
> 附：oracle 指出初稿否决方案 4 的理由**反了** —— 「不写进 GOVERNANCE 恰恰让『AGENTS.md 无归属』
> 在治理文档里继续保持」。故本 ADR 不再否决该方向，而是把它设为 D4 的要求。

### D5 — 复发源：区分「活指令」与「历史记录」

⚠️ 判据不是「几处文本」，而是「**该文本还会不会被再次执行**」。

#### D5.1 活指令源（必须订正 —— 会驱动下一次写入）

| # | 位置 | 性质 | 处理 |
|---|---|---|---|
| 1 | `scripts/sprint-closeout.sh:378` | 每 Sprint 收官提示 | ✅ **已改**（`f2f994c9`）→ 指向三处权威落点 |
| 2 | `docs/active-status.md:187` | 🔴 **追踪层活任务行**（每 Sprint 必读），动作 =「模式 #6 追加 Sprint 29 case study + Provenance」→ AGENTS.md | 删除该行（case study 已在 `engineering-patterns.md#6`） |
| 3 | `docs/active-status.md:843 / :883 / :942` | 收官注记把「`AGENTS.md` (+NN lines)」写成标准动作 | 改为「commit `[Reverse Indicator]`」 |
| 4 | `.rddf/plans/fix-tool-registry-signal-handler-shutdown.md:363` | plan 内「Step 1: Update AGENTS.md Recent Changes」 | 未执行 ⇒ 改 Step 1；已执行 ⇒ 加 D5.2 注 |
| 5 | `.rddf/state/.planner-handoff.json:17` | rdd-builder 读取，`next_phase_entry_action` 含「AGENTS.md sync」 | 改文案 |
| 6 | `.rddf/state/builder/{wave-3-finetune-base-model,l2-evolution-real-llm-provider,harness-mutation-commit-real-llm}.json` | 同上 | 改文案 |

#### D5.2 历史记录（**不改原文**，追加日期化注）

| # | 位置 | 豁免依据（见 §附.1） |
|---|---|---|
| 1 | `adr-0089-v1-3:253` §8 清单第 8 步 | trigger 已烧（ship commit 见该文件 `:322`）⇒ 记录而非指令 |
| 2 | `adr-0089-v1-4:281` §七 清单第 7 步 | 同上（`:5` = 2026-10-10 已 Approved；`:353-359` checklist 全 `[x]`） |
| 3 | `adr-0089-v1-4:343` §维护规则**表格行** | 同上；表格形式**不是**豁免判据（见 §附.1） |
| 4 | `adr-implementation-status-gap-analysis.md:16` 数据源 | 描述性 ⇒ 改指向归档文件 |
| 5 | `.rddf/improvements/` 8+ 处（全部已 SHIPPED） | **不改**（历史）；风险仅在「被当模板抄」⇒ 在 `improvement-suggestions.md` 加一句警示 |

**注的固定措辞**：

> **2026-12-13 落点退役**（ADR-0093 D5.2）：ship 记录只落 commit `[Reverse Indicator]` /
> `openspec/changes/archive/` / 提案 `## Status:` 三处；本文上述清单里的
> 「AGENTS.md Recent Changes 登记」自本日起不再执行。

⚠️ **必须写全 `ADR-0093 D5.2`，不可裸写 `D5`** —— 在 adr-0089 内部 `D5` 指它自己的决策，
裸写即跨 ADR 悬空引用（oracle R4）。

### D6 — 防复发

1. **掐断指令来源**：D5.1 全部落地后，无任何自动/半自动文本再指示写入 AGENTS.md。
2. **机械守卫**：`tools/check_agents_md_shape.py`。⚠️ 初稿的「判别力 3/3」**不覆盖 5 条语义缝隙**
   （oracle R2）：`MAX_RECENT_ENTRIES=5` 应改 **0**、只数 `- `/`* ` 前缀（有序列表/表格/裸段落不计）、
   节名正则死绑字面量（`## Changelog` 即绕过）、ratchet 只约束总量不约束构成
   ⇒ 见 §Verification 缺项 D。

## 选项对比表

| # | 选项 | 结论 | 理由 |
|---|---|---|---|
| 1 | 不治理（维持 2154 行） | ❌ 否决 | 40% 流水账；第 4 套无守卫真源，漂移已实证 |
| 2 | 一次性重写 AGENTS.md | ❌ 否决 | **一次性 diff 不可评审、无中间可验证状态**；且会同时打断 268 出向 + 214 入向引用 |
| 3 | **三期增量迁移 + ratchet 守卫** | ✅ **采纳** | 原编号保留（出向不断）+ 出向/入向可分批核查 + 每期 list 完全相等验证 + ratchet 防复发 |
| 4 | 并入 GOVERNANCE 第 6 层并重写分层 | 🔄 **改为 D4 的要求** | 初稿否决理由（「会让两份治理文档矛盾」）**反了**：不写进 GOVERNANCE 反而让「无归属」延续。⇒ 不否决，转为「要求增补 §1.6」 |
| 5 | 只加守卫、不迁移内容 | ❌ 否决 | **不解决 40% 流水账与每轮上下文成本**（不是「守卫第一天就红」—— ratchet 基线可设 2154） |
| 6 | ADR 里写死当前行数（如 ≤371） | ❌ 否决 | 与 ratchet 并存两数字；每期迁移要订正 ADR ⇒ 元数据头部膨胀 ⇒ 改为 D2 三层中的「硬顶 400」 |

## 后果 / 代价

**正面**：AGENTS.md **2154 → 371（−83%）**；三个落点各归其层；复发有机械防线。

**负面 / 代价**

- 读者多一次跳转（查模式/手册按指针进入）。接受：这些内容不是每轮都读。
- 引入**入向引用**维护面：约 55 处 `AGENTS.md §X` 已 dangling（第 1/3 期遗留）⇒ 登记为缺项 A。
- `docs/architecture/engineering-patterns.md`（758 行）与 `docs/guides/testing.md`（379 行）
  **尚无守卫** ⇒ 可能成新堆放场。初稿标为「已知残留」，oracle 判为**设计缺陷**
  （D3 表明确把内容路由到它们）⇒ 改为缺项 E，须在进 critic 前补。
- **模式索引表是 268 出向引用的唯一锚点，当前无守卫** ⇒ 缺项 C。

**风险**

- 有人不读指针直接加正文 ⇒ ratchet 红（设计意图）。
- 守卫基线靠手工下调 ⇒ 若忘记下调，ratchet 变成「允许回升」的口子。**缓解**：改为 `MAX_SLACK`
  机判（余量超阈值 ⇒ 红并提示下调），见缺项 D。
- **ratchet 只约束总量不约束构成** ⇒ 删 100 行契约 + 加 100 行流水账仍绿。**缓解**：缺项 C 的构成判据。

## Verification（可勾选验收判据）

**已完成**

- [x] `python3 tools/check_agents_md_shape.py` exit 0（371/371）
- [x] 第 2 期 609 行 / 第 3 期 365 行迁移均通过 **list 完全相等** 验证
- [x] `#16` 结构已与既有 14 个模式同构（`#### N.` + 加粗段落）⇒ 索引表 15 行 == `#### N.` **15** 个
- [x] `ctest -R housekeeping_agents_md_shape` 绿，已进入默认门禁（364 tests）
- [x] `sprint-closeout.sh:378` 已改（`f2f994c9`）

**未完成（进 critic 前的门槛项）**

- [ ] **A 入向引用**：约 55 处 dangling（`§Recent` 22 / `§ENGINEERING` 22 / `§FULL` 8 /
      `§Sprint` 3 / `§模式` 25 等）逐条改锚或指向归档
- [ ] **B AGENTS.md 自身 3 处残留**：`:228`（`ctest = 184/184` stale 计数 + dangling
      「详见 Recent Changes」）、`:229`（dangling）、`:232`（退役段标题仍在 ⇒ 与守卫
      `MAX_RECENT_ENTRIES` 联动可合法收 1–5 条）
- [ ] **C 模式索引表构成判据**：索引表编号集合 == `{1..12, 15, 16}` 且与
      `engineering-patterns.md` 的 `#### N.` 集合相等（防「删契约换行数」）
- [ ] **D 守卫 5 条语义缝隙**：`MAX_RECENT_ENTRIES` 5→**0** / 条目统计扩到有序列表与表格行 /
      节名正则加 `Ship|Changelog|Change ?Log|日志|流水` / `DATE_SECTION_RE` 放宽到 `^#{2,3}` /
      新增 `MAX_SLACK`（余量超阈值 ⇒ 提示下调基线）
- [ ] **E 多文件形态守卫**：`engineering-patterns.md` / `guides/testing.md` / `tests/AGENTS.md`
      共享「禁 `## <日期>` 节」+ per-file 上限
- [ ] **F D5 落地**：D5.1 的 6 项（除已完成的 #1）+ D5.2 的 4 处加注
- [ ] **G D4 落地**：GOVERNANCE 增补 `### 1.6 Agent 契约层` + `## 修订记录` 行

## 复审节点

- **A**：AGENTS.md 需要上调行数 ⇒ 必须先在守卫里上调 `MAX_LINES` 且注明理由，并在本 ADR 登记
  「基线上调记录」（否则 ratchet 被静默放宽）。
- **B**：`engineering-patterns.md` > 1200 行 ⇒ 评估二级拆分（按决策层/治理层/工程层）。
- **C**：任何文档想「顺手记一笔 ship 记录」⇒ 按 D3 表选落点；D3 未覆盖则先补表。
- **D**：硬顶 400 行被正当需求突破 ⇒ 走本 ADR 的修订（而非静默改守卫）。

## 附.1 — D5.2 的豁免判据（为什么表格行也能豁免）

初稿用「排版形式」（表格行 ⇒ 不豁免）作为判据，被 oracle 指出**判据选错**。正确判据两条：

1. **该行是否还规范未来行为？** — `adr-0089-v1-4:343` 的 trigger 是「本 amendment 翻牌
   Approved (post-ship)」，而它已于 2026-10-10 翻牌 ⇒ **trigger 已烧完** ⇒ 历史行。
2. **改动是否改变该 ADR 自身决策语义？** — 0089 v1.4 的决策体是 D1–D9（soft-deprecate / ABI /
   观察期）；`:343` 是**文档维护口径**，不是决策 ⇒ 不改变。

⇒ 豁免成立（只 oracle）。但**仅当采用「加注不改原文」**；原地替换原文会让人以为 0089 当年就是
这么定的 ⇒ 那属「改写已批准记录的规范口径」= 决策变更-轻（oracle → critic）。

## 附.2 — 本 ADR 对 oracle 第 1 轮意见的处置

| finding | 处置 |
|---|---|
| R1 D5 枚举错位 | ✅ D5 改为 live / 历史二分 + 扩表（新增 active-status:187 / plan / state×3） |
| R2 守卫 5 缝隙 | ⏳ 登记为缺项 D（**本轮未修**：`tools/` 不在 architect 写集） |
| R3 D2 自相矛盾 | ✅ 改为三层（规则 / 硬顶 400 / 可漂移快照） |
| R4 裸写 `D3` 跨 ADR 歧义 | ✅ D5.2 强制写全 `ADR-0093 D5.2` |
| R5 入向引用未量 | ✅ 背景 §4 补表 + 缺项 A |
| R6 AGENTS.md 3 处残留 | ✅ D1 补「计数类状态快照」+ 缺项 B |
| R7 D4 与未完成项 5 打脸 | ✅ 未完成项 5 并入 D4，以「要求」形态表达 |
| 建议 7 选项表两处措辞 | ✅ 方案 2 / 方案 5 理由已改 |
| 建议 8 逐字性不可复现 | ⏳ 登记（需把比对脚本落成 ctest） |
| 建议 10 `tests/AGENTS.md` 同类 | ✅ 缺项 E 纳入多文件守卫 |
