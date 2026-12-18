# ADR-0093: AGENTS.md 定位为 agent 运行时契约（不再承载流水账）

## 状态

✅ Approved（**作者 2026-12-13 签批**）。审稿链：oracle 1 轮（R1–R7 全处置）→ critic 2 轮（第 1 轮 REJECT 5 BLOCKER 全闭；第 2 轮 **APPROVE_WITH_CONDITIONS，0 BLOCKER**）。明细见 [`.rddf/reviews/adr-0093.md`](../../.rddf/reviews/adr-0093.md)。
**口径**：Approved 指 **D1–D7 已全部落地**；§Verification 末尾 3 个未勾项是 D1–D7 **之外**的登记项。

## 元数据

| 项 | 值 |
|---|---|
| Status | **✅ Approved**（作者 2026-12-13 签批） |
| Date | 2026-12-13 |
| Author | HydraForge（草案由 build 会话产出，签批人 = 作者） |
| Parent | 无（新决策）。**不取代** `docs/GOVERNANCE.md` §一 的 5 层分层，但**要求**其增补 §1.6（见 D4） |
| 关联 change | 无 OpenSpec change（治理面直接实施）。已落地：`f8ab3317`（第 1 期）/ `4b2fd742`+`9ca4ce57`（守卫）/ `fa713c39`（第 2 期）/ `dee51e33`（第 3 期）/ `f2f994c9`（提防复发）/ `113ff834`+`97fe7f16`（本 ADR + 门槛整改）/ `52790dad`（D5 活指令源）。**未落地项见 §Verification 与 `.rddf/reviews/adr-0093.md` §4** |
| 影响 baseline | 无（Pi 能力清单 #n 不涉及文档治理） |
| Tracking | ⏳ tracking: shipped —— D1–D7 已全部落地（逐 commit 见上行「已落地」清单）；**不用** `代码 ship: N/A (docs-only)`，因为本 ADR 的产物（守卫 + GOVERNANCE §1.6）是真实施 |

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

### 2–3. 结构性原因：它不在既定分层里，且那份流水账是第 4 套真源

`docs/GOVERNANCE.md` §一 已定义 5 层，**AGENTS.md 不在其中** ⇒ 第 6 个**未受治理的落点**，
此前无任何机械校验。而 ship 记录的权威落点**已存在三处且有守卫**（commit `[Reverse Indicator]` /
`openspec/changes/archive/` / 提案 `## Status:`，抽样 3/3 齐备）⇒ AGENTS.md 那份是**第 4 套且无守卫**，
必然漂移（实证：`tool-registry-read-safety` 曾标 `🔴 OPEN`，靠人工审计修回）。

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

1. **规则（可判）**：有上限、**只减不增**，判据见 D6（此处不复述条数以免与实现漂移）。
   执行者 = `tools/check_agents_md_shape.py`（ctest `housekeeping_agents_md_shape`）。
2. **硬顶（本 ADR 的决策值，不随迁移订正）**：**任何时刻 ≤ 400 行**。
3. **快照（显式可漂移，非约束）**：2026-12-13 实测 **363 行**。**与脚本冲突时以脚本
   的 `TARGETS` 为准**，本 ADR 不因其下调而订正。

> 硬顶与快照的分工：硬顶是**决策值**（不随迁移订正 ⇒ 不产生元数据膨胀）；快照随治理推进
> 变化，故显式标注「可漂移、冲突以脚本为准」，避免读者把它当约束。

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

**决策**：GOVERNANCE 增补 `### 1.6 Agent 契约层`（定位 / 合并条件 = 守卫判据全绿，判据见 D6 /
数据纪律 = 不得维护状态副本），并在 `## 修订记录` 追加一行（GOVERNANCE §五.1「Amend 而非 Replace」）。

**执行状态**：**已落地**（2026-12-13，`97fe7f16`）。本 ADR 记录决策，实际写入 GOVERNANCE
由同一治理批次完成 —— 这是 §1.6 与 §1.5 形态一致、5 层流水线图未改动的原因：
走的是 GOVERNANCE §五.2「关键变更走 ADR」+ §五.1「Amend 而非 Replace」的本来路径，
**不是** ADR 单方面重定义分层结构。

### D5 — 复发源：区分「活指令」与「历史记录」

⚠️ 判据不是「几处文本」，而是「**该文本还会不会被再次执行**」。

#### D5.1 活指令源（必须订正 —— 会驱动下一次写入）

| # | 位置 | 性质 | 处理 |
|---|---|---|---|
| 1 | `scripts/sprint-closeout.sh:378` | 每 Sprint 收官提示（**唯一自动触发者**） | ✅ 已改指向三处权威落点（`f2f994c9`） |
| 2 | `docs/active-status.md:187` | 🔴 **追踪层活任务行**（每 Sprint 必读），动作 =「模式 #6 追加 Sprint 29 case study + Provenance」→ AGENTS.md | ✅ 改指 `engineering-patterns.md` §6（`97fe7f16`） |
| 3 | `.rddf/plans/{chat-async-io-queue-infra:399, fix-tool-registry-signal-handler-shutdown:363}` | plan 内 `[ ] Step 1: Update AGENTS.md [Recent Changes]` | ✅ 加注「本 Step 不再执行」（`52790dad`） |
| 4 | `.rddf/plans/wave-3-finetune-base-model.md` 的表格行 / Step 9 标题 / Step 9.4 | 三处「AGENTS.md Recent Changes 条目」 | ✅ 划掉 + 加注（`52790dad`） |
| 5 | `.rddf/state/builder/{wave-3-finetune-base-model,consolidate-loop-phases-to-shared-helpers,l2-evolution-t6-archive-2026-09-28}.json` | 机器读的状态文本（`next_phase_entry_action` / `tdd_5step_structure` / `action` / `Mi1`）含「AGENTS.md sync」 | ✅ 改文案（`52790dad`，`json.loads` 校验合法） |

> ⚠️ 点名的 `.rddf/state/.planner-handoff.json:17` 经复核**不属活指令**：该文件无
> `next_phase_entry_action` 字段；`:17` 是 `proposals_archived[0].ship_commits[]` 里的
> commit subject ⇒ 归 D5.2（历史记录）。
>
> 表外另 2 处已处理/已执行、未单列：`decisions/2026-10-14-parser-string-template-args-shipped.md:75`（已加注退役）、`builder/l2-evolution-a3-tsan-instructions.md:57`（对应写入已由 `b1fbda2b` 完成）。
>
> **上游 vs 本仓的边界**：本表全部为**本仓可写**文件（`.gitignore` 明示
> `.rddf/state/builder/` intentionally tracked）⇒ 已就地处理。**上游模板**
> （`skills/rdd-builder/**` 的 `next_phase_entry_action` 生成逻辑）**本仓无写权** ⇒
> 新建 change 时仍可能生成含「AGENTS.md sync」的 next action，需在上游侧改（登记于
> `.rddf/reviews/adr-0093.md` §4）。

#### D5.2 历史记录（**不改写原文**；按行分别是「加日期化注 / 改指向 / 加警示」）

| # | 位置 | 豁免依据（见 §附.1） |
|---|---|---|
| 1 | `adr-0089-v1-3:253` §8 清单第 8 步 | trigger 已烧（ship commit 见该文件 `:322`）⇒ 记录而非指令 |
| 2 | `adr-0089-v1-4:281` §七 清单第 7 步 | 同上（`:5` = 2026-10-10 已 Approved；`:353-359` checklist 全 `[x]`） |
| 3 | `adr-0089-v1-4:343` §维护规则**表格行** | 同上；表格形式**不是**豁免判据（见 §附.1） |
| 4 | `docs/active-status.md:843 / :883 / :942` | 收官表的「文件变更」列记录的是**历史 commit 实际改了什么**（如 `5173193` 确实改 `AGENTS.md` +18 行）⇒ 改它等于否认当时做过 |
| 5 | `adr-implementation-status-gap-analysis.md:16` 数据源 | 描述性 ⇒ 改指向归档文件 |
| 6 | `.rddf/improvements/` 8+ 处（全部已 SHIPPED） | **不改**（历史）；风险仅在「被当模板抄」⇒ 在 `improvement-suggestions.md` 加一句警示 |

**注的固定措辞**：

> **2026-12-13 落点退役**（ADR-0093 D5.2）：ship 记录只落 commit `[Reverse Indicator]` /
> `openspec/changes/archive/` / 提案 `## Status:` 三处；本文上述清单里的
> 「AGENTS.md Recent Changes 登记」自本日起不再执行。

⚠️ **必须写全 `ADR-0093 D5.2`，不可裸写 `D5`** —— 在 adr-0089 内部 `D5` 指它自己的决策，
裸写即跨 ADR 悬空引用（oracle R4）。

### D6 — 防复发

1. **掐断指令来源**：**D5.1 所列活指令源已清零**（逐行标 commit）。边界：`.rddf/state/builder/*.json`
   里仍有**已完成的执行记录**（见 §Verification 仍待办 1）。**防复发非穷尽式** —— 别名表是有限
   枚举（`## Change History` / `## Journal` / `###` 级标题不命中）⇒ 新增别名须同步。
2. **机械守卫**：`tools/check_agents_md_shape.py`，覆盖 8 个路由落点，五条判据：
   ① 行数 ratchet（cap 另受 `CEILINGS` 硬顶约束 —— 改常量不能越过 400）；② 禁 `##`–`####`
   级 `<日期>` 节与 Changelog/Ship Log/日志/流水账等别名（大小写不敏感）；③ 退役段必须是
   **纯指针**（非 blockquote 行数 = 0，列表/表格/裸段落全计）；④ 模式索引表与正文 `#### N.`
   的编号**多重集**一致（防删契约换行数、防删重复编号一份）；⑤ `MAX_SLACK` 提示基线下调。

> **2026-12-13 加注（原文不改写）**：上面第 1 条括号里点名的三个缺口
> （`## Change History` / `## Journal` / `###` 级标题）**已堵上** ——
> `tools/check_agents_md_shape.py` 的 `LOGBOOK_SECTION_RE` 改为覆盖 `##`–`####` 四级，
> 别名补 `Change ?Log` / `Change ?History` / `Journal` / `变更历史`。
> 「防复发非穷尽式」这一**声明本身不变** —— 别名表仍是有限枚举，新增别名须同步。
> 同日加注：上面第 2 条的「8 个路由落点 / 五条判据」是当时的快照；现状为
> **10 个落点 / 29 份文件 / 六条判据**（新增判据 ⑦ = D3 的两个会话记录落点
> `.rddf/audits/` + `.rddf/handoffs/` 纳入守卫）。**以脚本的 `TARGETS` / `LOG_DIRS` 为准**
> （同 D2「不复述条数以免漂移」的分工）。

### D7 — 回滚路径

| 决策 | 触发条件（何时回滚） | 撤销顺序 | 不可回滚项 |
|---|---|---|---|
| **D2 硬顶 400 + ratchet**（已进默认 ctest 门禁，事故期会挡人不挡事） | 某个仓的**合法**内容增长被误挡（新增必要契约段后仍需 > 400 行），或历史上调后无法下调回来 | ① 在 `CEILINGS` 上调该文件硬顶并**注明理由**；② 把 `TARGETS` 下调到实测值；③ 在 `.rddf/reviews/adr-0093.md` §5「基线上调记录」登记一行 —— **①②③ 三步必须同 commit** | 已归档的 `docs/archive/AGENTS-md-worklog-2026.md`（数据已迁走，回滚不会把它搬回 AGENTS.md） |
| **D3 落点路由**（判据正文在 `engineering-patterns.md`、手册在 `guides/testing.md`） | 分发形态要求单文件（例如制品/离线包只带 AGENTS.md），或模式库需整体回迁 | 把 `#### N.` 正文搬回 AGENTS.md，并把索引表方向反转（AGENTS.md 变正文、`engineering-patterns.md` 变指针）；**搬回时编号不得重排** | **`#5` 重复 / `#13`,`#14` 空缺 / `#16` 编号本身** —— 268 处「模式 #N」出向引用依赖它们，回迁亦须保号 |
| **D1「不承担计数类状态副本」** | 出现只读 AGENTS.md 的消费者（外部 agent / 制品），拿不到 `active-status.md` | 在 AGENTS.md 恢复计数副本，且**必须同时**在 `docs/active-status.md` 标注「副本位置 + 权威值仍在 `ctest -N`」 | 无（纯副本，可随时删） |

**基线上调记录**：落 [`.rddf/reviews/adr-0093.md`](../../.rddf/reviews/adr-0093.md) §5（无记录即视为未授权上调）。

## 选项对比表

| # | 选项 | 结论 | 理由 |
|---|---|---|---|
| 1 | 不治理（维持 2154 行） | ❌ 否决 | 40% 流水账；第 4 套无守卫真源，漂移已实证 |
| 2 | 一次性重写 AGENTS.md | ❌ 否决 | **一次性 diff 不可评审、无中间可验证状态**；且会同时打断 268 出向 + 214 入向引用 |
| 3 | **三期增量迁移 + ratchet 守卫** | ✅ **采纳** | 原编号保留（出向不断）+ 出向/入向可分批核查 + 每期 list 完全相等验证 + ratchet 防复发 |
| 4 | 并入 GOVERNANCE 第 6 层并重写分层 | 🔄 **改为 D4 的要求** | 初稿否决理由（「会让两份治理文档矛盾」）**反了**：不写进 GOVERNANCE 反而让「无归属」延续。⇒ 不否决，转为「要求增补 §1.6」 |
| 5 | 只加守卫、不迁移内容 | ❌ 否决 | **不解决 40% 流水账与每轮上下文成本**（不是「守卫第一天就红」—— ratchet 基线可设 2154） |
| 6 | ADR 里写死当前行数（如 ≤363） | ❌ 否决 | 与 ratchet 并存两数字；每期迁移要订正 ADR ⇒ 元数据头部膨胀 ⇒ 改为 D2 三层中的「硬顶 400」 |

## 后果 / 代价

**正面**：AGENTS.md **2154 → 363（−83%）**；三个落点各归其层；复发有机械防线。

**负面 / 代价**

- 读者多一次跳转（按指针进入）；这些内容不是每轮都读，接受。
- 入向引用维护面：`AGENTS.md §X` 实测 **20 处** dangling ⇒ 缺项 A 已处理（5 处历史按 D5.2 保留）。
- 三个路由落点此前**无守卫**（oracle 判为设计缺陷）⇒ 缺项 C/E 已补，守卫覆盖 8 个落点。

**风险**

- 有人不读指针直接加正文 ⇒ ratchet 红（设计意图）。
- 守卫基线靠手工下调 ⇒ 若忘记下调，ratchet 变成「允许回升」的口子。**缓解**：改为 `MAX_SLACK`
  机判（余量超阈值 ⇒ 红并提示下调），见缺项 D。
- **ratchet 只约束总量不约束构成** ⇒ 删 100 行契约 + 加 100 行流水账仍绿。**缓解**：缺项 C 的构成判据。

## Verification（可勾选验收判据）

**已完成（门槛项 A–G；逐条证据与探针明细见 `.rddf/reviews/adr-0093.md` §2–§3）**

- [x] **A** 入向引用：dangling 实测 20 处（非估算 55）；活文档改 3 + 加注 1；5 处历史按 D5.2 保留
- [x] **B** AGENTS.md 残留 3 处 ⇒ **372 → 363 行**（ratchet 同步下调）
- [x] **C** 模式索引表构成判据：编号**多重集** == 正文 `#### N.`，双向一致
- [x] **D** 守卫 5 条语义缝隙 + `MAX_SLACK`：6 组变异全部命中，含 1 组对照不误伤
- [x] **E** 多文件守卫：**8 个**路由落点（含 `src/**/AGENTS.md`）
- [x] **E′** D3 的两个「会话工作日志」落点（`.rddf/audits/` 7 份 + `.rddf/handoffs/` 14 份
      = **21 份**）也已纳入同一守卫（`tools/check_agents_md_shape.py` 判据 ⑦）：
      **逐文件**登记上限（= 登记时实测行数，不一刀切：121 ~ 417 行形态各异）；
      目录里的**新文件必须登记**才受约束（显式清单的洞已封）；
      判别力经 ctest `housekeeping_agents_md_shape_selftest`（5 用例 + 1 组突变体对照）验证
- [x] **F** D5.1 表 **5 行 / 涉 8 处**已处理（逐行标 commit）；**上游模板无写权**单独登记
- [x] **G** GOVERNANCE §1.6 成文 + 修订记录（含补记 §1.5 漏登）
- [x] **迁移逐字性**已落成 ctest `housekeeping_agents_migration_fidelity`（`8cacb9c7`）：
      `git show <迁移前>:AGENTS.md` 的源段 vs 当前迁入段 **list 完全相等**（609 / 363 行）；
      判别力经 3 组突变体验证（改 1 字符必红 / 历史不可得必 SKIP 而不假红）
- [x] **迁移段显式 intentional edit**（2026-12-15）：spec baseline guard 已上游化到
      rdd-workflow ⇒ 删除 `tools/check_spec_baseline.py`，`docs/guides/testing.md` 对应命令
      改为 `rddf openspec baseline --quiet`；`verify_agents_migration.py` 的
      `intentional_edits` 清单显式登记这 **1 行**（其余仍逐字相等；命中 ≠ 1 行即判失败）
- [x] **迁移段显式 intentional edit**（2026-12-18）：`docs/guides/testing.md` 的 real-LLM
      provider 表（2 行）与阶段 2 前置条件行（1 行）随 `minimax-cn` / `opencode-go`
      对齐更新（对齐 `~/.config/opencode/opencode.jsonc`）；`verify_agents_migration.py`
      的 `intentional_edits` 清单显式登记这 **3 行**（其余仍逐字相等；命中 ≠ 1 行即判失败）

**仍待办（不得在本 ADR 内声称已决）**

- [ ] **D5.1 表外**的 builder JSON 历史描述（`harness-mutation-commit-real-llm.json:94`、
      `l2-evolution-real-llm-provider.json:34/:125`）—— 已完成的执行记录，不改；
      **上游模板**（`skills/rdd-builder/**` 生成 `next_phase_entry_action` 的逻辑）本仓无写权，
      新建 change 时仍可能生成含「AGENTS.md sync」的 next action ⇒ 需上游侧改
- [ ] `docs/audits/` 与 `docs/superpowers/` 中 5 处 dangling 引用（历史保留，若要求可读性
      再议）

## 复审节点

- **A**：硬顶 400 被正当需求突破，或某文件行数需上调 ⇒ 走 §D7 三步（`CEILINGS` → `TARGETS` →
  基线上调记录），**不得**单方面改守卫常量。**B**：`engineering-patterns.md` > 1200 行 ⇒ 评估二级拆分。
- **C**：任何文档想「顺手记一笔 ship 记录」⇒ 按 D3 表选落点；D3 未覆盖则先补表再写。

## 附.1 — D5.2 的豁免判据

豁免不取决于**排版形式**，取决于两条：① **该行是否还规范未来行为**（`adr-0089-v1-4:343`
的 trigger「本 amendment 翻牌」已于 2026-10-10 烧完 ⇒ 历史行）；② **是否改变该 ADR 的决策语义**
（0089 v1.4 的决策体是 D1–D9，该行属文档维护口径 ⇒ 不改变）。

⇒ 豁免成立（只 oracle），**但仅限「加注不改原文」**：原地替换会让人以为 0089 当年就这么定的
⇒ 那属「改写已批准记录的规范口径」= 决策变更-轻（oracle → critic）。

## 附.2 — 审稿记录去向

oracle R1–R7 逐条处置、门槛整改 commit 证据、critic 三轮结论、豁免判定修正 —— 均落
[`.rddf/reviews/adr-0093.md`](../../.rddf/reviews/adr-0093.md)（过程日志不进 ADR 正文）。

