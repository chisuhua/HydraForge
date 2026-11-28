# 审稿报告 —— ADR-0068 事件主题名与域列表修正（Q5b）

- **日期**：2026-11-29
- **角色**：architect（用户批准「Q5b 切 architect」）
- **产出物**：`docs/adr/adr-0068-event-emission-contract.md`（3 处表格行 + 1 条表下脚注）+ `docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md`（2 处措辞/段号对齐）
- **裁决来源**：`.rddf/state/decisions/2026-11-29-harness-turn-body-placement.md` Q5b（用户裁定：路径 A，Q5b 切 architect）
- **review_profile**：`arch`

---

## 一、意图检查点处置（§architect 产出形态契约 要求登记）

| 项 | 结论 |
|---|---|
| 意图是否明确 | **明确且可判定**：修正 ADR-0068 附录 A 中决策点主题名的两段式笔误（应为三段式 `harness.turn.decision`）+ 补齐 ADR-0090 §七.1 要求的 §决策 1 域列表 `harness.*`；范围边界 = 只改表格行/段号引用，不改 Status、不改历史分析、不新增删除主题 |
| 是否存在 ≥2 种合理解读 | **否**（合理解读已穷举并由 critic/oracle 逐一排除：增列 vs 取代 / 改 Status vs 不改 / 改历史分析 vs 冻结 —— 见 §三「已排除的替代方案」） |
| 意图是否只有用户知道 | **否**（主题名已由 critic 第 1 轮 finding S-A + ADR-0090 `:96`/`:205` 三重锁定；「切 architect 修订附录 A」由用户明示批准） |
| metis 是否先行 | **未先行**（不触发：意图已定、无歧义/slop/边界枚举需求；本次是 3 行表格行的登记收敛，不涉及需求解读） |

## 二、审查链路

### oracle 第 1 轮（`ses_ddce7ed25ffepAwzfUhuHZpXkT`）

**判定行原文**：`判定: APPROVE（= 调用方口径 PASS；审查域 = 其他审查）`

要点：
- 根因 = ADR-0090 签批 commit `1590c04` 同步时把「critic 第 1 轮已定名」的主题抄错了段数，**不是规则冲突**；`harness.decision` 是 harness 家族中唯一的 2 段异常值。
- 运行时影响半径 = **0**（ADR-0090 状态 ❌ Not Implemented ⇒ harness 不存在 ⇒ 无发射点、无订阅方）。
- 域列表「替换」严格强于「增列」且保住 §决策 5「7 个 domain」字面成立；「增列」会变 8 个 domain ⇒ 亲手制造文档内自相矛盾。
- 不写 Status 段与紧邻前例（2026-11-28 签批同步同样只在被触及条款上打行内日期）一致。
- `:41`/`:43` 保持不动正确（2026-07-31 审计快照，改名 = 伪造历史）。
- 产出 N1–N6 实施期前置项。

### oracle 第 2 轮（同一会话补齐复审 —— 采纳 critic S1/S2/NIT 后的新增 diff）

**判定行原文**：`判定: BLOCK（系统词表「其他审查」= REJECT；= 调用方口径 BLOCK。ADR-0068 侧改动本身 APPROVE；阻塞项 = C1 行锚 `:115`→`:117`、C2 `:20` 残留 §决策 4、C3 连带 5 处行锚，均为指针级、~4 行可闭合、无语义决策）`

**根因**：**跨文档行号锚点与被引文档的行位移耦合** —— 本轮在 ADR-0068 §决策 1 插入脚注（`:68` 空行 + `:69` 脚注）使 ADR-0068 第 68 行之后内容整体 **+2**，而 ADR-0090 里有 8 处指向 ADR-0068 的行号锚，本次只改了其中 1 处且按**改前**行号计算 ⇒ 写完即错。

**新增阻塞项（C1–C3）**：

| # | 问题 | 闭合 |
|---|---|---|
| C1 | ADR-0090 `:237` 的 `:115` 指错行（`:115` = 破坏性变更条，命名规则在 `:117`）⇒ 读者顺锚点读到的结论**与 ADR-0090 的豁免决定相反** | ✅ 改 `:117` + 括注精确化 |
| C2 | ADR-0090 `:20` 仍写「§决策 1/**4**/5」⇒ 与改后的 `:237` 自相矛盾且陈述为假（§决策 4 = EventBuilder，从未被 ADR-0090 触及） | ✅ 改「§决策 1/5」 |
| C2 附带 | ADR-0090 `:20` 的「§七.1 全部 **7** 项」与实际不符 | ✅ 实测 §七.1 = **9** 数据行（`:230-238`）、§七.2 = **7** 行（`:244-250`）；且 `:20` 句内枚举条目数 = 9 ⇒ 「7」为笔误 ⇒ 改 **9** |
| C3 | 其余 5 个行锚被 +2 位移带偏：`:99`/`:236` 的 `:113`、`:101`/`:235` 的 `:88`/`:182-186`/`:80`（其中 `:88`/`:182-186` 第 1 轮即不精确 ⇒ 一并校准） | ✅ 全部改为 `:115`/`:91`/`:185-190`/`:82` |

**oracle 同时确认的 3 项正面结论**：critic S1 成立（ADR-0068 章节标题实测 `### 1.`~`### 7.`，命名 bullet 在 §5 下）；ADR-0090 全文「§决策 4」残留只剩 `:20`（已清零）；**无任何工具机检这些锚点**（`docs_drift_audit.py` 不解析 ADR 间行号锚；`control-plane-eval.py` 只 grep Status 段）⇒ 锚点错不会让 CI 红，但会误导人工复核/V8 核对。

### oracle 第 3 轮（复审：只验 C1/C2/C3 闭合 + 本轮新增 diff）

见 §六。

### critic 第 1 轮（`ses_ddce55b72ffeUCVTU9nXtyU3sz`）

**判定行原文**：`mergeable: yes` / `scope_exceeded: true` / 结论 = **APPROVE_WITH_CONDITIONS**，**BLOCKER = 0**

三类 BLOCKER 判据逐条核对为不成立（与已签批 ADR 冲突 / 缺备选方案或回滚路径 / 文档内自相矛盾 / 未决写成已决）—— 理由链：本次方向是向已签批规则收敛；被引用的决策本体（事件面归属、命名、退役豁免）在 ADR-0090 中已有 7 选项对比 + 6 步回滚路径。

## 三、finding 处置

### 本轮采纳并已修（4 项）

| # | finding | 处置 |
|---|---|---|
| **S1** | ADR-0068 `:89` 的「§决策 4」指错段（命名规则实际在 §5 兼容政策 `:115`；§4 是 EventBuilder 与 payload 方言统一 `:93`） | ✅ 已改为「§决策 5」。**已实测核实**：`### 1.`~`### 7.` 章节标题分布（`:60`/`:71`/`:82`/`:93`/`:110`/`:117`/`:123`）⇒ 命名 bullet `:115` 落在 §5 下 |
| **S2** | ADR-0090 `:237` §七.1 处置列仍写「域列表**增列** `harness.*`」，与实际「**取代**」不一致 ⇒ 实施期执行者可能再增列一次，打破 §决策 5 的 7 domain 计数 | ✅ 已改为「以 `harness.*` **取代**已整族退役的 `loop.*`（保持 §决策 5「7 个 domain」计数成立）」，并同步「§决策 4」→「§决策 5」、行号 `:114`→`:115` |
| **NIT-1** | ADR-0068 `:65` 措辞「已退役并改派」压缩过度（ADR-0090 `:98` 明确区分「整族退役（不是改派发射方）」与「`loop.decision` 退役并登记为新名」） | ✅ 已改为「**整族退役**（其中 `loop.decision` 改派登记为 `harness.turn.decision`）」 |
| **NIT-2** | ADR-0068 `:65` 把历史说明写进**规范性表格单元**，与同表纯规范风格不一致 | ✅ 长说明**下沉为表下脚注**（`> **注（2026-11-29 补齐，无决策变更）**…`），表格单元恢复纯规范风格 |
| **C4**（oracle 第 2 轮） | ADR-0090 侧缺变更留痕（与 ADR-0068 侧的「2026-11-29 更正，无决策变更」不对称） | ✅ `:20` 追加「（2026-11-29 更正段号与计数，无决策变更）」 |
| **C5**（oracle 第 2 轮） | ADR-0068 `:69` 脚注末句是「编辑元注」而非契约陈述（「取代而非增列，以保持…计数成立」） | ✅ 改为契约口径「（不与 `loop.*` 并列列示，§决策 5「7 个 domain」的计数不变）」 |
| **C6**（oracle 第 2 轮） | ADR-0090 `:235` 的「`loop.decision` **改派**」与 `:96` 的「退役并登记为新名」词形不统一 | ✅ `:235` 统一为「`loop.decision` 退役并登记为新名 `harness.turn.decision`」 |

### 范围外，登记为实施期前置项（不进入本次返工）

| # | finding | 处置 |
|---|---|---|
| **S3 / N5** | ADR-0090 §七 同步清单遗漏 3 处仍列 `loop.*` 的契约：① `docs/adr/adr-0060-agent-composition.md:242/249/254-256/262`（✅ Approved 的 §决策 3 事件清单 + tau 对照表，**该 ADR 全文零处指向 ADR-0068** ⇒ 不能靠 deference 自动消解）② `docs/guides/agent-collaboration-patterns.md:226-237` ③ `docs/specs/architecture.md:702/707/710`（ASCII 图；`loop.start` 从来不是注册主题） | 📌 登记为 **N5** ⇒ ADR-0090 实施 change（B1.4）的**前置同步项**。已 grep 实证三处 |
| **S4 / N6** | 附录 A 图例 `:179`「✅ 已注册 / 👻 幻影(零生产 emit) / 📡 已发射但无注册订阅方」与 5 个 `harness.*` 行状态列 `✅` 的语义张力（harness 未实现 ⇒ 生产零 emit） | 📌 登记为 **N6** ⇒ 与 N4 同批定图例（或加第三态「已登记未发射」） |
| **S5** | ADR-0068 `:188` 把 `loop.*` 标「⛔ 退役」，但生产仍在真实发射同 5 个主题（Registry 与生产现实暂时相反） | 📌 登记为 **N1/N7** ⇒ 实施期把该行标为「⛔ 退役（待 ADR-0090 Phase 1 落地；当前生产仍在发射）」 |
| **N2** | §决策 4「7 个 domain」早已失准（Registry 实际 ~25 domain）；`:258-261` 4 个**无点号**主题本身违反三段式 | 📌 登记为 **N2** ⇒ 单开治理项（不在 Phase 1） |
| **N3** | `harness.turn.decision`（payload `decision`,`tool?`）与 `harness.turn.end`（payload `turn`,`decision`）的 `decision` 字段同族重叠（继承自被退役的 `loop.decision`/`loop.turn.end` 同款 payload），三段式命名放大了可见度 | 📌 登记为 **N3** ⇒ **B1.3/B1.4** 必须定死发射时序与字段区分度 |
| **N4** | ADR-0068 Status 段未追加本次条目（与 `:152`「后续 amendment 已通过本 ADR 头部状态行追踪」自述不符）+ 附录 A 标题版本 `v2.1, 2026-09-14` 与表内实际（已到 v2.4）脱节 | 📌 登记为 **N4** ⇒ 与 B1.4 同批补（届时才有真正的 v2.5 语义）。本次不写 Status：避免本仓既有 SHOULD_FIX「元数据头膨胀」，且与紧邻前例一致 |
| **N7**（本轮新发现） | 其它历史文档里的 ADR-0068 段号漂移：`.rddf/plans/capture-mode-and-distillation-writer-v1-phase-1.md:477/766`（「§决策 2 EventBuilder API」实为 §4）、`.rddf/plans/session-manager-jsonl-v2.md:70/283`（「§决策 5 EventBuilder 统一构造」实为 §4）、`AGENTS.md:1055`（「ADR-0068 §决策 1/4 域列表」） | 📌 **不改**：均为已 ship 的历史文档/叙述（存量不追溯）。仅登记 |

| **N9**（critic 第 2 轮 NIT-1） | ADR-0068 `:69` 脚注与 `:190` 退役行陈述「`loop.*` 整族退役」，但生产仍在真实发射（`pdk/loop_agent/src/pdk_entry.cpp:751/753/770/882/886/894`、`pdk/chat_session/src/chat_session.cpp:543/594/628`）⇒ 需在两处加限定语「决策层退役；生产发射点待 ADR-0090 Phase 1 落地」，使文档对当前代码状态诚实 | ADR-0068 `:69`/`:190` | 📌 **B1.4**（与 N1 同一「决策层 vs 生产现实」时间差） |
| **N10**（critic 第 2 轮 NIT-3） | `docs/roadmap/2026-09-16-pdk-chat-demo-evolution-roadmap.md:752/1149/1188` 引用 `adr-0068-event-emission-contract.md:254`（标称 M3「emitter 修正」），实际落在 `genome.committed` 行 = 现 `:258`（现 `:254` = `session.resumed`）。**改前即已指错**，本轮 +2 位移未使其变坏 | `docs/roadmap/2026-09-16-pdk-chat-demo-evolution-roadmap.md:752`/`:1149`/`:1188` | 📌 历史 ship 台账按「历史段冻结」惯例**不改**（可选订正） |
| **N7**（第 2/3 轮新发现） | **跨 ADR 行号锚点不可靠** —— 已第 4 次复发：第 1 轮 `:88`/`:182-186` 不精确（实为 `:89`/`:183-188`）、第 2 轮新错 `:115`、`:80` 由正确变失效（脚注插入致 +2 位移）、ADR-0091 `:229` 的 `:192-193` 指错（真身 `:196-197`）。**没有任何工具机检这些锚点** ⇒ 不会让 CI 红，但会误导人工复核与 V8 核对 | ADR-0090 `:99`/`:101`/`:235`/`:236`/`:237`；ADR-0091 `:229` | ✅ **本轮已修**（ADR-0090 全部 6 处 + ADR-0091 1 行，均经逐行断言机验）；📌 **根治待立项**：§七.1/§七.2 的「位置」列**一律改用段锚**（§决策 1 / §决策 3 / §决策 5 / 附录 A），不再写 `file:line` ⇒ B1.4 同批。另：指向 ADR-0068 行号的**历史记录**（`AGENTS.md:1347`、`.rddf/audits/2026-10-16-…:134`、`.rddf/state/decisions/…:48`、`docs/roadmap/2026-09-16-…:752/1149/1188`）按「历史段冻结」惯例**不动** |

### 已排除的替代方案（oracle 第 1/2 轮 + critic 第 1 轮共同确认）

1. 域列表写成 8 个 domain（`loop.*` + `harness.*` 并列 = ADR-0090 `:237` 字面「增列」）—— 会与 §决策 5「7 个 domain」字面冲突，且保留一个**空域**。
2. 改成别的三段式名（如 `harness.agent.decision`）—— `harness.turn.decision` 已由 critic 第 1 轮 + ADR-0090 `:96`/`:205` 三重锁定，改名等于把 1 处笔误换成 1 处新冲突。
3. 同时改 ADR-0068 §决策 3（`:88`）或 §决策 5（`:114`）—— 前者已正确；后者是**已签批内容**（双发过渡豁免），改动属超范围且有「篡改已签批决策」风险。
4. 改 §背景 `:41`/`:43` 或 `:151`/`:161` 的 `loop.*` 文字 —— 均为**历史事实陈述**，改名 = 伪造历史。
5. 借本次一并修 §决策 4 的「7 domain」失准 + 4 个无点号主题 + 附录 A 版本号 + ✅/👻 语义 —— 与本次「更正登记笔误」不同质，会把 3 行改动膨胀成 ~12 行。
6. 写 Status 段以「符合惯例」—— 紧邻前例未写；且本次是「登记笔误更正」而非「主题增删」，是否该占一个版本号存疑 ⇒ 改为并入 ADR-0090 实施 change（N4）。

## 四、验证证据（主会话实跑；oracle/critic 因 shell 权限被拒未能执行）

```
git diff --stat                                  # ADR-0068 (5+/3-) + ADR-0090 (2+/2-)，另加 .rddf/state/role.json（角色切换留痕）
grep -n "harness\.decision" docs/adr/adr-0068-*.md   # 仅 :89 的说明文字（非登记行）
grep -c "^| \`" docs/adr/adr-0068-*.md           # 95（HEAD 95，行数未变）
grep -rn "harness\.decision" --include=*.cpp --include=*.h --include=*.json src/ pdk/ examples/ tests/   # 零命中
grep -rn "loop\.\(turn\|decision\|done\|error\)" src/ pdk/ examples/   # 非 0（生产仍在发 loop.* ⇒ 本次未越界改生产代码）
grep -n "§决策 4" docs/adr/adr-0068-*.md docs/adr/adr-0090-*.md        # 零命中（段号引用已更正）
python3 tools/adr_lint.py                       # ✓ 所有 ADR 通过 lint 检查
python3 tools/docs_drift_audit.py               # SUMMARY: 0 DRIFT items, 0 WARNING items
```

## 五、复审（第 2 轮）

| 轮次 | 审查者 | 判定 |
|---|---|---|
| 1 | oracle `ses_ddce7ed25ffepAwzfUhuHZpXkT` | `判定: APPROVE` |
| 1 | critic `ses_ddce55b72ffeUCVTU9nXtyU3sz` | `APPROVE_WITH_CONDITIONS`（mergeable: yes / scope_exceeded: true / BLOCKER = 0） |
| 2 | oracle（同会话补齐复审：S1/S2/NIT-1/NIT-2 采纳后新增 diff） | `判定: BLOCK` —— 指针级 3 项（C1/C2/C3）：本轮脚注使 ADR-0068 +2 位移 ⇒ ADR-0090 的 8 处行锚失效 |
| 3 | oracle（复审：只验 C1/C2/C3 闭合 + 新增 diff） | `判定: PASS`（系统词表 = APPROVE）—— C1–C3 + C4/C5/C6 全部闭合；并点名推荐同批修 ADR-0091 `:229`（已采纳） |
| 2 | critic（同会话复审：S1/S2 闭合证据 + 本轮新增 diff） | 见 §六 |

**审查预算**：oracle 1 轮 + 1 次复审（BLOCK 后）+ 1 次闭合复审；critic 2 轮（上限 2）。**第 3 轮起需用户批准** —— 未触发。

## 六、审查结论汇总

| 轮次 | 审查者 | 判定行原文 | BLOCKER | 处置 |
|---|---|---|---|---|
| 1 | oracle | `判定: APPROVE（= 调用方口径 PASS；审查域 = 其他审查）` | — | 确认 3 处改动为「向已签批规则收敛」，运行时影响半径 = 0；产出 N1–N6 |
| 1 | critic | `mergeable: yes` / `scope_exceeded: true` / **APPROVE_WITH_CONDITIONS** | **0** | S1/S2 + NIT-1/NIT-2 → 全部采纳并修 |
| 2 | oracle | `判定: BLOCK（…阻塞项 = C1 行锚 :115→:117、C2 :20 残留 §决策 4、C3 连带 5 处行锚，均为指针级、~4 行可闭合、无语义决策）` | 3（指针级） | C1–C3 + C4/C5/C6 全部闭合 |
| 3 | oracle | `判定: PASS（系统词表 = APPROVE；C1/C2/C3 + C4/C5/C6 全部闭合；唯一残留为范围外的 ADR-0091 :229 行锚，建议同批 1 行修或登记 N7）` | 0 | ADR-0091 `:229` 同批修（已采纳） |
| 2 | critic | `mergeable: yes` / `scope_exceeded: true` / **APPROVE** | **0**，0 新 SHOULD_FIX | 第 1 轮 S1/S2/NIT-1/NIT-2 **逐行复核全部真正闭合**（无改一半、无新错）；3 条 NIT 均为可选 |

**最终结论**：**0 BLOCKER / 0 未闭合 SHOULD_FIX / mergeable: yes** ⇒ 可合入。
critic 第 2 轮明确写入的三处背书自洽性检查全部通过：① ADR-0068 `:69` 脚注（表下 blockquote，明示「无决策变更」）与 `:65`（7 项域列表）/`:117`（7 个 domain 计数）/`:115`/`:116`（破坏性变更 + 豁免条）/`:190`（⛔ 退役行）互不矛盾；② ADR-0090 `:20` 的「9 项」与句内 6 个逗号分组的映射 = 2+1+1+1+3+1 = 9，与 §七.1 表 9 数据行一一对应；③ ADR-0091 `:229` 的 `:196-197` 精确覆盖其处置语义（「`error_code` 字段」+「失败路径也发 end」两项均落在 `:197` 行内）。

**critic 第 2 轮 NIT 处置**：

| # | NIT | 处置 |
|---|---|---|
| NIT-1 | ADR-0068 `:69` 脚注与 `:190` 退役行应加「决策层退役；生产发射点待 ADR-0090 Phase 1 落地」限定语（生产仍在发 `loop.*`） | 📌 登记为 **N9** ⇒ **B1.4**（与 N1 同一时间差问题） |
| NIT-2 | ADR-0090 `:236` 的锚 `:115` 可写为 `:115-116`（同时覆盖同节豁免条） | ✅ **已采纳**（1 处字符级） |
| NIT-3 | `docs/roadmap/2026-09-16-pdk-chat-demo-evolution-roadmap.md:752/1149/1188` 的 `adr-0068-...:254` 指向 `session.resumed`，M3 修正实际在 `genome.committed` 行 = 现 `:258`；**改前即已指错**（非本轮引入） | 📌 登记为 **N10** ⇒ 历史 ship 台账按「历史段冻结」惯例**不改**，可选订正 |

## 七、关联

- 决策请求：`.rddf/state/decisions/2026-11-29-harness-turn-body-placement.md`（Q5b + E21 证据 + N1–N7）
- ADR-0090 审稿留痕：`.rddf/reviews/adr-0090.md`（第 1 轮 finding S-A = 定名 `harness.turn.decision`）
- 实施 change：ADR-0090 Phase 1（B1.1–B1.6，尚未立项）⇒ N1–N7 写入其 tasks.md
