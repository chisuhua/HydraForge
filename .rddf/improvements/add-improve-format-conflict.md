# add-improve-format-conflict

**优先级**: 🟠 P2（工具链/governance：`add-improve` 的 HARD-GATE 在本仓**结构性不可满足**）
**来源**: 2026-12-09 写 `fix-lib-dsl-end-soft-path` 提案时实测撞门禁（非推测）
**阶段**: pi-alignment 之后 / governance | **分类**: governance | **类型**: tooling-debt
**主题**: `add-improve` skill 的 Phase-2 门禁（frontmatter + 7 段 + roadmap 主题）与本仓 104 份提案约定互斥
**Baseline items**: （无；流程治理）

## Status: ⛔ CANCELLED（2026-12-13 复核后关闭：修的是**从未触发**的路径，且 AC-1 判据错位；详见文末「结案记录」）

## Why

### 1. 实测：门禁对现存提案 **0/104 通过**

`pre_create_brainstorm_check.sh <file>`（rdd-workflow 4.0.0，
`skills/rdd-workflow-brainstorm/scripts/`）对 `.rddf/improvements/*.md` 全量循环：

```
通过: 0 / 失败: 104 （共 104）
```

**不是"我刚写的那份不合规"** —— 连续 pass 的历史提案同样全挂。

### 2. 五条互斥要求，逐条给出量化缺口

取我刚写的 `fix-lib-dsl-end-soft-path.md` 为例，失败原因：

```
- missing YAML frontmatter (file must start with '---' on line 1)
- missing section: ## 架构依据
- missing section: ## 范围
- missing section: ## Acceptance
- missing section: ## Acceptance
- **主题**: value '...' does not match any roadmap theme
```

| 门禁要求（脚本 Check） | 本仓实际覆盖 | 冲突 |
|---|---|---|
| YAML frontmatter 首行 `---` | **0 / 104** | 全部提案以 `# <name>` 开头 |
| `## 架构依据` | 61 / 104 | 43 份没有 |
| `## 范围` | 55 / 104 | 49 份没有 |
| `## Acceptance`（**精确匹配**，函数是 `[[ "$norm" == "##Acceptance" ]]`） | 51 / 104 | `## Acceptance Criteria`（28 份）与 `## 验收标准`（47 份）**都不算** |
| `**主题**` 必须匹配 roadmap theme | 合法主题集为空 | 见第 3 条 ⇒ **恒 fail** |

`## Status:` 覆盖面 **104 / 104** —— 而这恰是门禁**不检查**、索引脚本**强制要求**的那一项。

### 3. 致命项：合法主题集为空 ⇒ 门禁**无法通过任何文件**

`theme_matches` 的候选来自：

```bash
for f in "$root"/.rddf/roadmap/phases/*.md "$root"/.rddf/roadmap/features/*.md; do
    grep -E '^主题[[:space:]]*:' "$f" | ...
```

而本仓 **`.rddf/roadmap/phases/` 与 `.rddf/roadmap/features/` 都不存在**
（`.rddf/roadmap/` 下只有 3 个日期命名的 roadmap 文件）⇒ 主题集合为空 ⇒
`theme_matches` 恒返回 1 ⇒ **无论提案写得多规范都过不了**。

这不是"写得好不好的问题"，是**结构性不可满足**。

### 4. 与索引脚本互斥：按 skill 模板写出的文件**进不了索引**

- `tools/gen-improvement-index.py`：每个提案**必须恰好有一个 `## Status:` 行**（缺/多 ⇒ exit 2）；
- `add-improve` skill 的 Phase-2 模板（frontmatter + 7 段）**不含 `## Status:`**。

⇒ 严格照 skill 写 ⇒ 门禁过（假设主题问题解决），但 `gen-improvement-index --check` 直接报错；
照本仓约定写 ⇒ 索引过，但门禁 0 通过。**两条路各堵一边。**

### 5. 门禁脚本自身不自洽（顺带发现）

| 不一致 | 证据 |
|---|---|
| docstring 说核心段含 **`## 验收标准`**，Check 1 却要求 **`## Acceptance`** | 脚本第 10 行 vs 第 105 行；实测 `## 验收标准`（47 份）不满足 |
| `## Acceptance` 缺失被报**两次** | 上面失败清单里重复出现两行 |
| `rddf planner attach` 要求 `--project-id` 匹配 `## Phase Skeleton` 的 Theme | `.rddf/roadmap.md` **没有** Phase Skeleton 表（`grep "Phase Skeleton"` = 0）⇒ 该命令在本仓同样不可用 |

### 后果

任何 agent 调用 `add-improve` 都会撞上一道**无法满足**的门禁，随后只有三种坏选择：

1. 违规绕过门禁直接写（审计上等于破坏 HARD-GATE）；
2. 放弃使用 skill，改用「照抄邻居提案」的隐式约定（本次实际做法）；
3. 按 skill 格式写 → 索引脚本报错 → 再手工补 `## Status:` → 文件变成"既非 skill 格式也非本仓格式"的第三种。

三种都会让"格式规范"这件事失去单一真源。

## What Changes

三选一，需在 change 内决策：

- **方案 A（推荐）**：**让门禁适配本仓**。
  - YAML frontmatter 改为**可选**（存在则校验形状，不存在不报错）；
  - 段落检查接受同义写法：`Acceptance` / `Acceptance Criteria` / `验收标准` 三选一；
  - `架构依据` / `范围` 降级为 **WARNING**（本仓 43/49 份没有，强推等于要求重写 104 份历史）；
  - `主题` 校验：**候选集为空时跳过并 WARN**（而不是恒 fail）。
  - 同时把 `## Status:` 纳入检查（与索引脚本对齐）。
  - 成本最低、不改 104 份历史文件、台账口径保持真实。

- **方案 B**：**让本仓适配门禁**。给 104 份提案补 frontmatter + 7 段 + 新建
  `.rddf/roadmap/phases/` 主题表。
  ⇒ 一次性大 diff（104 文件），且 `## 架构依据` / `## 范围` 对多数提案是**无内容可填**的
  （很多是 200 行以内的单点修复），会造成大量灌水段落。**不推荐。**

- **方案 C**：**双轨兼容**：门禁先探测"本仓约定"（存在 `## Status:` 且无 frontmatter ⇒ 走本仓判据），
  否则走 skill 判据。
  ⇒ 能同时服务两类仓库，但**两套判据并存**＝同一个"格式合规"有两个答案，
  与 AGENTS.md §自查清单「不得引入第二套判定标准」相悖。**仅在 needs 跨仓复用时考虑。**

## Acceptance Criteria

- [ ] `pre_create_brainstorm_check.sh` 对**现存提案**的通过率从 **0/104** 提升到 **104/104**
      （或对不合规项给出 WARNING 而非 FAIL），实测数字写进 change 记录。
- [ ] 门禁与 `gen-improvement-index.py` 对 `## Status:` 的要求一致（一个要求、另一侧不反对）。
- [ ] 段落同义写法（`Acceptance` / `Acceptance Criteria` / `验收标准`）**全部**被接受，
      且 docstring 与 Check 实现不再自相矛盾。
- [ ] 主题候选集为空时 **WARN + 跳过**（不再恒 fail），并有负向对照：
      造一个主题表存在但提案主题不匹配的场景 ⇒ 仍能报错（证明校验没被整体关掉）。
- [ ] `## Acceptance` 缺失**不再**重复报两次。
- [ ] 说明：`rddf planner attach` 在无 `## Phase Skeleton` 的仓库里应当如何降级（文档或守卫提示）。

## Capabilities

- `add-improve` skill 与 `rdd-*` 工具链在本仓**可用**（当前实际可用性为 0）。
- 「格式合规」重新回到单一真源（门禁 + 索引脚本 + 文档三者一致）。
- 后来者不必再靠"照抄邻居提案"来猜约定（本次就是靠读 103 份文件反推的）。

## Impact

- **改动面**：`skills/rdd-workflow-brainstorm/scripts/pre_create_brainstorm_check.sh`（判据调整）、
  可能连带 `skills/add-improve/SKILL.md` 的 Phase-2 说明、`tools/gen-improvement-index.py`（如选 C 的探测）。
  **不改** `.rddf/improvements/*.md`（方案 A 不需要）。
- **风险**：放宽门禁会削弱"brainstorm 已做过"的强制力 ⇒ 缓解：把**真正必须**的项
  （`## Why` / `## What Changes` / `## Status` / 至少 3 条验收 checkbox）保留为 FAIL，
  纯结构性项（frontmatter / 段落别名 / 主题）降级为 WARN。**"哪些保留 FAIL"需在 change 里逐条列出**，
  不得整体放行。
- **估时**：0.5–1 天（方案 A）；方案 B 另加 1–1.5 天（104 文件批量改写 + 主题表建设）。
- **依赖**：无。与 `fix-lib-dsl-end-soft-path` 无关（一个是资产路径，一个是工具判据）。

## 本提案为何值得单独记（而不是随手绕过）

本次是一次**真实撞门**：如果只按"绕过就完事"处理，下一个 agent 会再撞一次，并且很可能选择
「按 skill 格式写 → 索引脚本报错 → 手补 Status」这条最差路径，产出第三种格式。
把它记下来，才能让"格式"这件事有单一真源，而不是靠每个会话各读一遍 104 份文件反推。

---

## 结案记录（2026-12-13，追加，不改上文历史）

**结论：关闭（CANCELLED）。上文 Why 段的事实全部成立，但目标判据错位、且修的是一条从未被触发的路径。**

### 1. 双审结论（均否决当前形态）

| 审查者 | 判定 | 关键 findings |
|---|---|---|
| oracle（治理面） | **BLOCK** | F1 门禁接受 `Acceptance Criteria` 但下游 `generate_full_proposal.py:370,375` 只认 `["验收","验收标准","Acceptance"]` ⇒ P0 静默把真实验收项回退成 `TBD`；**选段规则未定义**（多别名并存时取哪段）。F2 **「110/110 通过」与「Why 保留 FAIL」数学互斥**（`## Why` 仅 49/110）。F3 上游仓 0 份提案有 `## Status:`（用 frontmatter `状态:`）⇒ 硬加该段会打挂上游自身。F4 `count_checkboxes` 是全文 grep ⇒ 跨段/代码块凑 checkbox 可过。 |
| critic | **REJECT**（mergeable: no，scope_exceeded: true） | B1 三处 acceptance 段解析（门禁 / generator / verifier）**别名集两两不等 + 选段规则未定义**；加别名治不了 F1 的真形态（上游 `from_roadmap.py:114-138` 同一文件并存 `## 验收标准`(占位) 与 `## Acceptance`(3 checkbox)）。B2 门禁强制集（Why/What Changes/Capabilities/Impact）与上游两套 SKILL.md 模板（5 段 / 7 段 frontmatter）**互斥** ⇒ 改后仍拒绝上游自己的产物。B3 本仓「创建」侧无定义（上游 skill 不写 `## Status:`）。B4 本仓守卫未钉 SHA 且 CI 不 clone 上游 ⇒ CI 上守卫不存在或假绿。B5 改上游判据未走 ADR-0065 修订/取代流程。 |

### 2. 关闭的核心论据：瞄错了摩擦路径

摩擦有**两条**路径，本提案只修其中一条 —— 且**不是真正发生过的那条**：

| 路径 | 触发器 | 历史是否触发 | 本提案（改 `pre_create_brainstorm_check.sh`）能修吗 |
|---|---|---|---|
| ① `add-improve` skill 的 HARD-GATE | 走该 skill 新建提案 | **从未**（110 份提案全为手写 Pattern #10 hygiene 风格） | ✅ 能 |
| ② `rdd-builder` P0 的 5-segment 校验 | 立项时 | **触发过 1 次**（commit `fc5749f`，手工重写 improvement 为 5-segment） | ❌ **不能** |

⇒ 改门禁脚本**不会**让 `fc5749f` 那类返工消失。实际付过代价的是 ②，而 ② 属于 `rdd-builder` 内部逻辑。

### 3. AC-1 判据错位（不只是数学不可达）

`pre_create_brainstorm_check.sh` 是**创建时**的门，不该要求 104 份**存量**提案通过它。
oracle F2 的「数学不可达」（Why 仅 49/110 ⇒ 104/104 不可能）只是表层症状；深层是这条 AC 把
「创建门」当成了「存量校验门」。即使把 Why 降为 WARN 让数字达标，也等于掏空强制力。

### 4. 为什么没选方案 A / B

- **方案 A（让门禁适配本仓）不成立**：`add-improve` 在本仓 `available[]` 里（`rdd-skills.sh --json` 实测），
  只要有人用它就会进门禁。文档化「本仓不依赖上游门禁」阻止不了 skill 行为 ⇒ 属自欺。
- **方案 B（让本仓适配门禁）不成立**：104 文件批量改写 + 建主题表，且对多数 200 行以内的单点修复
  提案无内容可填 ⇒ 结构性灌水。且 critic B2 指出门禁强制集本身就是 HydraForge 之外的方言。

### 5. 上游跟踪项（不属于本仓，交上游自演进）

- `_lib/` 缺**单一真源**的 acceptance 段解析（候选集 + 括号正则 + **选段规则**），门禁 / `generate_full_proposal.py` / `rdd-verifier` 三处应收敛（critic B1）。
- 上游两套互斥的产出模板（`rdd-workflow-brainstorm` 5 段 vs `add-improve` 7 段 frontmatter）需统一（critic B2）—— 上游自己已登记（`.rddf/improvements/add-skill-onboarding.md:107`）。
- 上游 ADR-0065 `:40` 写死「7 段 + ≥3 checkbox」⇒ 判据变更须走 ADR 修订/取代（critic B5）。

### 6. 本仓真正该做的那一块已拆出

critic B3（本仓「创建」侧写入路径缺失：补 `## Status:` + 跑 `gen-improvement-index.py` + 定向更新
`improvement-suggestions.md` 手写表）**不依赖上游**，已拆为独立提案
`.rddf/improvements/improvement-creation-ledger-wiring.md`。
