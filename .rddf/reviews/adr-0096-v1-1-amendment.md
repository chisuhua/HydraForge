# ADR-0096 v1.1 amendment — 审稿记录

- **对象**：`docs/adr/adr-0096-v1-1-amendment-verification-testability.md`（ADR-0096 的规范性 v1.1 修订草案）
- **日期**：2026-12-22
- **角色**：architect（build agent 代拟，Solo Dev 模式）
- **最终判定**：🔍 **Proposed**（待作者批准 + 24h cooling-off 后方可转 Accepted，并据此修改 ADR-0096 正文）
- **审查链**：oracle 1 轮 **REJECT**（4 BLOCKER）→ 处置后 critic 1 轮 **APPROVE_WITH_CONDITIONS / 0 BLOCKER**（3 SHOULD_FIX + 2 NITS）→ 处置后 critic 复审 **APPROVE_WITH_CONDITIONS / 0 BLOCKER**（3 SHOULD_FIX + 1 NIT，断言质量类，已处置）
- **预算**：oracle 1 轮 + critic 1 轮 + 复审 1 轮（arch 档上限内）；复审只验闭合

## 意图检查点处置记录（architect 路径）

- **意图**：已定 —— 「把 ADR-0096 的 Verification 判据收敛到当前语义下可测、且每个可测子项有具名归属与闭合时点的形式」，并给出归属矩阵 + 账本负向断言口径。
- **歧义**：存在 ≥2 种合理解读 —— oracle 第 1 轮「下一步」第 2 条点名：本次判定采用 **ADR-0096 D5 的全部子引擎范围**；若「嵌套」原意仅指 `meta_loop → meta_loop`，则必须明文收窄。**本次裁决**：采用**较宽读法**（D5 范围含 `loop/run` / `loop/execute_plan`），并在 amendment 的 D2 替换文本与背景章**明文写死**该读法（V1 替换文本点名「嵌套子引擎（至少覆盖 `loop/run` → `loop/execute_plan`）」）；未采用窄读法替代既有路径的判据。
- **metis**：未在 architect 路径先行调用（意图已定且无 ≥2 读法之外的需求缺口枚举需求）；E2 立项阶段的 metis gap 分析**后置发生**，其产出的 `call_id` 修正已并入本文 D3.3（作为**材料**引用，非判定）。

## oracle 第 1 轮（REJECT，4 BLOCKER）处置

| BLOCKER | 要点 | 处置 | 证据 |
|---|---|---|---|
| B1 | 「嵌套 / fork 不可达」论证**过宽**：`loop/run → loop/execute_plan` 嵌套**存在**（`register_react_support_tools_for_child` 向 child 注册子引擎工具，`run_execute_plan` 新建 child `DSLEngine`）；L-C7 只拒 fork 内 `GENERATE_SUBGRAPH`，**不拒** fork 内 `tool_call`（`lib/loop/fork_join.agent.md:19-42` 的 `task_a/b/c` 即 fork 内 `loop/process_task`，该工具现用 TLS provider + 空 token） | **恢复** V1「嵌套子引擎不串 provider」与 V2「DSL fork 分支内 `tool_call`/`dsl_call` 的取消」判据；future tracker **窄化**为两个窄组合并加「不得取代既有路径判据」的负向声明；两项实现缺陷纳入 D3.2 矩阵并标「需实现修复」 | critic 复审确认 B1 已闭合（V1/V2 文本、FT-1/FT-2 措辞、实现事实逐条核对） |
| B2 | 归属矩阵「E1.5 或 E2」二选一 = 悬置；且关键词落进 `Out of Scope` 也能过机判 | D3.1 改为**单一裁决点**（E2 improvement 批准动作）+ 默认全归 E2 + 「E1.5 必须是具名 improvement + change 且逐项承接」+「关键词不构成归属」+「无可具名 change ⇒ E2 不得进入实施，相关 V 项不得勾」；D3.2 拆成**原子行**并加「性质」列（补测试 / 需实现修复 / 已覆盖） | critic 复审确认 B2 已闭合 |
| B3 | 「四处投影**相加** == 根账本」数学上不成立（四处皆 `U` ⇒ 和为 `4U ≠ U`，仅 `U=0` 成立 ⇒ 零用量假绿） | D3.3 改为**逐投影逐维度分别相等** + 扣费提交次数 == 1 + 重复投递不改变账本 + `unavailable`/`estimated`/`not_applicable` 与「契约缺失 ⇒ FAIL」四态区分；选项对比表保留「求和版」为已否决项并记 `4U ≠ U` 理由 | critic 复审确认 B3 已闭合（与 ADR-0096 D4 / V4 原文逐条对得上） |
| B4 | Verification 是「打印供人看」而非退出码断言；含字面 `...` 占位 | 全部改为退出码断言：python 逐字相等 + `ids == list(range(1,7))` 顺序断言 + `grep -qE`；删除字面占位；lint 口径改注「exit 0 只代表无 ERROR，WARNING 单列披露」 | critic 复审确认 B4 已闭合（正则与形状逐条核对；V2 顺序断言实测 PASS） |

## critic 第 1 轮（APPROVE_WITH_CONDITIONS，0 BLOCKER）处置

| finding | 处置 |
|---|---|
| SHOULD_FIX-1：V2 替换文本的「不配合 provider 的边界有测试与文档」在 D3.2 无对应原子行 | D3.2 补 `V2-g` 行（已覆盖 —— E1 AC-13：旧断言保留 + design.md §7 边界说明） |
| SHOULD_FIX-2：落地同步清单不完整（ADR-0096 头部「残留子项归属」行含已被推翻的「DSL fork 分支（L-C7 解析层拒绝 …）」；objective §10 + §11 台账同样过时） | D2 新增「头部『残留子项归属』行」替换块（并扩展 V1 断言脚本同时校验该行逐字相等）；V3 断言块加负向检查；**新增 Verification V5**（objective §10 + §11 两处逐字锚点的负向检查）；后果章同步清单由 2 项扩为 5 项 |
| SHOULD_FIX-3：后果章的「E2a/E2b 拆分」与 D3.1 机制脱节 | D3.1 末行补「拆分规则」：拆分批准动作内对 D3.2 矩阵逐行重新具名归属，**拆分本身不构成转出豁免** |
| NIT-1：`grep -qE '^- \[ \] \*\*V6'` 钉死未勾态，闭合后重跑假红 | 改为 `^- \[[ x]\] \*\*V6` |
| NIT-2：头部「AC 映射」为模板残留（本文 V1–V3 不映射任何 change AC） | 改写为「本文 Verification V1–V3 = 批准落地时的一次性退出码断言，**不对应任何实施 change AC**」 |

## critic 复审（APPROVE_WITH_CONDITIONS，0 BLOCKER）处置

| finding | 处置 | 验证 |
|---|---|---|
| SF-R2-a：V5 的机判锚点 `两子项不可测` 在 objective 中**不存在**（实为「两子项在当前语义下\*\*不可测\*\*」）⇒ 断言假绿 | 锚点改为逐字子串 `两子项在当前语义下` | 实测：现状 grep **命中** ⇒ 断言当前 **exit 1**（判别力成立）；修订后应 PASS |
| SF-R2-b：V5 文本要求覆盖 §10，机判未覆盖 | 增补第二条负向检查 `——范围仅 ADR-0096 V3/V4`（实测只命中 `:127`，无误伤） | 实测：现状 grep **命中** ⇒ 断言当前 **exit 1** |
| SF-R2-c：D3.3 关联键符号混用（声明无 response id，公式仍写 `response_id`） | 3 处 `response_id` → `call_id`（`project(p, call_id, d)`、「根账本对该 `call_id` 的扣费提交次数」等） | `grep -c response_id` 现为 1（仅「前置条件」段的叙述性提及） |
| NIT：V5 条目文本应对 objective 原文做逐字引用 | V5 文本改为逐字引用 + 指明两处位置（§10 候选范围行 / §10 备注 + §11 台账 decision 行） | — |

## V5 断言口径修正（用户裁决 A，2026-12-22）

- **冲突**：原 V5 第二条负向检查 `! grep -q '两子项在当前语义下' .rddf/roadmap/objectives/objective-loop-runtime-hardening.md` 扫全文，命中 §11 append-only 历史台账第 159 行（该行原文合法保留被推翻的表述，§11 已由第 160 行 append-only 纠正）；不改历史行则该项永远 FAIL，改历史行即破坏 append-only。
- **裁决**：用户选 **A** —— 保留 §10 现状（「——范围仅 ADR-0096 V3/V4」已提前消除，commit `2d490742`）+ §11 第 160 行 append-only 纠正行；修正 V5 机判断言。
- **修正**：① anchor 1 记为**已提前满足的回归断言**（§10 不得回退旧范围句）；② anchor 2 改为**不扫 §11 历史台账**、只扫 §10 当前正文两条负向检查 + 检查 §11 纠正行在场（exit 0 断言）。
- **判别力实测**：修正后脚本 PASS（§10 无旧范围/不可测句 + §11 纠正行在场）。
- **范围**：仅 Verification V5 的机判断言形态；D1–D3 决策正文、选项对比、后果章不变 ⇒ 不构成决策变更，不另开 oracle/critic 轮次（预算已用尽）。

## 作者批准与 D2 落地（2026-12-22）

- **批准**：作者显式批准本 amendment，并**显式覆盖 24h cooling-off**（用户指令原话：「A. 显式覆盖 24h cooling-off」）⇒ 同日转 ✅ Approved 并落地 D2（⚠ 覆盖风险由作者承担）。
- **落地内容**（ADR-0096 正文）：V1/V2/V6 条目文本逐字替换；头部「残留子项归属」行逐字替换；§Verification 后新增 future tracker（FT-1/FT-2）；头部补「修订记录」指针 + 关联 change / AC 映射回填（E1.5/E2 backlog 指针）。
- **验证**：amendment Verification V1–V5 断言实测全 PASS（V1 逐字相等 + 条目形状、V2 ids==1..6、V3 指针/归属负向检查 + adr_lint exit 0 + status parity exit 0、V5 objective §10/§11 断言 OK）；V4 归属矩阵由 E2 归档时 verifier 逐行核对。

## 外部材料（非判定）

- **metis（E2 立项 gap 分析）** 提出的 `provider_response_id` 不存在（as-built 契约层无 response id / `run_id`）经复核属实（`TurnUsage`、`ChatResult`、`include/` 全域均无）⇒ 并入 D3.3「关联键的前置条件」段：`run_id` / `call_id` 由账本在 E2 落地时签发，本文只固定断言口径。metis 输出为**材料**，不构成判定。

## 本次未做 / 移交

- **ADR-0096 正文已落地**：D2 的替换文本（V1 / V2 / V6 + 头部「残留子项归属」行 + future tracker 段）+ 指针/关联 change/AC 映射回填已于 2026-12-22 在批准同一动作内完成（作者显式覆盖 24h cooling-off）；amendment Verification V1–V5 断言实测 PASS。
- **objective 侧修订**（§10 候选范围、§11 台账两处过时表述）属 planner 写集：§10 已于 2026-12-22 提前同步（commit `2d490742`）；§11 以第 160 行 append-only 纠正行推翻旧表述；Verification V5 的机判断言已按用户裁决 A 修正（见上节）。
- **ADR-0095 / 0097 / ADR-0023 v1.1 的指针回填**不在本文范围，仍待 architect 窗口处理。
