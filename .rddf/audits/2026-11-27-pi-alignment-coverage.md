# Pi 对齐路线图覆盖审计（2026-11-27）

> **审计对象**: `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md`（304 行）
> **对照基准**: `docs/architecture/2026-11-27-coding-agent-objective.md`（O1/O2/O3 + §五 ADR + §六 判据）、`docs/research/2026-11-27-pi-capability-baseline.md`（70 条）
> **方法**: 逐条把 70 条映射到「阶段工作项 / 提案」；按 baseline 自身公式复算覆盖率；逐份检查 11 个提案的 5 段与依赖。
> **性质**: 只读审计。**未修改**路线图 / objective / baseline / 任何提案。

---

## 一、结论（三句）

1. **覆盖不完整**：70 条中 **9 条没有任何工作项**（#18 #25 #26 #33 #38 #40 #49 #56 #64），**4 条仅部分覆盖**（#13 #32 #37 #43），另有 **5 条只在提案里、路线图漏列**（#10 #16 #55 #69，以及 #13 的图片部分）。
2. **数字不可复算**：按 baseline §三 的加权口径（✅=1，🟡=0.5），各阶段按其**显式列出的条目**能达到的上限是 **37.9% / 60.0% / 71.4% / 86.4%**，路线图目标写 **45% / 62% / 78% / 86%** —— 前三个阶段各差 2～7 个百分点。且 O1 的「≥60 条 ✅」是**计数指标**，与路线图的**加权百分比**不是同一个量。
3. **提案形态完整、接口不完整**：11 份提案 5 段齐全（11/11），但 **0 份把 AC 映射到 baseline 条目号**（覆盖率无法从 AC 计算），并有 **2 处依赖方向与排期冲突**（compaction ↔ model-metadata；MCP ↔ 项目信任）。

---

## 二、逐组覆盖矩阵

| 组 | 条目 | 路线图工作项 | 提案 | 缺口 |
|----|------|--------------|------|------|
| A turn/run | 1-6 | 1.1 | `coding-agent-turn-loop` | 无 |
| B 请求组装 | 7-13 | 2.1（7/8/9/11/12） | `coding-agent-context-assembly`、`coding-agent-model-metadata`（仅 image） | **#10 路线图漏列**（提案有）；**#13 文件/粘贴/shell 输出无工作项** |
| C 会话可编辑 | 14-18 | 1.3 / 2.1（17） | turn-loop、context-assembly | **#16 路线图漏列**（提案有）；**#18 usage entry 无工作项** |
| D 压缩 | 19-31 | 2.2 | `coding-agent-compaction-v2` | **#25 #26 无工作项**；#30 仅 `session_before_compact`（success/failed 未覆盖） |
| E 工具 | 32-43 | 1.2 / 3.2 / 4.1 | tool-protocol、extension-surface、mcp-client | **#33 #38 #40 无工作项**；#32 活动集可变、#37 content blocks/details/usage、#43 四注解 仅部分 |
| F 模型 | 44-51 | 4.2 | `coding-agent-model-metadata` | **#49 缓存友好（previous/failed continuation）无工作项** |
| G 扩展 | 52-59 | 3.2 | `coding-agent-extension-surface` | **#55 路线图漏列**（提案有）；**#56 资源目录无工作项**；#52 无统一 API 对象 |
| H 信任 | 60-64 | 4.3 | `coding-agent-session-ux-trust` | **#64 凭证最小化无工作项** |
| I 接口 | 65-70 | 3.1 | `coding-agent-interfaces` | **#69 路线图漏列**（提案有 `shutdown`） |

### 2.1 九条「无任何工作项」（需决策：实施 or 标不采用）

| # | 机制 | 现状（baseline 行） | 若不做的影响 | 建议 |
|---|------|--------------------|--------------|------|
| 18 | usage entry（不进上下文但计统计） | ❌（:49） | 成本只能从 provider 现算，无法回放/审计历史 | 并入 1.3（账本落地为 entry） |
| 25 | 压缩边界带 system prompt / 工具 checkpoint | ❌（:61） | 压缩后 system/工具声明可能与摘要不一致 | 并入 2.2（低成本） |
| 26 | 超长单条 user span 双摘要合并 | ❌（:62） | 单条超长输入无法压缩 → 直接溢出 | 并入 2.2，或标「不采用」 |
| 33 | 工具暴露度分层（direct/model-only/codemode/deferred/hidden） | ❌（:74） | 55+ 工具全量下发 → token 膨胀、选择困难 | 拆独立提案（1.2 之后） |
| 38 | 嵌套工具调用（链 ID / 不写 transcript / usage 累加） | 🟡（:79） | 子引擎调用的成本与因果链丢失 | 并入 1.3 或标「不采用」 |
| 40 | 工具搜索（发现未声明工具并激活） | ❌（:81） | 工具多时模型看不到；与 #33 同源 | 与 #33 合并成一个提案 |
| 49 | 缓存友好（continuation 用 previous / retry 用 failed） | ❌（:95） | 长会话成本高（无 prompt cache） | 标「不采用」或进 Phase 4 之后 |
| 56 | 资源发现路径可扩展（skills/prompts/themes） | 🟡（:107） | 扩展只能放固定目录 | 并入 3.2 |
| 64 | 凭证最小化（导出/分享警告） | ❌（:120） | 导出会话可能带 secrets | 并入 4.3（低风险） |

> O1 允许「其余 10 条有明确不采用理由」，但这 10 条**从未被枚举**。上表 9 条 + #41/#59（已是 ⚠/非目标）正好构成候选清单。

### 2.2 四条「仅部分覆盖」

| # | 机制 | 已覆盖 | 缺 |
|---|------|--------|----|
| 13 | 多模态 | `model-metadata` 第 6 项（图片 content block） | 文件 / 粘贴 / shell 输出进消息 |
| 32 | 注册集 ≠ 声明集；活动集可变 | 1.2 只做「声明」（tools 字段） | 「活动集可变 / 按需裁剪」 |
| 37 | 结果结构 | 仅 `isError` 与截断 | content blocks / details / usage / nestedCalls |
| 43 | 工具四注解 | 仅「只读免批」审批 | readOnly / destructive / idempotent / openWorld 注解体系 |

### 2.3 五条「提案有、路线图漏列」

| # | 机制 | 提案位置 |
|---|------|----------|
| 10 | `SYSTEM.md` 替换 / `APPEND_SYSTEM.md` 追加 | `coding-agent-context-assembly` What Changes 第 3 项 |
| 16 | `context_edit` entry | 同提案第 5 项 |
| 55 | 扩展可持久化自定义状态 | `coding-agent-extension-surface` 第 6 项 |
| 69 | 有序关闭（EOF/信号，二次信号即退） | `coding-agent-interfaces` 命令集含 `shutdown` + AC |
| 13 | 图片输入 | `coding-agent-model-metadata` 第 6 项 |

---

## 三、覆盖率复算（baseline 口径：✅=1，🟡=0.5，⚠=0）

按路线图**显式列出的条目**计算（假设每个条目在所属阶段转 ✅）：

| 阶段 | 条目数 | 当前得分 | 满分 | 最大增量 | 累计 | 路线图目标 | 差 |
|------|--------|----------|------|----------|------|------------|----|
| 基线 | — | 18.5 | 70 | — | 26.4% | 26.4% | 0 |
| P1 | 13（A 全 6 + E32/34/35/37/39/43 + C18） | 5.0 | 13 | +8.0 | **37.9%** | 45% | −7.1 |
| P2 | 20（B 全 7 + C16/17 + D 非⚠ 11） | 4.5 | 20 | +15.5 | **60.0%** | 62% | −2.0 |
| P3 | 11（I 全 6 + G53/54/57/58 + E36） | 3.0 | 11 | +8.0 | **71.4%** | 78% | −6.6 |
| P4 | 12（E42 + F45-51 + H60/61/63/64） | 1.5 | 12 | +10.5 | **86.4%** | 86% | +0.4 |

- 若 P1 额外吞掉 #33/#38/#40，上限约 **40.4%**，仍低于 45%。
- 全库可计条目上限 = 66/70 = **94.3%**（4 条 ⚠ 永不计分）。
- **45% 恰好等于 (18.5+13)/70** —— 目标很可能是按「每命中一条算 +1」估的，与 baseline「🟡 记 0.5」的口径不一致。

---

## 四、排期与依赖缺陷

| # | 缺陷 | 证据 | 后果 |
|---|------|------|------|
| S1 | **2.2 依赖 4.2**（compaction 需要 `contextWindow`，模型目录在 Phase 4） | roadmap:115 阈值用 `contextWindow`；baseline:55 记「无 contextWindow 概念」；`coding-agent-model-metadata.md:42` 反写「依赖 compaction」 | 依赖倒置：2.2 无法按设计实现，只能退化为配置常量 |
| S2 | **4.1 依赖 4.3**（MCP 项目级配置需项目信任，信任在 4.3） | `coding-agent-mcp-client.md:42`「依赖 session-ux-trust（信任）」；roadmap 4.1 在 4.3 之前 | 顺序错：要么先做信任，要么 MCP 只支持全局配置 |
| S3 | D3/D4/D5 三个 ADR 无门禁 | objective:162-172 要求在对应 Phase 前决策；roadmap Phase 0 只有 0.1/0.2 | 3.1（接口优先级）、3.2（扩展模型）、4.3（安全默认）会「先写代码后决策」 |
| S4 | Phase 0 工期 1 周装不下 | 0.3 估 1.5 天 + 0.7 估 3-4 天 + 2 个 ADR（双审）+ 0.4 脚本 | 实际 8-11 天；门禁段估错会连锁 |
| S5 | 「每 Phase 末跑 §四 验收任务」指向错误 | roadmap:20 与 :242 写「§四」，但 §四 是 Phase 2 章节；验收任务定义在 objective §六 | 读者找不到，O2 门禁形同虚设 |
| S6 | O1「≥60 条 ✅」（objective:35）与路线图「加权 86%」（roadmap:22 / baseline:150）是两套指标 | 86% 加权可由「40 ✅ + 40 🟡」达成 | 终态验收不可判定 |
| S7 | baseline §四 三项未排期 | 双持久化（JSON vs JSONL，标「P1 处理」）、DSL fork 串行、`--offline` 处置 | Phase 1 声称处理持久化却无工作项；DSL fork 并行名不副实；`--offline` 只被当证据、无处置 |
| S8 | 同一验收任务只在 0.4 定义，各 Phase 出口未引用 | objective §6.1 要求每 Phase 跑 | O2「同一任务可验收」无法执行 |

---

## 五、提案完整性

### 5.1 形态（齐）

| 检查项 | 结果 |
|--------|------|
| 5 段（Why / What Changes / AC / Capabilities / Impact） | **11/11 ✅** |
| 有 Status 行 | 11/11（turn-loop、tool-protocol 为 `DRAFT 待 ADR`，正确） |
| 有估时与依赖 | 11/11 |
| AC 可判定 | 11/11（唯一问题是 governance 的计数 AC 已过期，见 5.3） |

### 5.2 缺口

| # | 问题 | 影响 |
|---|------|------|
| Q1 | **0/11 把 AC 映射到 baseline 条目号**（抬头只写组范围，如 §E 32-43） | 覆盖率无法从 AC 机器计算，Phase 出口只能人工估 |
| Q2 | 2 处依赖倒置（S1/S2） | 实施时被阻塞 |
| Q3 | `coding-agent-turn-loop` 已含 1.3 用量账本（7 天 = 5+2），路线图 1.1 与 1.3 未标注「同一提案承接」 | 立项时会误开两个 change |
| Q4 | `--offline` 在 `coding-agent-interfaces` 里只作证据，未写处置（实现 or 删除） | 死 flag 继续存在 |
| Q5 | #41（codemode）标 ⚠ 但路线图未说明「DSL 是等价物，不作为缺口」 | 读者会以为漏了一条 |

### 5.3 过期事实

| # | 位置 | 现值 | 实际 |
|---|------|------|------|
| E1 | `rddf-status-governance.md:30`「78 + 本次新增 11 = 89」 | 89 | **92**（78 + 11 Pi + fix-dsl-assert + dsl-generator + dsl-test-first） |
| E2 | `improvement-suggestions.md:7` 写「7/78」 | 78 | 92（audit 的 78 是审计时快照，可保留；索引的警告文本需更新或改为动态） |
| E3 | roadmap:20 / :242「§四 验收任务」 | — | objective §六 |

---

## 六、修复建议

### P0 — 机械修正（不改范围，建议先做）

| # | 修正 | 验收 |
|---|------|------|
| M1 | roadmap:20 与 :242 的「§四 验收任务」改为「objective §六 验收任务」 | `grep -n '§四 验收任务'` 零命中 |
| M2 | 计数 78/89 → 92（`improvement-suggestions.md:7`、`rddf-status-governance.md:30`） | `ls .rddf/improvements/*.md \| wc -l` = 92 = 文档中的数字 |
| M3 | roadmap 1.3 行标注「承接提案：`coding-agent-turn-loop`（What Changes 第 5 项 + Impact 7 天中的 2 天）」 | 1.3 行含提案名 |
| M4 | Phase 0 工期 1 周 → 2 周；或把 0.7 移出 Phase 0（0.7 不依赖 ADR） | §一 总览工期合计与实际条目一致 |

### P1 — 范围决策（需拍板）

| # | 决策 | 选项 |
|---|------|------|
| S1 | 9 条无工作项 | (a) 补进现有提案：#18→1.3、#25→2.2、#56→3.2、#64→4.3（低成本）；(b) #33+#40 合并成新提案（1.2 之后）；(c) #26/#38/#49 标「不采用」并写入 O1 的 10 条例外清单 |
| S2 | 依赖倒置 | (a) 把「最小模型目录（contextWindow/pricing）」提到 Phase 2 开头，Phase 4 只做 thinking/routing/多模态；(b) 把 4.3 的项目信任提到 4.1 之前，或 MCP 先只支持全局配置 |
| S3 | D3/D4/D5 门禁 | Phase 3 表头加 D3（扩展模型）+ D5（接口优先级）；Phase 4 表头加 D4（安全默认） |
| S4 | 覆盖率口径 | 统一为两层并写进 roadmap §一：**O1 用「✅ 条数 ≥60」**；**阶段门禁用加权%**；每次 Phase 出口更新 baseline §三 的逐条状态（新增「阶段」列） |

### P2 — 文档补齐

- 提案补 `items: #n` 标签（Q1），让 AC 与 baseline 条目一一对应；
- baseline §三 增加「目标阶段 / 不采用」列，作为唯一覆盖率数据源；
- 双持久化 / DSL fork 串行 / `--offline` 三项各写一句「实施 or 不采用」（S7）；
- 路线图补一句「#41 codemode 由 DSL 图等价覆盖，不计缺口」（Q5）。

---

## 七、给原会话的最小执行顺序

1. **M1–M4**（30 分钟，纯文本，零风险）。
2. **S4 口径统一**（先定指标，否则后面所有覆盖率讨论都无意义）。
3. **S2 两处依赖倒置**（改排期，影响 Phase 2/4 顺序）。
4. **S1 九条工作项**（逐条决定：并入 / 新提案 / 不采用）。
5. **S3 门禁** + **P2 文档**（提案补 items、baseline 加阶段列）。
6. 最后重算一次覆盖率表（用 baseline 口径 + 新排期），替换 roadmap §一/§十 的数字。

---

## 八、审计边界

- 未修改路线图 / objective / baseline / 任何提案（本文件是唯一新增文件）。
- 未核验 `openspec/changes/` 三个 active change 的具体状态（属 `rddf-status-governance` / 0.3 范围）。
- 未评估「13 周」总工期的现实性（Phase 0 除外），也未估算真实 LLM 调试的波动。
- 覆盖率复算基于「路线图当前显式列出的条目」这一假设；若 S1/S2 调整范围，数字需重算。
