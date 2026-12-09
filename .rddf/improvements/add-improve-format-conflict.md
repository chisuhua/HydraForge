# add-improve-format-conflict

**优先级**: 🟠 P2（工具链/governance：`add-improve` 的 HARD-GATE 在本仓**结构性不可满足**）
**来源**: 2026-12-09 写 `fix-lib-dsl-end-soft-path` 提案时实测撞门禁（非推测）
**阶段**: pi-alignment 之后 / governance | **分类**: governance | **类型**: tooling-debt
**主题**: `add-improve` skill 的 Phase-2 门禁（frontmatter + 7 段 + roadmap 主题）与本仓 104 份提案约定互斥
**Baseline items**: （无；流程治理）

## Status: 🔴 OPEN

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
