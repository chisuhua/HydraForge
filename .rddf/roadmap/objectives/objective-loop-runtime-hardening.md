---
id: objective-loop-runtime-hardening
status: active
created: 2026-12-22
last_revised: 2026-12-28
review_by: 2027-03-22
owner: rdd-planner
priority: P1
manual_deps: []
supersedes: null
theme: loop runtime hardening：run 级执行作用域（provider/取消/预算/用量）+ 子引擎安全契约（ADR-0095/0096/0097 + ADR-0023 v1.1）
---

# Objective: objective-loop-runtime-hardening

## 1. 驱动诊断（Why now）

- **决策已签批、实施未开始**：2026-12-21 一次性签批 loop 决策包四篇 —— ADR-0094（as-built）、
  ADR-0095（默认路径收敛）、ADR-0096（run 级执行作用域）、ADR-0097（子引擎工具面/审批/审计），
  外加 ADR-0023 v1.1 amendment（错误信封 lossless wire code）。四篇的「关联 change」目前全部是
  `backlog: <name>` 占位（ADR-0095/0096/0097/0023-v1.1）⇒ **决策已决但没有落地载体**，
  是当前 loop 线最大的悬空。
- **阶段 A 已完成、阶段 B 未启动**：ADR-0095 阶段 A（显式 `enable_turn_loop=true` 缺 provider/harness
  ⇒ `ProviderNotConfigured` fail-fast，不再静默回落 legacy）随 commit `19313ef9` 落地；**阶段 B
  （默认翻转 `enable_turn_loop` 默认值）受时间窗约束**，未到窗口不得翻。
- **E1/E2/E3 三段缺口可数**：ADR-0096 V1/V2/V5/V6（provider resolver/bundle、取消域贯通、兼容/回滚、
  构建与依赖）= E1；V3/V4（父子预算真值表、单账本多投影）= E2；ADR-0097 V1–V6（两轴矩阵、错误码语义、
  审批传播、默认安全、宿主工具默认关闭、迁移）= E3。三段各自可独立验收，**不得捆成一个 change**。
- **不做编排的后果**：run 级执行作用域没有单一权威 ⇒ 并行 worker 无 provider、取消域断裂、预算双计/失控、
  用量双计四条缺陷会随 demo/config 逐步暴露，且每次暴露都要在生产路径上返工。
- **窗口事实**：ADR-0095 签批日 = 2026-12-21 ⇒ 阶段 B 最早「签批后 1 个 Sprint 且阶段 A 观察 ≥5 个工作日」之后。默认暴露与默认翻转分轨约束：**默认暴露 `loop/meta_loop`**（含 demo/推荐配置）的技术前置为 Gate 4 三项（ADR-0094 状态处置、ADR-0096 E1/E2、ADR-0097 最小安全闭环），技术前置满足后是否默认暴露仍须作者裁决（ADR-0095 D3/V7）；**默认翻转 `enable_turn_loop`**（阶段 B，即翻转 `AgentConfig.enable_turn_loop` 字段默认值与 JSON 缺省值）以 ADR-0095 D4 与 Gate 3 四条件为准 —— D4 明文「不需要等待完整 E1/E2」，且 D4「前置硬条件」与 Gate 3 四条件均未将 E1/E2 完整闭合或 E3 最小安全闭环列为默认翻转前置（D3/V7 的该前置只约束默认暴露）。单个 demo/config 显式配置 `enable_turn_loop: true` 属显式开启，不属阶段 B 默认翻转。E1/E2/E3 的闭合状态既不替代也不增设 Gate 3 的任何条件。
  `enable_turn_loop`。

## 2. 目标愿景 + 完成判据（done-when）

**愿景**：loop runtime 具备**单一跨层权威** —— 每次 `chat()` 建立一个根 run scope，provider / 取消域 /
预算 / 用量全部挂在它上面；子引擎（`loop/meta_loop`/`loop/run`/`loop/execute_plan`）在默认安全面
（工具面 `isolated` + 审批面 fail-closed）内运行，不自签权限、不借用 TLS 权威。

**done-when（全部满足才算完成）**：

1. ADR-0096 V1–V6 全部有**可机判证据**（表驱动测试 + 端到端测试 + 构建/依赖证据），且
   「**不双写权威账本**」「**不回退 TLS 权威路径**」两条不变量有负向断言。
2. ADR-0097 V1–V6 全部有证据：两轴矩阵表驱动、错误码语义可穿透 ADR-0023 v1.1 信封、
   审批传播（父拒绝⇒子拒绝 / 只问一次 / 只审计一次 / 无死锁）、默认安全（无非测试路径
   `make_test_auto_callback(true)` 继承 / 无 `uncensored` 逃生口 / 生成图不自签权限）、
   宿主工具默认关闭的负向测试、迁移清单。
3. ADR-0095 V1–V7 全部有证据，其中 **V7 暴露分离**成立：默认 harness 不自动暴露 `loop/meta_loop`；
   阶段 B 默认翻转在时间窗 + 前置条件同时满足后执行并留证。
4. ADR-0023 v1.1 V1–V5 全部有证据（wire code 端到端无损 + round-trip + 优先级/冲突 + 信封/投影/事件 +
   不变量与兼容），且 wire code 能穿过 ADR-0096/0097 的子引擎/审批/审计边界。
5. **ADR 指针回填**：ADR-0095 / 0096 / 0097 / ADR-0023 v1.1 的「关联 change」由 `backlog: <name>`
   改为实际 change 名 + AC 映射；ADR-0094 D4/D6/V7 的旧条款与旧测试断言按迁移清单**逐条闭合**
   （保留回归覆盖，不删断言）。
6. **默认路径迁移**：demo / 示例 / 测试夹具 / 外部默认配置清单逐条处置（显式 legacy 显式化、
   `loop/meta_loop` 过渡期 pin），`hydraforge-pdk` 独立仓构建验证通过。

## 3. 架构依据

| ADR | 决策要点 | 本 objective 的位置 |
|---|---|---|
| [ADR-0090](../../docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md) | turn loop 归 harness；`max_turns` 用尽不是错误 | 上游语义约束（不重开） |
| [ADR-0091](../../docs/adr/adr-0091-native-tool-calling-protocol.md) | 能力位 fail-fast（`CapabilityUnknown`） | ADR-0095 阶段 A 依据 |
| [ADR-0092](../../docs/adr/adr-0092-external-tool-security-defaults.md) | 审批判据归属（`IExecutionPolicy` + 注册元数据 + transport） | ADR-0097 审批面依据 |
| [ADR-0094](../../docs/adr/adr-0094-meta-loop-harness-bridge.md) | harness→meta-loop 桥接（as-built 签批）；**D4/D6/V7 的已知限制由 ADR-0096 取代** | 迁移清单来源 |
| [ADR-0095](../../docs/adr/adr-0095-default-loop-path-convergence.md) | 默认路径收敛；阶段 A 已落地，阶段 B 受时间窗约束 | 默认翻转 + 迁移矩阵 |
| [ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md) | run 级执行作用域是 provider/取消/预算/用量唯一跨层权威 | **E1 + E2 主依据** |
| [ADR-0097](../../docs/adr/adr-0097-subengine-capability-approval-audit.md) | 子引擎工具面 `isolated` 默认 + 审批面独立 + 审计 + 宿主转发默认关闭 | **E3 主依据** |
| [ADR-0023 v1.1 amendment](../../docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md) | 错误信封 lossless wire code + 字段优先级 | E2/E3 的错误语义底座（C3 已落地部分） |

## 5. 反例（不做什么 / 已否决的路径）

- **不再加 TLS 权威路径**：`tls_parent_provider` 不得作为 provider 权威（ADR-0096 D5 回滚边界）。
- **不双写两个权威账本**：harness usage + CostTracker + ToolUsage + 事件用量**禁止相加**（ADR-0096 D4）。
- **不把 `ILLMProvider*` 临时塞进 `ToolCallContext`**（ADR-0096 选项 C 已否决 ⇒ 禁止诱发第二次临时上下文设计）。
- **不引入通用 `uncensored` 逃生口**；回滚只能退到更严格的 `isolated`/fail-closed（ADR-0097 D3/D5）。
- **不在 E1/E2/E3 夹带**：`max_turns`/事件/重放改造、结构化并发、宿主工具转发开放、硬实时取消/强杀 provider。

## 9. 目标依赖与 Decision Gate

### 9.1 前置 objective 依赖

无（本 objective 为本仓 loop runtime 线首个子 objective）。

外部前置（不在本 objective 内实现，但被其引用）：

- ADR-0095 阶段 A（已完成，commit `19313ef9`）—— 阶段 B 的技术前置。
- ADR-0023 v1.1 C3 实现（已落地）—— E2/E3 错误码透传的底座。
- ADR-0094 as-built 签批（已落地，commit `38d0ae04`）—— E1 的被迁移方。

### 9.2 Go / No-Go Decision Gate

**Gate 1（E1 → E2）**：E1（provider resolver/bundle + run scope + 取消域贯通 + 兼容/回滚 + 构建/依赖）
经 verifier 逐条验收通过 ⇒ 才开 E2。**E1 不过 ⇒ E2 不启动**（预算真值表
依赖 E1 建立的 run scope / ledger 载体）。

**Gate 1 判据口径（2026-12-22 修正）**：判据 = **E1 change 的 AC 逐条通过**（26/26，
`.rddf/reviews/loop-runtime-execution-scope-e1-verify.md`）+ E1 已就位 run scope / provider resolver
载体；**不等于**「ADR-0096 V1/V2/V5/V6 原文整条闭合」——后者是 done-when #1 的**终态**要求，不是开 E2 的
前置（**否则循环依赖**：V6 的「迁移清单逐条闭合」含 D4/usage 两行，而那两行按 E1 `design.md` §6 明写归 E2
⇒ E2 开工前 V6 不可能闭合）。故 Gate 1 于 2026-12-22 为**条件性通过**：E2 可立项，但须承接
ADR-0096 头部「残留子项归属」行登记的 8 个未覆盖子项（V1/V2/V5/V6 的补测与补证）。
**2026-12-22 切片裁决**：按 ADR-0096 v1.1 amendment D3.1 的具名转出路径拆两段 ——
`loop-runtime-execution-scope-e1-5` 承接 amendment D3.2 原子矩阵中 V1/V2/V5 的 9 行
（V1-a/c/d/e/f、V2-c/d/e、V5-b；含 2 处实现修复），`loop-runtime-execution-scope-e2`
承接 V3/V4 + V5-c/V6-c/V6-d；两段 improvement 已起草（待 rdd-builder P0 决策与 amendment 批准）。
判据口径以 [ADR-0096 v1.1 amendment](../../docs/adr/adr-0096-v1-1-amendment-verification-testability.md) 为准（✅ Approved 2026-12-22，作者显式覆盖 24h cooling-off；D2 替换文本已落地 —— **2026-12-27 订正**：原「🔍 Proposed」标记为过时残留）。

**Gate 2（E2 → E3）**：E2（单 run ledger + 多投影 + 父子预算真值表 + 原子预留/释放 + usage 不双计/不伪造）
验收通过（ADR-0096 V3/V4）⇒ 才开 E3。E3 依赖 E1 建立的 provider/取消上下文（子引擎策略测试需要
真实 provider 注入路径）。

**Gate 3（阶段 B 默认翻转）**：四个条件**同时**满足才允许把 `enable_turn_loop` 默认值翻为 `true`：

1. ADR-0095 签批（2026-12-21）后 ≥ 1 个 Sprint；
2. 阶段 A 观察窗口 ≥ 5 个工作日，**取消无回归**（ADR-0095 V4 证据）**且条件 3 同一矩阵 target 持续全绿**；
3. ADR-0095（含 v1.1 amendment 口径）V2 全部子句、V3 全部子句（含 `false` 分支弃用信号与 direct `loop/run` 兼容），以及 V1 全量 126 格路由矩阵在测试字面量常量 `kExpectedDefaultTurnLoop` 等于**当前阶段默认值**（阶段 B 前为 `false`）下，于**离线 spy/Recording Provider 默认测试门禁**（根 `tests/` target，`-LE must_realllm`，无 `SKIP` / `[.]` / `must_realllm` 豁免）中全绿（V1 整条 ADR 勾选仍待阶段 B 后）；
4. 迁移清单（V6）逐条处置完毕 + `hydraforge-pdk` 独立仓构建验证通过。

**Gate 3 状态（2026-12-27 更新）**：**未开** —— 四条件逐条实测（口径见 §11 台账 2026-12-27 行）：
① **未到** —— ADR-0095 签批 2026-12-21（Monday），本 objective 自记「阶段 B 最早约 2027-01」；② **未到** —— 阶段 A 落 `19313ef9`（2026-12-21），工作日按 12/22、12/23、12/24、12/25、**12/28** 计满 5 天，且「取消/兼容矩阵无回归」需 ADR-0095 V4 证据（V4 仍未勾）；③ **存在循环依赖待裁决**（**本行 ③ 为 2026-12-27 快照口径；所引 ADR-0095 `:82` V1 旧断言已被 v1.1 amendment D-A2 逐字替换，循环依赖已消解**）—— ADR-0095 `:82` V1 断言「缺省与 `true` 走 harness」是**翻转后**期望值，而当前默认 `false`（`chat_session.h:174`）⇒ 按字面实现矩阵在翻转前必红，构成「用翻转后的判据做翻转的前置」；④ **未做** —— ADR-0095 V6 迁移清单不存在（`examples/pdk_chat_demo/config.json` 无 `enable_turn_loop` 键，靠 C++ 默认值隐式兜底 ⇒ 不满足 D3「显式 pin」要求）。
> ⚠ 条件 ③ 的口径已交 oracle 裁决（2026-12-27），裁决结论与落点见 §11 台账同批次行；**在裁决落盘前不得按任一方案实施兼容矩阵**（不同方案的 ADR amendment 需求不同）**（本 amendment 生效落盘后自动失效；Gate 3 放行仍须四条件满足）**。

**Gate 4（默认暴露 `loop/meta_loop`）**：ADR-0094 状态处置完成 **且** ADR-0096 E1/E2 就绪 **且** ADR-0097 最小安全闭环完成 ⇒ **Gate 4 开之前**（即上述三项技术前置未全部满足前），相关 demo/config 必须显式 pin `enable_turn_loop=false` 或从默认工具集移除 `loop/meta_loop`（ADR-0095 D3/V7）；已从默认工具集移除 `loop/meta_loop` 者满足该「或」分支，无需重复 pin。**Gate 4 开之后**：D3 的过渡期强制 pin 前置已满足，但 Gate 4 开既不自动授权 demo/推荐配置默认暴露 `loop/meta_loop`，也不自动解除任何既有 pin —— demo/推荐配置是否默认暴露 `loop/meta_loop` 属作者裁决（「默认 harness ≠ 默认暴露 `loop/meta_loop`」这一**常设分离约束**不变），`enable_turn_loop` 默认值翻转属 Gate 3 四条件（ADR-0095 D4）。阶段 B 翻转 commit 不得顺带解除 demo 既有 pin 或向 demo `tools` 新增 `loop/meta_loop`；作者未另行裁决默认暴露前，已 pin `enable_turn_loop=false` 的 demo 保持该 pin，已移除 `loop/meta_loop` 的 demo 保持移除即可、不要求重新加 pin。

**Gate 4 历史状态（2026-12-25 快照，已被下方 2026-12-27 状态行取代）**：当时未开；该行旧表述「不翻转默认（ADR-0095 D3/V7）」不作现行判据 —— D3/V7 约束默认暴露，默认翻转只受 Gate 3 约束。

**Gate 4 状态（2026-12-27 更新）**：**技术前置已全部闭合 ⇒ Gate 4 开** —— 上述两条残余均已 SHIPPED：① `loop-parent-policy-propagation-channel`（ADR-0099 ✅ Approved 2026-12-25；实现 `6d5690df` + `b1ede97e` + `9a4b7ba8`；归档 `openspec/changes/archive/2026-12-27-loop-parent-policy-propagation-channel/`；AC-A1..A10 验收 PASS，`.rddf/reviews/loop-parent-policy-propagation-channel-verify.md`；全量 ctest -LE must_realllm 400/400 PASS）② `dslengine-default-auto-approve-tighten`（ADR-0098 ✅ Approved 2026-12-25；实现 `1bf6fcd5` + `b5640ded`；归档 `openspec/changes/archive/2026-12-26-dslengine-default-auto-approve-tighten/`；AC-B1..B9 验收 PASS，`.rddf/reviews/dslengine-default-auto-approve-tighten-verify.md`；全量 ctest 398/398 PASS）。另 ADR-0094 状态处置已完成（✅ Approved as-built 2026-12-21，V1–V8 全勾）、ADR-0096 E1/E1.5/E2 全部 SHIPPED ⇒ Gate 4 的三项前置（ADR-0094 状态处置 + ADR-0096 E1/E2 就绪 + ADR-0097 最小安全闭环）**逐条满足**。
> ⚠ **Gate 4 开 ≠ 允许翻转 `enable_turn_loop` 默认值**（那是 Gate 3，见下）；亦**不改变** ADR-0095 D3/V7「默认 harness ≠ 默认暴露 `loop/meta_loop`」这一**常设**分离约束 —— demo/推荐配置是否改为默认暴露 `loop/meta_loop` 属**作者裁决**，不由本 Gate 自动放行。
> ⚠ **Gate 3 仍未开**（四条件逐条实测见 §11 台账 2026-12-27 行）—— 条件 ①（签批后 ≥1 Sprint）与 ②（观察窗 ≥5 工作日）**未到**、条件 ③（兼容矩阵 V1/V2/V3 全绿）**存在循环依赖待裁决**、条件 ④（V6 迁移清单）**未做**。故 **阶段 B 默认翻转不得提前实施**。（**本行为 2026-12-27 快照口径**：条件 ③ 的循环依赖已由 ADR-0095 v1.1 amendment D-A5 消解 —— V1 改为 `kExpectedDefaultTurnLoop` 驱动缺省格期望，矩阵在翻转前即可全绿；条件 ①/②/④ 未变。verifier 判 Gate 3 只读四条件正文（含 D-A5）与当前证据，**不以**本行历史快照中的「待裁决 / 未做」字样否决；本行按 D-A7(c) 的快照刷新时点随 T1 完成一并更新）

**Gate 5（每段独立提交）**：E1/E2/E3 各自独立 improvement + OpenSpec change + 独立 commit，
不得合并为一个 change / 一个 commit（避免范围蔓延与不可回滚）。

## 10. next_sprint_candidates

- **E1**：`loop-runtime-execution-scope-e1`（improvement `loop-runtime-execution-scope` 已含 E1+E2 切片，
  建议按 E1 切片立项为独立 change）——范围仅 ADR-0096 V1/V2/V5/V6。**✅ 已 SHIPPED（2026-12-22）**。
- **E1.5**：`loop-runtime-execution-scope-e1-5` ——承接 ADR-0096 v1.1 amendment D3.2 原子矩阵中
  V1/V2/V5 的 9 行（V1-a/c/d/e/f、V2-c/d/e、V5-b），含 2 处实现修复（fork 内 `loop/process_task`
  的 TLS provider + 空 token；嵌套子引擎 `loop/run → loop/execute_plan` 的 provider 传播）。
  **improvement 已起草**（2026-12-22，`.rddf/improvements/loop-runtime-execution-scope-e1-5.md`）；
  change 待 rdd-builder P0 决策；判据口径以 amendment 为准（🔍 Proposed，待作者批准 + 24h cooling-off）。
- **E2**：`loop-runtime-execution-scope-e2` —— ADR-0096 V3/V4（单 run ledger / 多投影 /
  父子预算真值表 / 原子预留释放 / usage 不双计不伪造）+ V5-c（不双写负向断言）/ V6-c（独立 ABI 判定）/
  V6-d（D4·usage 两行）。**✅ 已 SHIPPED（2026-12-23）**；归档
  `openspec/changes/archive/2026-12-23-loop-runtime-execution-scope-e2/`；验收 11/11 pass
  （`.rddf/reviews/loop-runtime-execution-scope-e2-verify.md`，verdict cache
  `.rddf/state/verifier/.ac-verdict-loop-runtime-execution-scope-e2.json`）；ABI 判定
  `.rddf/reviews/loop-runtime-execution-scope-e2-abi.md`（breaking/source-compatible）。
- **E3**：`loop-subengine-policy-audit` ——覆盖 ADR-0097 V1–V6；**✅ 已立项（2026-12-24）**：improvement 草稿落盘
  （`.rddf/improvements/loop-subengine-policy-audit.md`，metis 1 轮 gap 分析结论落文件头部，AC-E3-1..10），
  范围 = **收口 + 显式注入 seam**（全局 `DSLEngine` 默认 auto-approve 不动，仅子引擎路径改）；
  **✅ 已验收通过（2026-12-24，change AC verdict 10/10 pass）**：实现 commit `c0f525e6`；
  验收报告 `.rddf/reviews/loop-subengine-policy-audit-verify.md`、verdict
  `.rddf/state/verifier/.ac-verdict-loop-subengine-policy-audit.json`；ABI
  `.rddf/reviews/loop-subengine-policy-audit-abi.md`（compatible）；归档
  `openspec/changes/archive/2026-12-24-loop-subengine-policy-audit/`（closeout/archive/收尾 commit
  `92f0e506` / `434c9469` / `3d2f0572`；push 待确认）；残留 V2/V3/V4 证据缺口 + design D8 判别力实验由
  improvement `loop-subengine-policy-audit-v2-v4-closure` 承接。
- **E3.5**：`loop-subengine-policy-audit-v2-v4-closure` —— 承接 ADR-0097 V2/V3/V4 证据缺口 + design D8 判别力实验。
  **✅ 已立项（2026-12-24）**：improvement 草稿在 E3 收尾时随债务登记落盘（`.rddf/improvements/loop-subengine-policy-audit-v2-v4-closure.md`；metis 1 轮 gap 分析结论落文件头部；AC-1..AC-5）；本轮 planner 复核后转入正式立项（Status 由「债务登记」推进为「立项草稿完成」，`awaiting_builder` 登记本 change）。
  **范围**：AC-1 两路径错误码透传（`pdk/loop_agent/src/pdk_entry.cpp:552-554` / `:1240-1244` 折叠 `Unknown` ⇒ 改读 `result.error_code`）/ AC-2 真实父子引擎嵌套链 + 确定性并发审批（双路 barrier + ≤200ms timeout + 审批/审计计数断言，禁 `sleep`）/ AC-3 实际 loop 路径 `InMemoryAuditSink` 父侧可读（按 invocation 隔离）/ AC-4 D8 三项判别力实验（命令 + 输出存档 + 恢复后 `git diff` 干净）/ AC-5 architect 复审后勾 ADR-0097 V2/V3/V4 + AC 映射。
  **⚠ 已登记风险**：AC-2 采 metis 裁决 **(a)**（测试构造真实父子嵌套链），生产 `loop/*` 三条路径仍 `policy=nullptr, transport=nullptr` ⇒ **ADR-0097 V3「父拒绝则子拒绝」在生产路径仍不成立** ⇒ ADR V3 能否整条闭合由 architect 在 AC-5 复审时判定；若判不成立 ⇒ 生产父策略通道 **(b)** 另立 ADR/change（**不在本 change 内**）。
  change 四件套（proposal / design / tasks）待 rdd-builder P0 创建。
- **残余 R1（生产父策略透传通道）**：`loop-parent-policy-propagation-channel` —— ADR-0097 V3 括注登记的残余（生产 `loop/meta_loop`·`loop/run`·`loop/execute_plan` 三条路径仍 `policy=nullptr, transport=nullptr`（`pdk_entry.cpp:255-257`）⇒ 需审批调用一律 `no_transport` 拒绝）。**✅ 已立项（2026-12-25）**：metis 1 轮 gap 分析（与 R2 合并为同一轮）落 `.rddf/improvements/loop-parent-policy-propagation-channel.md`「metis 结论」段；AC-A1..A10 机判（防空转的运行时断言 / 默认夹具不可传播 / 跨子引擎 `request_id` 唯一化 / 递归深度上限 / 发布面 ABI）；**须先立 ADR**（architect）；**依赖 R2 先落地**（宿主默认夹具不得被传播进子引擎）。**✅ 已 SHIPPED（2026-12-27）**：ADR-0099 ✅ Approved 2026-12-25（显式覆盖 24h cooling-off）；实现 `6d5690df` + `b1ede97e` + `9a4b7ba8`；归档 `openspec/changes/archive/2026-12-27-loop-parent-policy-propagation-channel/`；AC-A1..A10 验收 PASS（13 cases / 224 assertions），报告 `.rddf/reviews/loop-parent-policy-propagation-channel-verify.md`，ABI `.rddf/reviews/loop-parent-policy-propagation-channel-abi.md`（breaking）；全量 ctest -LE must_realllm 400/400 PASS（414 total）；独立仓构建 + ctest 3/3 + examples 2/2 全绿。
- **残余 R2（全局默认 auto-approve 收紧）**：`dslengine-default-auto-approve-tighten` —— ADR-0097 V4 括注登记的残余（`src/core/engine.cpp:113,471-476` 把测试夹具 `make_test_auto_callback(true)` 装成全局默认 ⇒ 生产默认路径自动批准，与 ADR-0092 fail-closed / ADR-0097 D3 冲突）。**✅ 已立项（2026-12-25）**：AC-B1..B9 机判（运行时负向 + ReadOnly 未误伤 / 唯一代码层 opt-in / 无逃生口静态守卫 / 可机判迁移清单 / examples 与真 LLM 面登记 / 回滚只能更严）；**优先级 🟠 P1**（按 metis 建议自 🟠 P2 上调：现状是活口子）；**须先立 ADR**（architect）；四段分期（加 opt-in API → 迁移调用点 → 切默认 → 全量回归）保 bisect 友好。**✅ 已 SHIPPED（2026-12-26）**：ADR-0098 ✅ Approved 2026-12-25（显式覆盖 24h cooling-off）；实现 `1bf6fcd5` + `b5640ded`；归档 `openspec/changes/archive/2026-12-26-dslengine-default-auto-approve-tighten/`；AC-B1..B9 验收 PASS，报告 `.rddf/reviews/dslengine-default-auto-approve-tighten-verify.md`，ABI `.rddf/reviews/dslengine-default-auto-approve-tighten-abi.md`；全量 ctest -LE must_realllm 398/398 PASS；迁移清单 `openspec/changes/archive/2026-12-26-dslengine-default-auto-approve-tighten/migration-manifest.md`。
- **V4 取消域证据**：`loop-harness-cancel-domain-evidence` —— **Gate 3 条件② 的唯一载体**（ADR-0095 V4「取消/兼容矩阵无回归」证据）。**2026-12-27 立项**：metis 1 轮 gap 分析落文件头部；AC-V4-1..AC-V4-13；范围 = 把 L-C9 取消回归**迁到根 `tests/` 树**（现状：两条核心取消回归只在 `examples/pdk_chat_demo/tests/test_agent_harness.cpp:571/591`，而 **CI 从不构建 examples 树**（`ci.yml` 无任何 job 设 `AGENTICDSL_BUILD_EXAMPLES`，该选项默认 OFF `CMakeLists.txt:7`）⇒ 「取消无回归」在默认门禁里**不可判定**）；新增 `dispose()` 与「注册项零残留」两条此前**完全无对应用例**的 V4 子项；跨树断言单源（共享 helper `tests/test_helpers/lc9_cancel_domain.h`，examples 侧改薄壳、**不删覆盖**）。**⚠ 已登记的不可达项**：V4 字面的「**工具执行中**停止 run」当前**不可达**（`IToolExecutionBackend::execute(call, meta)` 不收 stop_token，且 harness 的取消检查点只在工具执行**前** `agent_harness.cpp:795-804`）⇒ 该子项属 **architect 裁决项**（按 ADR-0096 v1.1「判据分层」先例移出/限定，或另立生产改动）；本切片**禁止**据其结果代勾 V4 `[x]`（AC-V4-12）。**不改变** Gate 3 四条件定义、**不改** ADR-0095 任何判据文本（只补证据）、**不改**生产代码。
- **阶段 B 筹备**（ADR-0095 v1.1 amendment D-A4 拆两段 · 2026-12-28 生效）：**Gate 3 前可实施切片**（具名 change = `loop-default-path-convergence`）= V1 路由矩阵测试 + V3 `false` 分支弃用信号 + V6 中**不依赖新默认值**的迁移准备项；**Gate 3 放行后切片**（另立）= 仅翻转三处常量（`chat_session.h:174` + `chat_session.cpp:167` + 测试常量 `kExpectedDefaultTurnLoop`）与依赖新默认值的文档/夹具收尾；
  **✅ 载体已落盘（2026-12-27 订正）**：improvement `.rddf/improvements/loop-default-path-convergence.md` **已起草**（metis 1 轮 gap 分析落文件头部；
  AC-1..AC-15；T0/T1/T2 切片边界；T0 设计稿 = 126 格矩阵行表 + V6 迁移清单草稿，落该文件末「T0 筹备产物」段）⇒ A（兼容矩阵）/ B（demo 显式 pin）两项工作**已有载体**；
  ⚠ 上一版本行「载体缺失 ⇒ 无处挂载」为**同批次内的过时残留**（载体在其后一步落盘）。change 仍待 rdd-builder P0 创建（proposal/design/tasks 三件套）。
  **✅ Gate 3 条件 ③ 循环依赖已消解（2026-12-27 oracle 裁决 → 2026-12-28 amendment 生效，见 §11 台账）**：ADR-0095 原 V1 断言「缺省与 `true` 走 harness」
  是**翻转后**期望值，而当前缺省 `false` ⇒ 按字面实现矩阵在翻转前必红。裁决采**方案 D**（V1 单条四态真值表 + 测试字面量常量
  `kExpectedDefaultTurnLoop` 驱动缺省格期望 + 126 格矩阵 + 独立 DefaultContract 对拍生产三处缺省来源），落点为
  **ADR-0095 v1.1 amendment（✅ Approved 2026-12-28，cooling-off 到期后生效）+ objective `:117`/`:118`/`:163-164` 同步**，
  **已于 2026-12-28 12:50 UTC cooling-off 到期后按同一原子动作落地**；V1 逐字替换后缺省格期望由 `kExpectedDefaultTurnLoop` 驱动
  ⇒ 矩阵在翻转前即可全绿 ⇒ **T1（Gate 3 前可实施切片）自此可开工**（仍按 D-A4 口径实施；矩阵本身仍待立项落地）。
  **✅ 附带解锁（2026-12-28 随 amendment 生效）**：原「须等 Gate 3 四条件同时满足」本身构成**change 归属二次互锁**（条件 ③ 要求的矩阵在该 change 内实施 ⇒ 循环）
  ⇒ 已按 D-A4 拆为「Gate 3 前可实施切片（矩阵 + V3 `false` 弃用信号 + V6 前置迁移项）」与「Gate 3 放行后切片（仅翻转三处常量 + 依赖新默认值的文档/夹具收尾）」。
- **ADR 指针回填**：ADR-0095/0096/0097/ADR-0023 v1.1 的「关联 change」+ AC 映射回填（architect 侧动作，
  需切 architect 角色）—— ✅ **ADR-0096 / ADR-0094 已完成**（E1 回填 commit `3f7dc37c` 2026-12-22；
  E2 回填 2026-12-23：V3 闭合勾选 + AC-E2 映射；oracle 回填审查 REJECT 后撤回 V4/V5/V6 过度勾选（真实投影覆盖缺口 / ADR-0094 D4/D6/usage 未同步）→ Gate 2 未开，见
  `.rddf/reviews/adr-0096-e2-backfill-review.md`）；✅ **ADR-0097 E3 回填已完成（2026-12-24）**：关联 change → `loop-subengine-policy-audit`，V1/V5/V6 勾选，**V2/V3/V4 未闭合如实保留未勾**（缺三条 loop 路径错误码透传/真实嵌套并行审批/loop 路径 sink 可读证据），oracle REJECT → 修正 → critic APPROVE 见 `.rddf/reviews/adr-0097-e3-backfill-review.md`；ADR-0095 / ADR-0023 v1.1 仍待回填。
  **⚠ 订正（2026-12-27）**：上行的「ADR-0095/0096/0097/ADR-0023 v1.1 待回填」清单**已部分过时** —— ADR-0096 / ADR-0097 实际**均已完成**
  （0097 的 E3.5 回填见 `.rddf/reviews/adr-0097-e3-5-backfill-review.md`；0097 V2 补证 commit `18f0f3d2` 后 V2 亦闭合）。
  **真正待回填只剩两份**：① **ADR-0095** —— `关联 change` 仍为 `backlog: loop-default-path-convergence`（该 improvement **已起草**但 change 未立项 ⇒ 仍属正常待回填）；
  ② **ADR-0023 v1.1** —— `关联 change` 仍写 `backlog: tool-error-envelope-wire-code`（待 planner 立项），但该 improvement **已 ✅ SHIPPED**
  （2026-12-22，commit `19313ef9`，轻量路径无 openspec change）⇒ 该指针是**陈旧指针**而非正常待回填；其 AC-10
  已逐字给出可复制的替换文本（`.rddf/improvements/tool-error-envelope-wire-code.md:66`），architect 侧可直接照抄落盘。
  另：ADR-0023 v1.1 的 **V1–V5 全部 5 条仍未勾**（实测 `grep -c '^- \[x\]' = 0` / `^- \[ \] = 5`）⇒ done-when #4
  「ADR-0023 v1.1 V1–V5 全部有证据」**未达成**；ADR-0094 `:4` 头行「D4 / D6 仍 pending E2」亦已过时（E2 已 ship 且正文 `:67`/`:80` 有迁移注记）⇒ 同属 architect 侧回填扫尾。

## 11. 跟踪台账（append-only）

| Sprint | kind | 内容 | Decision/调整 | 原因 |
|--------|------|------|---------------|------|
| sprint-2026-12 | sprint-review | objective 创建：loop runtime hardening（E1→E2→E3 + ADR-0095 阶段 B 分轨） | — | initial |
| sprint-2026-12 | implementation | **E1 落地并归档**：ADR-0096 V1/V2/V5/V6（run 级执行作用域 = provider 权威 + 取消域贯通）—— improvement `loop-runtime-execution-scope` → SHIPPED；change `loop-runtime-execution-scope-e1` → 归档 `openspec/changes/archive/2026-12-22-loop-runtime-execution-scope-e1/`（tasks 9/9 已勾）；实现 commit `e34a5c9a`（合入 `533bf94f`）；验收 **26 pass / 0 fail**（`.rddf/reviews/loop-runtime-execution-scope-e1-verify.md`，1 轮 / 3，`archive-ready`）；全量回归 390/390 PASS（`ctest -N` = 404）；独立仓 `hydraforge-pdk` 本地构建 + ctest + examples 通过（`PDK_SYNC_NO_GIT=1`，**未** commit/push 独立仓）；⚠ AC-12 的 ASan 全量构建本机未跑（以「移除延后释放逻辑 ⇒ SIGSEGV」的判别力实验替代，ASan 报告由 CI `asan` preset 承担） | **Gate 1 通过 ⇒ 解锁 E2 立项**（`loop-runtime-execution-scope-e2`，范围仅 ADR-0096 V3/V4：单 run ledger / 多投影 / 父子预算真值表 / 原子预留释放 / usage 不双计不伪造）；E2 立项后 E3（Gate 2）方可开 | E1 逐条验收通过（ADR-0096 V1/V2/V5/V6 具备机判证据 + 端到端 + 构建/依赖证据） |
| sprint-2026-12 | governance | **ADR 指针回填（done-when 5 的 E1 部分）**：ADR-0096「关联 change」由 `backlog: loop-runtime-execution-scope` 改为 `loop-runtime-execution-scope-e1`（SHIPPED 2026-12-22，commit `e34a5c9a`）+ V1–V6 ↔ AC-E1-1..AC-E1-5 映射；ADR-0094 V7 断言按 E1 迁移矩阵同步（scope 命中可取消 / 无 scope 仍 fail-fast）—— **工作树已改，提交由 architect 侧执行**（builder/planner 不得单方面改已签批 ADR 正文；`docs/adr/**` 属 architect 写集） | ADR-0095 / ADR-0097 / ADR-0023 v1.1 的「关联 change」**仍为 `backlog:` 占位** —— 待 E2 / E3 立项后分别回填 | E1 的 AC-E1-7(a) 指定该回填为 architect 侧动作；本轮只登记待办与台账，不代改 ADR 正文 |
| sprint-2026-12 | governance | **ADR 回填落地（architect 侧完成）**：ADR-0096 头部「关联 change」/「AC 映射」回填 + Verification V1/V2/V5/V6 **保持未勾**并括注「已覆盖 / 未覆盖」子项 + 新增「Gate 1 口径」行 + 新增「残留子项归属」行；ADR-0094 V7 改写为「E1 前 as-built → E1 后现行行为」双态（含旧/新断言锚点 `:769`/`:826` vs `:789`/`:857`）+ D6 / §六后续 4-5 / Status 同步。提交 `3f7dc37c`，已 push（`23686c55..3f7dc37c`）。审查链：**oracle 1 轮 REJECT**（E1 的 AC 通过 ≠ ADR 原文整条 V 通过；V1/V2/V5/V6 标 `[x]` 属过度声称）+ **critic 1 轮 REJECT**（Gate 1 口径在文档内自相矛盾；8 个残留子项无 change 归属）→ 两轮 finding 全部闭合 | ADR-0096 的 V1/V2/V5/V6 **保持未勾**（不因 E1 ship 而勾选）；`adr_lint` 的 ADR-TRACKING-01 warning 对 ADR-0096 已消除（3→2，ADR-0095/0097 仍告警） | 记账性回填必须如实区分「change 的 AC 通过」与「ADR 判据整条闭合」；勾选状态是判据闸门，误勾会污染后续 Gate 与发布审计 |
| sprint-2026-12 | decision | **Gate 1 判据口径修正 + 8 个残留子项登记**：§9.2 Gate 1 判据由「ADR-0096 V1/V2/V5/V6 验收通过」改为「**E1 change AC 逐条通过 + run scope / provider resolver 载体就位**」（「ADR 原文整条闭合」是 done-when #1 的终态要求，不作开 E2 前置 —— 否则 V6 含 D4/usage 两行（归 E2）⇒ 循环依赖）。Gate 1 状态 = **条件性通过**（修正上一行「Gate 1 通过」的表述）。8 个残留子项当前**无 change 覆盖**：V1 同 turn `loop/meta_loop`+`calculate` / 嵌套 provider 隔离 / 无悬垂实证；V2 外部 token→工具 / DSL fork 分支；V5 实际回滚切换演练 / 「不双写权威账本」负向断言；V6 独立 ABI 判定 | ① **E2 立项时须扩范围**或另开 **E1.5 补测/补证切片**（Gate 5：独立 improvement + change + commit）；② 「嵌套 provider 隔离」「DSL fork 分支取消」两子项在当前语义下**不可测**（E1 已判定嵌套子引擎实际不可达；L-C7 解析层拒绝 fork 内 `generate_subgraph`）⇒ 需 **ADR-0096 判据 amendment**（作者批准 + 24h cooling-off）而非补测；③ 「不双写权威账本」负向断言是 E2 单账本等式的**反向指标基线**，缺它则 E2 的「不双计」不可比对 ⇒ 建议优先补 | ① oracle/critic 两轮实测出的 4 类覆盖缺口（V1/V2 子项未覆盖、V5 回滚未演练 + 无负向断言、V6 ABI 未判定）；② objective 原文 Gate 1 措辞与 ADR-0096 V6 的 E2 归属互为循环依赖 |
| sprint-2026-12 | decision | **E1.5 / E2 切片裁决 + 残留子项事实纠正**：用户裁决按 E1.5 + E2 两段拆分（metis P0-1 推荐）；两段 improvement 已起草（`loop-runtime-execution-scope-e1-5` 承接 amendment D3.2 的 V1-a/c/d/e/f、V2-c/d/e、V5-b 共 9 行 + 2 处实现修复；`loop-runtime-execution-scope-e2` 承接 V3/V4 + V5-c/V6-c/V6-d）。**纠正上一行的「嵌套 / fork 两子项在当前语义下不可测」**：该结论不成立 —— `loop/run → loop/execute_plan` 嵌套**存在**（`pdk/loop_agent/src/pdk_entry.cpp:212/262-277/280-295/409-431`）；L-C7 只拒 fork 内 `generate_subgraph`（`src/modules/parser/markdown_parser.cpp:41-86`），`lib/loop/fork_join.agent.md:19-42` 的 `task_a/b/c` 即 fork 内 `loop/process_task`（现用 TLS provider + 空 token ⇒ 需实现修复）；真正不可达的是两个窄组合（FT-1 `meta_loop` 内递归创建子引擎 / FT-2 fork 内 `generate_subgraph`） | 判据口径以 [ADR-0096 v1.1 amendment](../../docs/adr/adr-0096-v1-1-amendment-verification-testability.md)（🔍 Proposed，commit `64cf6ae1`）为准 —— 待作者批准 + 24h cooling-off 后落地 D2 替换文本；本行**不修改**上一行原文（append-only 口径，以本行纠正）；§10 候选范围已同步为 E1.5 + E2 | oracle 1 轮 REJECT 4 BLOCKER 实测 + critic 2 轮 APPROVE_WITH_CONDITIONS |
| sprint-2026-12 | implementation | **E1.5 落地并归档**：ADR-0096 V1 残留子项 + V2 部分（外部 token→工具 / DSL fork 分支 `tool_call` 取消 / 并行批次在途 provider）+ V5-b 回滚切换演练闭合；change `loop-runtime-execution-scope-e1-5` → 归档 `openspec/changes/archive/2026-12-23-loop-runtime-execution-scope-e1-5/`；验收 8/8 pass（`.rddf/reviews/loop-runtime-execution-scope-e1-5-verify.md`）；实现 commit `3a72e3ad` / 主线 `00f55fcd` + 收口 `a454701b` | V2 仍留空位：`ChatSession::request_stop()` → DSL fork 分支（`tool_call`/`dsl_call`）与并行 tool worker 批次、`dsl_call` 明确证据（待作者裁决/另立补证） | 承接 v1.1 amendment D3.2（E1.5 行）；Gate 1 条件性通过后 E2 可立项 |
| sprint-2026-12 | implementation | **E2 落地并归档**：ADR-0096 V3/V4 + V5-c + V6-c/V6-d 对应代码/测试 AC 通过（run 级单账本/多投影、父子预算真值表、两阶段准入结算、不双写负向断言、四态精度、D4/usage 迁移、独立 ABI 判定）；change `loop-runtime-execution-scope-e2` → 归档 `openspec/changes/archive/2026-12-23-loop-runtime-execution-scope-e2/`；验收 **11/11 pass**（`.rddf/reviews/loop-runtime-execution-scope-e2-verify.md`，verdict `.rddf/state/verifier/.ac-verdict-loop-runtime-execution-scope-e2.json`，`ran_at=2026-12-23T06:27:49Z`）；ABI 判定 `.rddf/reviews/loop-runtime-execution-scope-e2-abi.md`（基线 `2851bed2`，ABI breaking / source-compatible）；全量回归 394/394 PASS（`ctest -LE must_realllm`，1 次负载型 flake 重跑通过，见验收报告） | **Gate 2 满足**（V3 已闭合；V4 补真实投影证据后闭合：`tests/test_chat_session_llm_scope.cpp` 真实 HarnessRunResult/ChatResult/CostTracker/事件 tokens 一致性 + ledger commit_count==1；oracle/critic 复审见 `.rddf/reviews/adr-0096-e2-backfill-review.md`）⇒ **E3（`loop-subengine-policy-audit`，ADR-0097 V1–V6）可立项**（V2 残留空位/V5-c/V6-d 仍为显式残留，不阻塞 Gate 2） | E2 AC-E2-1..10 代码/契约/构建通过；V4 真实投影证据已补齐 |
| sprint-2026-12 | decision | **E3 立项**：ADR-0097 V1–V6 切片 —— improvement `loop-subengine-policy-audit` 草稿落盘（metis 1 轮 gap 分析，结论落文件头部；AC-E3-1..10；≥20 行表驱动真值表 + 4 类子引擎创建点迁移清单）；作者裁决范围 = **收口 + 显式注入 seam**（新增「子引擎配置注入」入口；`pdk/loop_agent/src/pdk_entry.cpp:674/1077/485` 三处 `from_markdown` 装配点显式注入 fail-closed 审批 + 工具面 + 审计 sink；**全局 `DSLEngine` 默认 auto-approve 不动**，仅子引擎路径改） | ① **Gate 2 满足**（E1/E1.5/E2 全 SHIPPED，ADR-0096 V1–V6 全闭合，末次 commit `d29ab724` 补 V2 残留）⇒ E3 可立项 ② 错误码按**有效注册表存在性**裁决：现状 isolated 子引擎 `fs/*` 未注册 ⇒ 保持 `ToolNotRegistered`（兼容 `test_meta_loop_bridge.cpp:711-724`）；`PermissionDenied` 由受控测试 registry 构造「注册但不允许」，**不得**靠给子引擎注册宿主工具来造（那等于偷开转发，违反 ADR-0097 D4）③ 工具面/审批面**两轴不合并**、不加第三轴；`restricted`/`inherit` 存在但一律确定性拒绝 ④ ADR-0097「关联 change」指针回填属 architect 侧动作，本轮只登记待办 | ① ADR-0095 阶段 B 与 objective Gate 4（默认暴露 `loop/meta_loop`）均以子引擎安全闭环为**技术**前置（Gate 3 时间窗条件另计，最早约 2027-01）② ADR-0097 D4 要求开放宿主工具转发前先定审批/审计/权限边界 ③ metis 1 轮证据：子引擎默认 auto-approve（`engine.cpp:109-113`）、无审计面（`SchedulerConfig` 无 bus 字段）、暴露策略不继承、错误码判定分散、默认 builtin 泄漏 |
| sprint-2026-12 | implementation | **E3 落地并验收通过**：ADR-0097 V1–V6 切片（子引擎契约 isolated + fail-closed 审批 + 审计 sink + 错误码单点映射 + 迁移/负向守卫）；change `loop-subengine-policy-audit`（实现 commit `c0f525e6`）；验收 **10/10 AC pass**（`.rddf/reviews/loop-subengine-policy-audit-verify.md`，verdict `.rddf/state/verifier/.ac-verdict-loop-subengine-policy-audit.json`）；ABI `.rddf/reviews/loop-subengine-policy-audit-abi.md`（compatible）；全量 ctest 396/396 PASS；独立仓本地构建/ctest/examples 通过（`PDK_SYNC_NO_GIT=1`，未 commit/push） | ADR-0097 回填：**V1/V5/V6 已勾，V2/V3/V4 未闭合**（oracle REJECT → 修正 → critic APPROVE，见 `.rddf/reviews/adr-0097-e3-backfill-review.md`）；归档 `openspec/changes/archive/` 待 P3；push 待用户确认 | builder 侧 AC 全通过；ADR V 未整条闭合部分如实标注（V2 两条 loop 路径错误码折叠 Unknown / V3 缺真实嵌套并行审批证据 / V4 loop 路径 sink 父侧不可读） |
| sprint-2026-12 | governance | **E3 归档完成 + 残留债务登记**：change `loop-subengine-policy-audit` → 归档 `openspec/changes/archive/2026-12-24-loop-subengine-policy-audit/`；closeout/archive/收尾 commit `92f0e506` / `434c9469` / `3d2f0572`（实现 commit `c0f525e6`）；归档 spec `openspec/specs/loop-subengine-policy-audit/spec.md` Purpose 补齐；登记 improvement `loop-subengine-policy-audit-v2-v4-closure` | **Gate 4 未开**：ADR-0097 仅 V1/V5/V6 闭合，V2/V3/V4 未闭合（oracle/critic 见 `.rddf/reviews/adr-0097-e3-backfill-review.md`）；push 待确认 | builder 完成归档收尾与 spec 补全；残余 V2/V3/V4 证据缺口 + D8 判别力实验已入可追踪 improvement |
| sprint-2026-12 | go-decision | **E3.5 立项**：`loop-subengine-policy-audit-v2-v4-closure`（ADR-0097 V2/V3/V4 证据缺口 + D8 判别力实验）—— improvement 草稿复核通过（metis 1 轮结论已在文件头部，AC-1..AC-5 可机判；代码锚点逐条复核：`pdk/loop_agent/src/pdk_entry.cpp:245` 临时 `InMemoryAuditSink` / `:552-554` 与 `:1240-1244` 错误码折叠 `Unknown` / `:243` `policy`+`transport=nullptr` / 三处子引擎创建点 `:526` `:721` `:1130` 均与提案引用一致）；`## Status:` 由「债务登记」推进为「立项草稿完成」；索引生成段经 `tools/gen-improvement-index.py` 重生成（`--check` + `tools/check_improvement_ledger.py` 双绿）；`awaiting_builder` 登记本 change；§10 增 E3.5 候选 | **⚠ 已登记风险**：AC-2 采 metis 裁决 **(a)**（测试构造真实父子嵌套链验证父拒绝⇒子拒绝），生产 `loop/*` 三条路径仍 `policy=nullptr, transport=nullptr` ⇒ **ADR-0097 V3「父拒绝则子拒绝」在生产路径仍不成立** ⇒ V3 整条能否闭合**判定权留给 architect**（AC-5 复审）；若判不成立 ⇒ 生产父策略通道 **(b)** 另立 ADR/change（不在本 change 内）；优先级维持 🟠 P2（E3 收尾时登记值，未擅改） | ① objective done-when #2 要求 ADR-0097 V1–V6 整条闭合，V2/V3/V4 是当前唯一剩余真实实现缺口（同时是 Gate 4 技术前置）② metis 预算：该 improvement 总计 1 轮已用尽，本轮为**纯状态推进**（不新增审查轮次）③ 本仓 planner 走**内置流程**（`planner_stage_exit.sh` 结构性不适用：本仓无 `.rddf/roadmap.md` 且要求 change 目录已存在 = builder 产物；与 2026-12-22 交接记录同口径）⇒ 沿用 E3 立项同一形态（improvement + 索引 + handoff + objective 台账）④ Gate 3 时间窗未到，ADR-0095 阶段 B 与 Gate 4 本轮均不动 |
| sprint-2026-12 | go-decision | **E3.5 收尾 + 两条残余立项**：ADR-0097 **V1–V6 全部闭合**（2026-12-25，回填 commit `18b72aeb`；V3/V4 范围限定闭合；V2 补证 commit `18f0f3d2` + 独立验收 `.rddf/reviews/adr-0097-v2-evidence-verify.md` 5/5 PASS，消融对照有记录）；上一行的「V3 整条能否闭合判定权留给 architect」**已由 architect 裁定**：V3 按 E3.5 范围裁决 (a) **限定闭合**（闭合范围 = 契约层传播），生产父策略通道 **(b) 另立 ADR/change** ⇒ 本轮立项 `loop-parent-policy-propagation-channel`（🟠 P2，AC-A1..A10）+ `dslengine-default-auto-approve-tighten`（🟠 P1，AC-B1..B9）；两份各含 metis 1 轮 gap 分析（预算 1 轮，批量覆盖两份）落「metis 结论」段；`## Status:` 两份 = 🔴 OPEN；`tools/new-improvement.py` 唯一入口建案（ledger-required 标记 + 手写表行）+ `gen-improvement-index.py` 重生成；`.rddf/state/.planner-handoff.json` v12→v13 **就地**更新（`proposals_ready` += 两份，`awaiting_builder` 仍空；保留 v1.1 全部字段，不用只写 v1 字段的 helper 以免丢 `governance_notes`/`skip_rationale`） | **Gate 4 仍未开** —— ADR-0097 判据已闭合，但生产侧两条残余未闭合 ⇒ 默认不翻转（ADR-0095 D3/V7）；**R1 依赖 R2 先落地**（宿主默认夹具若先被传播进子引擎 = 把全局 auto-approve 引入子引擎，正面撞 ADR-0097 D3/V4）；**两份均须先立 ADR**（architect）⇒ 立项产物（openspec change proposal.md）归 rdd-builder P0 | ① E3.5 的 AC-5 由 architect 闭合（V2/V3/V4 全回填 + AC 映射 + 逐轮审稿记录 `.rddf/reviews/adr-0097-e3-5-backfill-review.md`）② metis 指出 A↔B 强耦合（默认夹具不可成为传播源）、`validate_subengine_contract` 仅在 `inherit_parent_policy` 时检查 `policy` 的**静默 no-op** 陷阱、`approval_handler.cpp:62-64` 的 `request_id` 跨子引擎撞号、`set_execution_policy` 全仓零调用者等实测级发现 ⇒ 逐条落进两份提案 ③ 立项产物归 rdd-builder P0（增强层工件归属），planner 只出 improvement + handoff + objective 台账 |
| sprint-2026-12 | governance | **Gate 4 / Gate 3 状态刷新 + 兼容矩阵口径裁决**：① **Gate 4 状态由「未开」更新为「技术前置已全部闭合 ⇒ 开」** —— 原 `:125` 行所列两条生产侧残余均已 SHIPPED（`loop-parent-policy-propagation-channel` = ADR-0099 ✅ 2026-12-25，归档 `openspec/changes/archive/2026-12-27-loop-parent-policy-propagation-channel/`，AC-A1..A10 PASS，全量 ctest 400/400；`dslengine-default-auto-approve-tighten` = ADR-0098 ✅ 2026-12-25，归档 `openspec/changes/archive/2026-12-26-dslengine-default-auto-approve-tighten/`，AC-B1..B9 PASS，全量 ctest 398/398），另 ADR-0094 as-built 状态处置完成 + ADR-0096 E1/E1.5/E2 全 SHIPPED ⇒ Gate 4 三项前置逐条满足；§10 R1/R2 条目同步标 ✅ SHIPPED（其原「change 四件套待 rdd-builder P0 创建」已过时）。⚠ **Gate 4 开 ≠ 允许翻转 `enable_turn_loop` 默认值**（那是 Gate 3），亦不改变 ADR-0095 D3/V7「默认 harness ≠ 默认暴露 `loop/meta_loop`」这一常设分离约束；demo/推荐配置是否改为默认暴露 `loop/meta_loop` 仍属作者裁决。② **Gate 3 四条件逐条实测 = 未开**：① 时间窗未到（签批 2026-12-21，objective 自记「最早约 2027-01」）；② 观察窗未满 5 工作日（阶段 A 落 `19313ef9` 2026-12-21，工作日按 12/22、23、24、25、**12/28** 计满）且 ADR-0095 V4 取消证据仍未勾；③ **存在循环依赖**（ADR-0095 `:82` V1 断言「缺省与 `true` 走 harness」是翻转后期望值，当前缺省 `false` ⇒ 按字面实现矩阵在翻转前必红）；④ V6 迁移清单未做（`examples/pdk_chat_demo/config.json` 无 `enable_turn_loop` 键，靠 C++ 默认值隐式兜底 ⇒ 不满足 D3「显式 pin」）。③ **兼容矩阵口径经 oracle 裁决（2026-12-27）采方案 D**（否决原 A/B/C 三案，理由：V1 原文的二态断言「走 harness 还是 legacy」在 `provider=缺失` 与 `能力位缺失` 格**翻转后仍为假** —— 前者走 ChatSession 层 fail-fast（`chat_session.cpp:889-904`，既不进 `AgentHarness::run` 也不调 `loop/run`）、后者在首次 provider 调用前以 `CapabilityUnknown` 返回（`agent_harness.cpp:335-345`）；且 `ChatResult.error_code` 在两条 fail-fast 路径上均为空串（唯一赋值点 `chat_session.cpp:968`，`CapabilityUnknown` 与 ChatSession fail-fast 只写 `error_message` + 总线事件）⇒ 按 `result.error_code` 断言必假红；`harness.run.error` 事件两条路径都会发 ⇒ 不能用它判「走了 harness」）：V1 保持单条不拆号、D1–D5 决策正文一字不动，只经 **ADR-0095 v1.1 amendment（🔍 Proposed）** 逐字替换 V1 断言形式为 **7 开关形态（S1–S7：C++ 缺省 / JSON 无 `agent` 节 / JSON 空 `agent` 节 / C++·JSON 显式 true / C++·JSON 显式 false）× 3 provider（缺失/L1 `set_llm_provider`/L3 `set_provider`）× 3 能力位（缺失/true/false）× 2 mock（`agent_cfg.provider=="mock"` 决定 `chat_session.cpp:1031` 的 `mock_fallback` 实参）= 126 格**（缺省 S1–S3 共 54 格 + 显式 S4–S7 共 72 格），每格期望 **4 态**（`kLegacy` / `kFailFastNoProvider` / `kFailFastCapabilityUnknown` / `kHarnessRun`），缺省格期望由**测试字面量常量** `kExpectedDefaultTurnLoop`（阶段 B 前 `false`）驱动（**严禁**用 `AgentConfig{}` 或解析结果初始化，否则期望与实参同源退化为恒真式），另设**独立 DefaultContract 用例**对拍生产三处缺省来源（`chat_session.h:174` / `chat_session.cpp:148,157` 绕过 `:167` / `chat_session.cpp:167` 的 `a.value(...,false)`）；V1 **保持 `[ ]` 未勾**直到阶段 B 常量与生产默认同翻 `true` 后（照 Gate 1 口径先例：Gate 3 前验「全量矩阵 + V2 + V3 全绿」，不预勾）；矩阵测试须落**根 `tests/` 树**（`tests/test_pdk_chat_session_route_matrix.cpp`，命中 `tests/CMakeLists.txt:267` 的 `^test_pdk_chat_session` 规则 + GLOB 自动注册），**不得**只放 `examples/pdk_chat_demo/tests/`（根 `CMakeLists.txt:7` 默认 `AGENTICDSL_BUILD_EXAMPLES=OFF`，只放 examples 树 ⇒ CI 上矩阵根本不编译不注册，Gate 3 会拿「空集绿」放行）；新增 `.cpp` 后必须**重跑顶层 cmake configure**（GLOB 在 configure 期求值）。④ **附带解锁 change 归属二次互锁**：`:163-164` 的「`loop-default-path-convergence` 须等 Gate 3 四条件同时满足」本身构成循环（条件 ③ 要求的矩阵在该 change 内实施）⇒ 须拆为「Gate 3 前可实施切片（矩阵 + V3 `false` 分支弃用信号 + V6 不依赖新默认值的迁移前置项）」与「Gate 3 放行后切片（仅翻转三处常量 + 依赖新默认值的文档/夹具收尾）」；⚠ **该 improvement 文件当前不存在**（实测 `.rddf/improvements/loop-default-path-convergence.md` 无）⇒ A/B 两项工作**无载体**，需 planner 先起草（新建 improvement ⇒ metis 1 轮 gap 分析）再由 rdd-builder P0 创建 change。⑤ **ADR 指针回填订正**：真正待回填只剩 ADR-0095（正常待回填，improvement 未起草）与 **ADR-0023 v1.1**（`关联 change` 指向的 `tool-error-envelope-wire-code` **已 ✅ SHIPPED 2026-12-22**（commit `19313ef9`）⇒ **陈旧指针**，非正常待回填；其 AC-10 已逐字给出可复制替换文本 `.rddf/improvements/tool-error-envelope-wire-code.md:66`）；另 ADR-0023 v1.1 **V1–V5 全 5 条仍未勾**（实测 checked=0 / unchecked=5）⇒ done-when #4 未达成；ADR-0094 `:4` 头行「D4 / D6 仍 pending E2」亦已过时（E2 已 ship，正文 `:67`/`:80` 有 E2 迁移注记）⇒ 同属 architect 侧回填扫尾。⑥ **范围外相邻卡点登记（oracle 提出，本次不裁决）**：V6 的「文档同步」与条件 ④ 存在同型时序张力（翻转前改 `chat_session.h` 注释会与代码矛盾）⇒ 建议随切片拆分一并把 V6 拆为「前置迁移项」与「随翻转 commit 收尾项」；objective `:32-33`/`:125` 与 ADR-0095 D3/D4 的张力（「E1/E2/E3 最小闭环前不得默认翻转」vs D4「不需要等待完整 E1/E2」）需在翻转前澄清，否则即便本次循环解除且 Gate 3 全绿仍可能被字面拦住。 | **本行只做状态订正 + 口径登记，不改任何 gate 判据语义、不动生产默认值、不实施兼容矩阵** —— oracle 明确：方案 D 的落点须经**作者批准 + 24h cooling-off**（默认应等满；仓内虽有覆盖先例 `adr-0096-v1-1-amendment...:4,12`，但只能由用户本人原话指令覆盖），且 **oracle 的 APPROVE ≠ 作者对最终规范文本 diff 的批准** ⇒ architect 不得自行把 amendment 翻成 ✅ Approved；cooling-off 未满前允许起草文本 / 开 issue / 设计矩阵行表（筹备先行），**不得**标 Approved、**不得**生效 ADR-0095 V1 正文替换、**不得**改生产默认值、**不得**先落测试代码（避免未批判据先落成事实）。**下一步（待作者裁决项）**：① 起草 `docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md`（🔍 Proposed）+ ADR-0095（头部修订指针 + `:82` 替换块 + `:92` 注）+ objective（`:117`/`:118`/`:163-164` + §11 append-only）+ `docs/architecture/loop-cleanup-plan-2026-12.md:101` 的同步文本；② 开 GitHub issue + Self-Review Checklist 请作者一次性签批 5 项打包内容（V1 四态真值表与字面量常量口径 / V1 整条 `[x]` 推迟到阶段 B / Gate 3 条件 3 与 `:117` 同步文本 / `:163-164` 拆出 Gate 3 前具名切片 / **原签批日 2026-12-21 不变**——防误从 amendment 批准日重算一个 Sprint 把阶段 B 再推一月）；③ 批准生效后同一原子动作内落地 + 跑 `adr_lint` / `check_adr_status_parity` / `doc_metrics` 实测同步 `docs/active-status.md`（不手填计数）；④ 实施 Gate 3 前具名切片并跑 5 个判别力实验（EXP-1 常量假翻 ⇒ 恰 54 格失败 / EXP-2 漏改 `:167` ⇒ S1+S2 36 格失败 S3 绿 / EXP-3 漏改 `:174` ⇒ 仅 S3 18 格失败 / EXP-4a 路由开关旁路 ⇒ S1,S2,S3,S6,S7 共 90 格失败 S4,S5 绿 / EXP-4b `mock_fallback` 空转 ⇒ 精确 45 格失败），失败集合或数量不符 ⇒ 该切片不得报 AC 通过；⑤ 阶段 B 翻转 commit（Gate 3 四条件满足后）同 commit 改 `chat_session.h:174` + `chat_session.cpp:167` + 测试常量三处为 `true`，全绿后回填 V6/V7 证据并勾 V1 勾 `[x]`，commit 带 `[Reverse Indicator]` 五字段（涉默认行为切换，不得沿用「纯文档 drop=0%」模板）。 | ① Gate 4 前置逐条实测全绿（ADR-0098/0099/0094/0096 均有归档 change + 验收报告 + commit 锚点）⇒ 原状态行陈述已被 commit 推翻；② Gate 3 四条件实测见左，**未开**且**不得提前翻转**；③ 兼容矩阵口径问题超出「原 A/B/C 三案」的表层描述（V1 二态断言自身与 D1/D2 冲突）⇒ 经 oracle 裁决采方案 D 并扩大落点范围（新增 amendment 文件 + 5 处同步）；④ 提案原列「ADR-0095/0097/ADR-0023 v1.1 待回填」中 ADR-0097 误记（已回填）；⑤ 提案把「刚 push 的发布头」当作 Gate 3 条件 ④ 证据属口径混淆 —— 发布头支撑的是 Gate 4 残余闭合，Gate 3 条件 ④ 要的是 ADR-0095 **自身**的 V6 迁移清单 |
| sprint-2026-12 | governance | **ADR-0095 v1.1 amendment T0 筹备收口 + 作者签批请求**：① improvement `loop-default-path-convergence` 已起草（metis 1 轮 gap 分析落文件头部；AC-1..AC-15；T0/T1/T2 切片边界），T0 设计稿补齐落该文件末「T0 筹备产物」段：**126 格矩阵行表**（126 行 cell_id 逐格给出期望 RouteClass 与断言三元组；分维计数 18/42/42/63；翻转无遮蔽性 54/54；EXP-1..4b 失败格数 54/36/18/90/45 逐一可推）+ **V6 迁移清单草稿**（A 类配置/文档面手工清单 + B 类已显式 pin 28 处 + C 类隐式依赖缺省 `false` 42 处；分类口径机判可复跑）；② GitHub issue 已开（ADR 自审入口 + Self-Review Checklist + 5 项打包签批清单），**cooling-off 起点 = issue 创建时刻**；③ §10「载体缺失」与 §9.2 Gate 1 的 ADR-0096 v1.1「🔍 Proposed」标记订正为实际状态（载体已落盘 / ✅ Approved 2026-12-22） | **amendment 保持 🔍 Proposed** —— 未获作者签批前不得生效 ADR-0095 V1 正文替换、不得改生产默认值（`chat_session.h:174` / `chat_session.cpp:167`）、不得先落测试代码；T1（126 格矩阵 + V3 `false` 弃用信号 + V6 前置迁移项）待「作者批准 + 24h cooling-off 到期」后方可实施；T2（翻转三处常量 + 勾 V1 `[x]`）仍受 Gate 3 四条件约束 | ① oracle 的 APPROVE ≠ 作者批准（签批人必须是作者本人）；② 仓内虽有覆盖 cooling-off 的先例（ADR-0096 v1.1），但只能由用户本人原话指令覆盖；③ 本轮零生产代码变更（`git diff` 不触三处缺省来源） |
| sprint-2026-12 | go-decision | **ADR-0095 v1.1 amendment 作者签批（5 项打包全批；cooling-off 不覆盖）**：作者于 2026-12-27 14:52 UTC 裁决 —— ① V1 四态真值表 + 字面量常量 `kExpectedDefaultTurnLoop` 口径、② V1 整条 `[x]` 推迟到阶段 B、③ objective §9.2 条件 2/3 同步文本、④ §10「阶段 B 筹备」拆两段（具名切片 = `loop-default-path-convergence`）、⑤ 原签批日 `2026-12-21` 不变 —— **5 项全部同意**；**不覆盖 24h cooling-off**（起点 = issue #30 创建时刻 2026-12-27 12:50 UTC ⇒ 到期 2026-12-28 12:50 UTC）；签批入口 = issue #30 评论 `issuecomment-8123091120`，仓内凭据 = `.rddf/reviews/adr-0095-v1-1-amendment-routing-matrix-review.md` §五  | **签批 ≠ 已生效** —— amendment 状态翻转（🔍 Proposed → ✅ Approved）与生效动作（ADR-0095 V1 逐字替换 + `:92` 注 + objective §9.2 条件 2/3 + §10 切片归属 + `loop-cleanup-plan-2026-12.md:101` + `adr_lint`/`check_adr_status_parity`/`doc_metrics` 实测 + `active-status.md` 按实测同步）须在 **cooling-off 到期后同一原子动作**内执行（AC-13）；**到期前** ADR-0095 V1 现行文本保持原文有效、不改生产默认值（`chat_session.h:174` / `chat_session.cpp:167`）、不落测试代码、T1 不得开工 | ① oracle 的 APPROVE ≠ 作者批准 —— 本行是**作者批准**的凭据（此前 oracle 裁决仅是口径裁决）；② 覆盖 cooling-off 只能由作者本人原话指令（本次明确**不覆盖** ⇒ 走满 24h）；③ 两项范围外澄清（V6 文档同步拆分口径 / objective `:32-33`/`:125` 与 D3/D4 张力）仍未回复，不阻塞生效动作 |
| sprint-2026-12 | go-decision | **ADR-0095 v1.1 amendment D-A7 补充口径（作者补充签批）**：作者于 2026-12-27 15:47 UTC 批准 **D-A7 全文**（oracle 一轮 REJECT 后按其逐字块修订：①(a) objective「窗口事实」段与 Gate 4 定义段两处逐字替换块 —— 默认暴露 `loop/meta_loop`（Gate 4 三项 + 作者裁决）与默认翻转 `enable_turn_loop`（D4 + Gate 3 四条件）**分轨**，豁免依据落在「D4 前置硬条件 + Gate 3 四条件均未列 E1/E2 完整闭合或 E3 最小安全闭环」而非 D4 括号句；阶段 B 翻转 commit **不得顺带解 demo 既有 pin / 不得向 demo `tools` 新增 `loop/meta_loop`**；②(b) V6 时点拆分（T1 只允许显式 pin 当前有效值，其余改标 T2）+ **Gate 3 条件 4 核验解释**（放行不要求 T2 物理落地、不要求 V6 已勾）；③(c) ADR-0095 实施顺序注逐字追加 + 判据优先级条款（loop-cleanup-plan 建议顺序 / §11 台账 / 历史 improvement 字样 / done-when #3#6 均不构成 Gate 3 额外前置）+ objective 旧「Gate 4 状态（2026-12-25 更新）：未开」行改历史快照行 + 旧裁决禁令行失效标注） | **cooling-off 沿用原起点**（issue #30 创建 2026-12-27 12:50 UTC ⇒ 到期 **2026-12-28 12:50 UTC**；范围扩展经作者明确确认，**不重算 24h**）；原 5 项 + D-A7 在**同一原子动作**内到期后生效（amendment 翻牌 + ADR-0095 V1 替换 + 实施顺序注 + objective 条件 2/3 + 两处口径替换 + 旧状态行/禁令行处理 + §10 切片归属 + `loop-cleanup-plan:101` + lint 实测 + `active-status.md` 按实测同步） | ① D-A7 不在 14:52 UTC 的 5 项打包签批范围内 ⇒ 须作者**补充签批**（oracle 判定：签批分离记录、不倒签进原评论）；② 签批分离记录：5 项 = 14:52 UTC、D-A7 = 15:46 UTC；ADR-0095 原签批日 `2026-12-21` 不变（Gate 3 条件 1 不重计时）；③ oracle REJECT 的 5 组 finding 逐条按其逐字块修订并挂进同一生效/验收清单（amendment 头部 / V-A2 / V-A6 / §五、improvement AC-13 / AC-7 / T1 同步项 / V6 清单口径、审稿记录 §五 原子动作清单） |
| sprint-2026-12 | go-decision | **V4 取消域证据切片立项（Gate 3 条件② 的唯一载体）**：新 improvement `loop-harness-cancel-domain-evidence`（`.rddf/improvements/loop-harness-cancel-domain-evidence.md`；metis 1 轮 gap 分析结论落文件头部；AC-V4-1..AC-V4-13 机判）—— 把 L-C9 取消回归**迁到根 `tests/` 树**并补齐 V4 的 `dispose()` 与「注册项零残留」两条子项 | **① 不可达项已登记**：V4 字面的「工具执行**中**停止 run」当前**不可达**（工具 backend 不收 stop_token + 取消检查点只在执行前）⇒ 属 **architect 裁决项**（ADR-0096 v1.1「判据分层」先例移出/限定，或另立生产改动）**② 禁止据本切片回填 V4 `[x]`**（AC-V4-12：映射表须含「未覆盖项」行）**③ 不改生产代码、不改 Gate 3 四条件、不改 ADR-0095 判据文本** | ① 实测：CI 三类 job（`build-and-test`/`sdk-package`/`docker-tsan`）**无任何 job 设 `AGENTICDSL_BUILD_EXAMPLES`** + 该选项默认 OFF ⇒ examples 树的两条 `[lc9]` 取消回归**在 CI 从不执行**（与 ADR-0095 v1.1 amendment 处理兼容矩阵的**同型问题**：判据落在 CI 不编译的树里）② metis P0 6 条 + P1 4 条 + P2 2 条全采纳（精确化取消语义断言、禁 `result.error_code` / 禁断言 `harness.run.done`、共享 helper 单源防漂移、禁固定 sleep 机判化、`--repeat until-fail:20` 抗 flake、基准 SHA 可判化）③ 共享 helper 方案替代「删除 examples 既有覆盖」（metis 方案 A）⇒ **不删用户既有测试** |
| sprint-2026-12 | governance | **ADR-0095 v1.1 amendment 生效原子动作落地（cooling-off 到期后执行）**：作者 2026-12-27 14:52 UTC 签批 5 项打包 + 15:47 UTC 补充签批 D-A7 全文（cooling-off 起点 = issue #30 创建 2026-12-27 12:50 UTC ⇒ 到期 **2026-12-28 12:50 UTC**，不重算 24h）⇒ 7 个落点于**同一 commit** 落地：① amendment 状态 🔍 Proposed → ✅ Approved（**批准日期 2026-12-27**；**原签批日 2026-12-21 不重置**）+ 审稿报告路径；② ADR-0095 §五 V1 逐字替换（D-A2 4 态真值表 126 格 + `kExpectedDefaultTurnLoop` 驱动缺省格期望，V1 仍 `[ ]`）+ 实施顺序注（D-A7(c)）+ 头部修订指针；③ objective §9.2 条件 2/3（D-A5）+ §10「阶段 B 筹备」按 D-A4 拆两段；④ `docs/architecture/loop-cleanup-plan-2026-12.md:101`（D-A6）；⑤ D-A7(a) 窗口事实段 + Gate 4 定义段逐字替换、⑥ 旧「Gate 4 状态（2026-12-25 更新）：未开」行改历史快照行、⑦ 旧裁决禁令行失效标注；⑧ `docs/active-status.md` 按 `doc_metrics.py` 实测同步（Approved 77→78 / Proposed 12→11）+ `docs/adr-management/relationships.md` 重生成 | ✅ V-A1..V-A7 生效判据（oracle 治理面判定 PASS-WITH-NOTES + critic 结论与逐条 finding 处置见 `.rddf/reviews/adr-0095-v1-1-amendment-routing-matrix-review.md` §七）；**生产默认值未改**（`chat_session.h:174` / `chat_session.cpp:167` 仍 `false`）、**未落兼容矩阵测试代码**（T1 仍待立项） | ① 原子动作「缺一不算生效」⇒ 7 落点必须同 commit（拆开则 commit 门 `docs_drift_audit.py` 场景 6 必红）；② architect 写集不含 objective / `active-status.md` / `relationships.md` ⇒ 按用户裁决**临时**扩 `arch-docs.json`（3 条精确文件路径）并在下一 commit 收回；③ `exclude_paths` 不被写集实现读取、arch-docs-init `--check` 对文件路径报 STALE 属目录型 schema 误报 ⇒ 窗口内禁 `--refresh` |
