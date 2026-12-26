# ADR-0096 v1.1 amendment：Verification 判据的分层、归属与账本断言口径

**日期**: 2026-12-22
**状态**: ✅ Approved（2026-12-22 作者批准 + 显式覆盖 24h cooling-off；oracle 1 轮 + critic 2 轮审稿记录见 `.rddf/reviews/adr-0096-v1-1-amendment.md`；D2 替换文本已落地 ADR-0096 正文）
⏳ tracking: pending（change 目录名不含 0096 ⇒ ADR-TRACKING-01 占位；归档后改 shipped）
**作者**: HydraForge Solo Dev（build agent 代拟）
**父决策**: [ADR-0096](adr-0096-loop-execution-scope-authority.md)（loop run 级执行作用域：provider / 取消域 / 预算 / 用量）
**关联文档**: [ADR-0094](adr-0094-meta-loop-harness-bridge.md)（D5 子引擎工具面 = 显式白名单）、[ADR-0097](adr-0097-subengine-capability-approval-audit.md)（工具面 / 审批 / 审计安全面，**不含 provider 传播**）、[loop-cleanup-plan-2026-12.md](../architecture/loop-cleanup-plan-2026-12.md) `L-C4`/`L-C5`/`L-C7`/`L-C9`、[loop-architecture-2026-12.md](../architecture/loop-architecture-2026-12.md)
**关联 change**: `backlog: loop-runtime-execution-scope-e1-5`（V1/V2/V5 的 9 个可测子项 + 2 处实现修复）、`backlog: loop-runtime-execution-scope-e2`（V3/V4 + V5-c/V6-c/V6-d）（两 improvement 已起草，待 rdd-builder P0 决策与立项；本文 D3 的归属矩阵由 E2 的批准动作裁决；D3.1 允许把子项转出到**具名** E1.5 change）
**AC 映射**: 本文 Verification V1–V3 = **批准落地时的一次性退出码断言**（逐字替换 / 条目形状 / 指针与 lint），**不对应任何实施 change AC**；实施侧的 AC 映射由 E2 improvement 与 ADR-0096 自身的「AC 映射」行承载
**审稿记录**: [.rddf/reviews/adr-0096-v1-1-amendment.md](../../.rddf/reviews/adr-0096-v1-1-amendment.md)
**批准依据**: 作者于 2026-12-22 显式批准本 amendment，并**显式覆盖 24h cooling-off**（用户指令原话：「A. 显式覆盖 24h cooling-off」）⇒ 同日落地 D2 替换文本（⚠ 覆盖风险由作者承担）

---

## 背景与问题

ADR-0096 的 Verification 章存在四类问题，使判据闸门失效：

- **① 两处窄组合不可达**：V1 的「**`meta_loop` 内**递归创建子引擎」与 V2 的「fork 分支内的 `generate_subgraph`」在当前实现下无对象可断言 ⇒ 只能长期不勾。
- **② 其余嵌套 / fork 路径是可达的，且带实现缺陷**：ADR-0096 D5 的适用范围含 `loop/run`、`loop/execute_plan`（`docs/adr/adr-0096-loop-execution-scope-authority.md:63-68`）；实现上 `register_react_support_tools_for_child()`（`pdk/loop_agent/src/pdk_entry.cpp:212`）会向 child engine 注册 `loop/process_task`（`:262-277`）与 `loop/execute_plan`（`:280-295`），而 `run_execute_plan()`（`:409-431`）**新建 child `DSLEngine`** ⇒ `loop/run → loop/execute_plan` 的嵌套对象**当前存在**。DSL fork 分支内的 `tool_call` 也**不被禁止** —— L-C7 只拒绝 fork 内的 `GENERATE_SUBGRAPH` 节点（`src/modules/parser/markdown_parser.cpp:45-86`），而 `lib/loop/fork_join.agent.md:19-42` 的 `task_a/b/c` 正是在 fork 分支内 `tool_call` `loop/process_task`；该工具**当前用 TLS provider + 空 token**（`pdk/loop_agent/src/pdk_entry.cpp:372-394`：`tls_parent_provider->generate(req, std::stop_token{})`）⇒ **provider 非 scope 权威**（违反 D2/D5）+ **取消未贯通**（违反 D2/V2）。⇒ 这两条判据**可测且必须保留**，且其未通过形态是「需实现修复」而非「补测试」。
- **③ 无归属残留**：V1/V2/V5/V6 中 8 个可测子项当前无 change 覆盖（E1 已归档；E2 主体范围为 V3/V4，objective 已附加「扩范围或另开 E1.5」警示）。
- **④ 循环依赖**：V6 的「ADR-0094 D4/D6/V7 旧测试迁移清单逐条闭合」含 **D4（per-invocation 预算）与 D6（usage 口径）两行**，而 E1 迁移矩阵把这两行标注为 **归属 E2**（归档 change `design.md` §6）⇒ **E2 开工前 V6 不可能闭合** ⇒ 与 objective Gate 1 的字面表述互锁。

**根因**：ADR-0096 把三类不同的东西写进同一条 Verification ——「本次必须证明什么」「该命题当前是否可达」「该命题归谁闭合」—— 于是不可达子项与可达但未覆盖的子项混在一起：前者永远勾不上，后者永远没人接。

**为什么现在做**：E1 已归档（commit `e34a5c9a`），E2 即将立项；若不先把判据收敛为「可测必测 / 不可达移出 / 跨切片归属显式化」并给出单一裁决点，E2 会继承同一批不可勾判据，且 E2 的单账本等式会缺少「不双写权威账本」这条反向指标基线（objective done-when #1 明确要求两条不变量有负向断言）。

## 决策

### D1 — 判据分三层，并标注子项性质

每个 Verification 子项必须且只能落在三类之一：

1. **可测必测** —— 当前切片必须以机判证据闭合；
2. **不可达移出** —— 当前语义下无对象可断言 ⇒ **移出该条可测范围** + 登记 future tracker + 写明「若将来某条件成立则重新裁决」的**触发条件**；
3. **跨切片归属** —— 属后续切片 ⇒ 在该条内**显式写出归属 change 与闭合时点**，本切片只闭合「本切片范围」。

每个**可测**子项还必须标注性质（两者成本与风险不同，不可混为「补测试」）：

- **补测试** —— 实现已满足判据，只缺断言；
- **需实现修复** —— 当前实现**违反**判据（如 fork 分支内 `loop/process_task` 用 TLS provider + 空 token）。

约束：

- 移出**不降低**已签批决策的强度：只改变「在哪个切片证明」；决策正文（D1–D5）与选项对比表**不改**。
- future tracker 必须写明触发条件与重新裁决路径；**禁止**「暂时不测」式无归属挂起。
- 「不可达」必须有实现/文档级证据（白名单实现、解析层拒绝函数），**不得以主观判断宣称**；且**不得**由一个窄路径的不可达推及同族其它路径（FT-1/FT-2 的教训）。

### D2 — ADR-0096 Verification 的逐条收窄（规范性替换文本）

本文经作者批准后，ADR-0096 §Verification 的 **V1 / V2 / V6 条目文本逐字替换**为下列文本（**V3 / V4 / V5 原文不变**；V5 / V6 的残留子项归属按 D3 处理），并在 §Verification 之后**新增** future tracker 段。

**V1（替换后）**

```
- [ ] **V1 provider 矩阵**：`set_llm_provider()` 同时满足 L3/L1；仅 `set_provider(ITurnProvider)` 时 harness 可用、meta-loop 返回 `ProviderNotConfigured`；同 turn 并行 `loop/meta_loop` + `calculate` 均成功；不同 session 的 run、以及同一 session 内**串行**的前后 `chat()` run 不串 provider；嵌套子引擎（至少覆盖 `loop/run` → `loop/execute_plan`）不串 provider；harness/chat 路径无 TLS 权威（legacy TLS 仅作显式 fallback）；provider 由宿主持有并存活至所有引用它的 run join，resolver / `RunScopeProvider` 仅为非拥有视图；以 provider 切换与析构顺序测试证明新旧 run 不互串 provider，且正常析构路径无悬垂。同一 session 并发 `chat()` 仍是**未支持**路径，不得据本项宣称合规；开放前须另立 change 并补并发 run 隔离判据。
```

**V2（替换后）**

```
- [ ] **V2 取消（含 `L-C9`）**：外部 token 与 `request_stop()` 分别覆盖 provider 中、工具中、`generate_subgraph` 生成中、DSL fork 分支中的 `tool_call` / `dsl_call`（含 `loop/process_task` 内 provider 调用）以及并行 tool worker 批次中；`dispose()` 生效；不配合 provider 的边界有测试与文档；取消后无残留注册项。
```

**V6（替换后）**

```
- [ ] **V6 构建与依赖**：PDK 头依赖/ABI/source 兼容检查；`hydraforge-pdk` 独立仓构建验证；ADR-0094 迁移清单中 **E1 范围**（D6 并行/取消、V7、`max_duration_sec` 不变、宿主工具不转发）逐条闭合（保留回归覆盖）；**D4（per-invocation 预算）与 D6（usage 口径）两行归 E2**，在 E2 验收时闭合。**独立 ABI 判定**必须记录对比基线 ref、所用工具/命令、报告路径与 `compatible` / `breaking` 结论 —— 独立仓重构建仅属 build/source 证据，**不得替代** ABI 判定。
```

**头部「残留子项归属」行（替换后）**

```
**残留子项归属（E1 已归档，当前无 change 覆盖）**：V1 同 turn `loop/meta_loop`+`calculate` / 同 session 串行前后 `chat()` run 的 provider 切换 / 嵌套子引擎（`loop/run` → `loop/execute_plan`）的 provider 传播 / provider 生命周期 / V2 外部 token→工具 / DSL fork 分支内 `tool_call`/`dsl_call` 的取消（含 `loop/process_task` 内 provider 调用）/ 外部 token→并行 worker / V5 回滚切换演练 / 「不双写权威账本」负向断言 / V6 独立 ABI 判定（D4·usage 两行已归 E2）⇒ 归属见本文 D3.2 原子归属矩阵。⚠ 其中 **嵌套子引擎** 与 **fork 分支内 `tool_call`/`dsl_call`** 当前**可达且带实现缺陷**（`loop/process_task` 用 TLS provider + 空 token，`pdk/loop_agent/src/pdk_entry.cpp:372-394`）⇒ 属「需实现修复」，**不是**「不可测子项」。
```

**新增 future tracker 段（置于 ADR-0096 §Verification 之后）**

```
### future tracker（由 ADR-0096 v1.1 amendment 移出的不可达子项）

- **FT-1 `meta_loop` 内递归创建子引擎** —— 仅该路径当前因子引擎工具面白名单而不可达（ADR-0094 D5；`pdk/loop_agent/src/pdk_entry.cpp:529-560` 只保留 `calculate` + `llama-default`）；**本项不得取代 V1 对既有 `loop/run` / `loop/execute_plan` 嵌套路径的判据**。触发条件：`meta_loop` 子引擎注册任何可创建 `DSLEngine` 的工具，或其模板出现此类调用。届时须另立 change 恢复对应 provider 隔离判据并验收后方可归档；该 change 同时引用 ADR-0097 的审批 / 审计 / 防递归清单（provider 判据仍归 ADR-0096）。
- **FT-2 fork 分支内的 `generate_subgraph`** —— 仅该节点组合当前被 L-C7 拒绝（`src/modules/parser/markdown_parser.cpp:45-86`）；**本项不得取代 V2 对既有 fork 内 `tool_call` / `dsl_call` 的取消判据**。触发条件：删除或绕过 `validate_no_generate_subgraph_in_fork`，或新增其它使该节点可执行的路径。届时须另立 change 恢复取消判据并验收后方可归档。
```

### D3 — 归属裁决点、原子归属矩阵与账本负向断言口径

#### D3.1 唯一裁决点

- **唯一裁决点 = E2 improvement 的批准动作**（`loop-runtime-execution-scope-e2` 的 `## Status:` 审批）。
- **默认归属**：全部**可测**残留子项一律归 **E2**。
- **转出条件**：仅当作者在该批准动作**之前**已批准一个**具名** E1.5 improvement + OpenSpec change，且其 `What Changes` **逐项**承接对应子项，才允许把该子项转出 E2。
- **不构成归属的表述**：只写「E1.5 或 E2」「另开 E1.5」「后续再说」，或仅在文档中出现关键词 —— 一律**不构成归属**；E2 的 `Out of Scope` 若排除某子项，**必须逐项引用该具名 change 名**。
- **失败条件**：任何可测子项在 E2 批准时无具名 change ⇒ **E2 不得进入实施**，相关 ADR V 项**不得勾选**。
- **时限**：全部子项最迟在 **E2 归档前**闭合。
- **拆分规则**：若 E2 立项时拆分为多个具名 change，则在**拆分批准动作**中对 D3.2 矩阵**逐行重新具名归属**；**拆分本身不构成转出豁免**（拆分后的每个 change 仍须逐行承接其矩阵行，否则相关 V 项不得勾选）。

#### D3.2 原子归属矩阵（每行 = 一个可独立验收的判据）

「已覆盖」指 E1 验收报告已有机判证据；「待补」子项的性质按 D1 标注。

| # | 子项（原子判据） | 性质 | 归属 |
|---|---|---|---|
| V1-a | 同 turn 并行 `loop/meta_loop` + `calculate` 均成功 | 补测试 | E2 |
| V1-b | 不同 session 的 run 不串 provider | 已覆盖（E1 AC-7） | — |
| V1-c | 同一 session 内**串行**前后 `chat()` run 的 provider 切换不互串 | 补测试 | E2 |
| V1-d | 嵌套子引擎（`loop/run` → `loop/execute_plan`）不串 provider，且不经 TLS 取 provider | **需实现修复** | E2 |
| V1-e | harness/chat 路径无 TLS 权威（legacy TLS 仅显式 fallback） | 补测试（断言补强） | E2 |
| V1-f | provider 生命周期：宿主持有并活到所有引用它的 run join；正常析构路径无悬垂 | 补测试（provider 切换 + 析构顺序） | E2 |
| V2-a | 外部 token → provider 中 / `generate_subgraph` 生成中 | 已覆盖（E1 AC-9） | — |
| V2-b | `request_stop()` → 工具中 | 已覆盖（E1 AC-9/AC-11） | — |
| V2-c | **外部 token → 工具中** | 补测试 | E2 |
| V2-d | **DSL fork 分支内 `tool_call` / `dsl_call`（含 `loop/process_task` 内 provider 调用）的取消** | **需实现修复**（现用 TLS provider + 空 token） | E2 |
| V2-e | 外部 token → 并行 tool worker 批次 | 补测试 | E2 |
| V2-f | `dispose()` 生效 + 取消后无残留注册项 | 已覆盖（E1 AC-11/AC-12） | — |
| V2-g | 不配合 provider 的取消边界有测试与文档 | 已覆盖（E1 AC-13：旧断言保留 + design.md §7 边界说明） | — |
| V3-* | 预算真值表全部子项 | 需实现修复 + 补测试 | E2 |
| V4-* | 单账本全部子项 | 需实现修复 + 补测试 | E2 |
| V5-a | 旧签名 / 入参 schema / per-invocation 回归 | 已覆盖（E1 AC-14..AC-18） | — |
| V5-b | 实际回滚切换演练（切换开关后重跑对照） | 补证 | E2 |
| V5-c | **「不双写权威账本」负向断言**（定义见 D3.3） | 补测试 | E2（**优先**） |
| V6-a | 发布头清单 + standalone 构建/测试 + 全量回归 | 已覆盖（E1 AC-20..AC-24） | — |
| V6-b | ADR-0094 迁移矩阵 E1 范围逐条闭合 | 已覆盖（E1 AC-19） | — |
| V6-c | **独立 ABI 判定**（基线 ref + 工具/命令 + 报告路径 + `compatible`/`breaking` 结论） | 补证 | E2 |
| V6-d | D4（per-invocation 预算）/ D6（usage 口径）两行 | E2 自身范围 | E2 |
| FT-1 | `meta_loop` 内递归创建子引擎 | 不可达（不勾） | 触发条件成立时另立切片 |
| FT-2 | fork 分支内的 `generate_subgraph` | 不可达（不勾） | 同上 |

#### D3.3 「不双写权威账本」负向断言的定义（供 E2 直接引用）

在同一 run 内，以**账本签发**的 `run_id` + `call_id` 关联一次真实 provider 响应。

⚠ **关联键的前置条件**：as-built 契约层**没有** response id —— `TurnUsage`（`include/agenticdsl/contract/illm_turn.h:44-52`）与 `ChatResult`（`include/agenticdsl/pdk/chat_session.h:289-302`）均无该字段，`include/` 全域无 `provider_response_id` ⇒ **`run_id` / `call_id` 须由账本在 E2 落地时签发**（run 内单调唯一；禁止拿 provider 返回值或时间戳充当关联键）。该字段的落地属 E2 实现范围（design.md 承接），本文只固定**断言口径**。

对每个用量维度 `d`（`input_tokens` / `output_tokens` / `cost_usd`，**分别比较，不得跨维度相加**）：

- 若 provider 返回精确值 `U(d)`，则**根账本**读数为 `U(d)`，且每个**适用于该路径**的投影 `p`（`HarnessRunResult`/`ChatResult`、`CostTracker`、`ToolUsage` 聚合、事件聚合）分别满足 `project(p, call_id, d) == U(d)`；
- **任何消费者不得把多个投影相加作为总用量**（禁止 `harness + CostTracker + ToolUsage + 事件` 求和）；
- 根账本对该 `call_id` 的**扣费提交次数必须 == 1**；将同一 usage 经工具链再次投递后，根账本读数与扣费提交次数**均不得变化**；
- provider 未返回 usage 时必须标 `unavailable`，**禁止以 0 参与等式**；估算值必须标 `estimated`，**不得与精确值混算**；
- 投影不适用时须显式标 `not_applicable`；按契约应存在却缺失 ⇒ 判定 **FAIL**；
- 至少一条测试路径要求**全部投影适用**，并另设「重复 usage 不二次扣费」的反向用例。

## 选项对比

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. 判据三层分类 + 原子归属矩阵 + 单一裁决点 + 逐投影账本断言（本文）** | ✅ 采纳 | 不可达子项有窄化出口、可达子项不被误豁免、每个可测子项有具名归属与闭合时点、账本断言在数学上成立 ⇒ 勾选闸门恢复可判 |
| B. 把「嵌套 / fork」整体移出（本文初稿） | ❌ 否决 | `loop/run → loop/execute_plan` 嵌套与 fork 内 `tool_call` **当前存在**（`pdk/loop_agent/src/pdk_entry.cpp:212-431`、`lib/loop/fork_join.agent.md:19-42`）⇒ 移出会把「TLS provider + 空 token」的现存缺陷一并豁免 |
| C. 保留原判据，靠补测强行闭合 | ❌ 否决 | FT-1 / FT-2 两个窄组合无可测对象 ⇒ 只能靠无判别力的假用例或永久不勾 ⇒ 假绿与死锁二选一 |
| D. 保留原判据并接受长期未勾 | ❌ 否决 | 判据失去闸门作用（done-when #1 不可达、Gate 1 循环依赖），缺口仍无归属 |
| E. 直接删除不可达子项 | ❌ 否决 | 丢失「将来语义成立时必须重新裁决」的信息 ⇒ 未来开放时静默漏测 |
| F. 「不双写」按投影**求和**等于根账本 | ❌ 否决 | 四处投影皆为 `U` 时和为 `4U ≠ U` ⇒ 等式仅在 `U=0` 成立 ⇒ 退化为零用量假绿 |
| G. 另立新 ADR 全面重写 ADR-0096 的 Verification | ❌ 否决 | 决策正文（D1–D5）未变，重写成本与审查面不成比例 |

## 后果 / 代价

**正面**

- ADR-0096 的 Verification 恢复为可判闸门：每条都有「本切片范围」、每个可测子项都有具名归属与闭合时点；
- 两个**现存实现缺陷**（fork 内 `loop/process_task` 的 TLS provider + 空 token、嵌套子引擎的 provider 传播）被显式纳入判据并承接到 E2，而不是被「不可达」论证掩盖；
- E2 的单账本等式获得**数学上成立**的反向指标基线（D3.3），且「不双写」负向断言明确优先；
- Gate 1 与 done-when #1 的循环依赖被切断（objective 侧口径已同步修正）。

**负面 / 风险**

- FT-1 / FT-2 移出期间，若将来开放 `meta_loop` 内递归或 fork 内 `generate_subgraph`，**必须**先读 future tracker 再实施 —— 该约束依赖人读文档，**无机械守卫**；
- 收窄后的 V1 / V2 文本仍比原始意图弱（不含 `meta_loop` 递归与 fork 内 `generate_subgraph` 两个窄组合）⇒ 风险由「不可测的强判据」转移为「可达路径的强判据 + 显式 future tracker」；
- E2 的范围显著扩大（8 个可测子项 + 2 项实现修复）⇒ 估时与切片粒度需重估，可能需要拆成 E2a（补测 + 缺陷修复）与 E2b（预算/账本）两段；
- 本文是规范性修订 ⇒ 批准后须在**同一批准动作**内完成同步，否则两文档口径分叉：**①** ADR-0096 的 §Verification 文本（V1/V2/V6 替换 + future tracker 段）与头部指针；**②** ADR-0096 头部「残留子项归属」行（替换文本见 D2）；**③** objective §10 的 E2 候选范围；**④** objective §11 台账中已被本文推翻的「两子项不可测」表述；**⑤** ADR-0096 的「关联 change」/「AC 映射」行的实施侧回填（随 E2 立项发生）。
- 24h cooling-off ⇒ E2 的**实施**不得早于本文批准（立项与设计筹备可先行）。

**回滚**

- 可撤回本文、回到 ADR-0096 原文判据；代价是重新接受「永久未勾 + 缺口无归属 + 现存缺陷被掩盖」的状态。
- **不得**以撤回本文为由，把已移出的 FT-1 / FT-2 子项当作「已通过」。

## Verification（可勾选验收判据）

本文经作者批准后，以下判据须全部成立（**退出码断言**，可直接复制执行）：

- [ ] **V1 替换文本落地**（逐字相等 + 条目形状）：

```bash
python3 - <<'PY'
import pathlib, re
adr = pathlib.Path("docs/adr/adr-0096-loop-execution-scope-authority.md").read_text()
amd = pathlib.Path("docs/adr/adr-0096-v1-1-amendment-verification-testability.md").read_text()
blocks = re.findall(r"```\n(- \[ \] \*\*V[126][^\n]*)\n```", amd)
assert len(blocks) == 3, f"amendment V 替换块数异常: {len(blocks)}"
hdr = re.findall(r"```\n(\*\*残留子项归属[^\n]*)\n```", amd)
assert len(hdr) == 1, f"amendment 头部替换块数异常: {len(hdr)}"
norm = lambda s: re.sub(r"^- \[[ x]\] ", "", s)
for b in blocks:
    key = re.match(r"- \[ \] \*\*(V[126])", b).group(1)
    m = re.search(r"(?m)^- \[[ x]\] \*\*" + key + r"[^\n]*", adr)
    assert m, f"ADR-0096 缺 {key} 条目"
    assert norm(m.group(0)) == norm(b), f"{key} 未逐字替换"
m = re.search(r"(?m)^\*\*残留子项归属[^\n]*", adr)
assert m, "ADR-0096 缺「残留子项归属」行"
assert m.group(0) == hdr[0], "「残留子项归属」行未逐字替换"
assert re.search(r"(?m)^- \*\*FT-1 ", adr), "缺 FT-1 条目"
assert re.search(r"(?m)^- \*\*FT-2 ", adr), "缺 FT-2 条目"
print("OK: V1/V2/V6 + 头部「残留子项归属」行逐字替换，FT-1/FT-2 就位")
PY
```

- [ ] **V2 V1–V6 条目数与顺序不变（V1..V6 各一条）**：

```bash
python3 -c 'import pathlib,re; s=pathlib.Path("docs/adr/adr-0096-loop-execution-scope-authority.md").read_text(); ids=[int(x) for x in re.findall(r"(?m)^- \[[ x]\] \*\*V([0-9]+)(?=\s|：|\()",s)]; assert ids==list(range(1,7)),ids; print("OK: V1..V6", ids)'
```

- [ ] **V3 指针 + 归属落地 + lint**：

```bash
grep -qE 'adr-0096-v1-1-amendment' docs/adr/adr-0096-loop-execution-scope-authority.md || exit 1
grep -qE '^- \[[ x]\] \*\*V6.*D4.*usage.*归 E2' docs/adr/adr-0096-loop-execution-scope-authority.md || exit 1
! grep -q 'DSL fork 分支（L-C7 解析层拒绝' docs/adr/adr-0096-loop-execution-scope-authority.md || exit 1
python3 tools/adr_lint.py; echo "adr_lint exit=$?（exit 0 只代表无 ERROR；WARNING 须单列披露）"
python3 tools/check_adr_status_parity.py
```

（第三条为**负向检查**：D2 落地后 ADR-0096 头部「残留子项归属」行不得再保留「DSL fork 分支（L-C7 解析层拒绝 …）」这一**已被本文推翻**的表述 —— 该路径当前可达，属「需实现修复」。）

- [ ] **V4 归属矩阵被 E2 逐项承接**：E2 improvement（`.rddf/improvements/loop-runtime-execution-scope-e2.md`）的 `What Changes` 中，D3.2 矩阵的每个「归属 = E2」原子行都有对应条目；`Out of Scope` 中若排除某原子行，必须引用一个**具名** E1.5 change。
  判定：人工对拍 + 归档时由 verifier 逐行核对（E2 验收报告内留证据）。

- [ ] **V5 objective 侧同步（同一批准动作内完成）**：objective 侧两处修订须在本文批准的**同一动作**内完成 ——
  ① §10 的 E2 候选范围行（原逐字含「——范围仅 ADR-0096 V3/V4」）⇒ 该句已于 2026-12-22 **提前消除**（planner 切片裁决 + §10 同步，commit `2d490742`）；本项保留为**回归断言**（§10 不得回退为旧句）；
  ② §10 的 E2 候选范围备注与 §11 台账 decision 行（原逐字含「两子项在当前语义下**不可测**」）⇒ 以 §11 **append-only 纠正行**（第 160 行，`**纠正上一行的「嵌套 / fork 两子项在当前语义下不可测」**：该结论不成立`）推翻，**不得改写 §11 历史台账行**（第 159 行原文保留 —— append-only 口径）。
  判定：只扫 **§10 当前正文**（两条负向检查）+ 检查 **§11 纠正行在场**；**不扫 §11 历史台账旧行**（历史行合法保留被推翻的表述）。

```bash
python3 - <<'PY'
import pathlib
s = pathlib.Path(".rddf/roadmap/objectives/objective-loop-runtime-hardening.md").read_text()
sec10 = s.split("## 10. next_sprint_candidates", 1)[1].split("## 11.", 1)[0]
assert "——范围仅 ADR-0096 V3/V4" not in sec10, "§10 仍含旧范围句"
assert "两子项在当前语义下" not in sec10, "§10 仍含「两子项在当前语义下」旧表述"
key = "**纠正上一行的「嵌套 / fork 两子项在当前语义下不可测」**：该结论不成立"
assert key in s, "§11 缺 append-only 纠正行"
print("OK: §10 无旧范围/不可测句，§11 纠正行在场")
PY
```

## 与主 ADR 的关系

- 本文是 **ADR-0096 的规范性 v1.1 修订**：改 §Verification 的判据文本与其归属 / 勾选 / 账本断言口径；**D1–D5 决策正文、选项对比表、后果 / 代价章、章节标题、Status 行不变**。
- 本文不削弱任何已签批决策：移出的只有**两个窄组合**（`meta_loop` 内递归、fork 内 `generate_subgraph`），且**可达**的嵌套 / fork 判据全部保留并承接实现修复。
- 与 ADR-0094 D5（子引擎工具面白名单）、L-C7（fork 内 `generate_subgraph` 拒绝）一致 —— 本文据其**既有实现事实**判定窄组合不可达，不新增行为约束。
- 与 ADR-0097 的分工：ADR-0097 管子引擎的**工具面 / 审批 / 审计**，**不管 provider 传播**；provider 判据仍归 ADR-0096（FT-1 触发的未来 change 须同时引用 ADR-0097 的安全前置清单）。
