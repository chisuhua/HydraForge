# run-ledger-usd-cost-wiring

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: L1 USD 成本入 RunLedger：TurnUsage.cost_usd 恒 0 → not_applicable → max_cost_usd 准入失效 / 投影 0.0
**Baseline items**: （无）
**架构依据**: [ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md) D4（`:59` 单账本多投影；2027-01-01 现行口径订正：USD 维未入 RunLedger）+ D3（`:47`/`:50` 父子预算 / `max_cost_usd` 准入）+ V4（cost 投影）+ [`.rddf/reviews/adr-0096-d4-ruling.md`](../reviews/adr-0096-d4-ruling.md)（architect 2027-01-01 裁决 Q1=C + H3）+ [`.rddf/reviews/adr-0096-d4-wiring-gap-audit.md`](../reviews/adr-0096-d4-wiring-gap-audit.md)（as-of `51caccbc`）
**delta**: added run-ledger-usd-cost-wiring
**语义要求**: `set_llm_provider`（L1→`TurnProviderAdapter`）链的 provider 响应 USD MUST **经账本为唯一权威源**（`cost_micro()` 可读且非 0） | `max_cost_usd` 准入 MUST 能被累计花费触发（`scope == "run" && kind == "max_cost_usd"`） | `ChatResult`/`HarnessRunResult.cost_usd` MUST 与权威成本口径一致 | 本地 `CostTracker.total_cost_usd` MUST NOT 与账本双计 | 未知模型/默认价 MUST NOT 标 `exact`（D4 `:66`）

<!-- ledger-required -->

## Status: ✅ SHIPPED（2027-01-02 直接 builder 切片（未建 openspec change）：代码+测试+verify 报告已落盘；commit `fb466917`；`tests/test_run_ledger_usd_cost_wiring.cpp` 5 cases/40 assertions；全量 `ctest -LE must_realllm` rc=0；verify `.rddf/reviews/run-ledger-usd-cost-wiring-verify.md`；**不宣称 D4 已闭合 / V4 判据全证**）

## metis 结论（2027-01-01 · 立项 gap 分析，预算 1 轮 · 批量三份之一）

| metis 面 | 结论（要点） | 本提案处置 |
|---|---|---|
| 隐藏意图 | token 与 USD 各自唯一权威源 + 读者映射（`budget_controller.cpp:134-137`、`chat_session.cpp:1086/:1121/:1375` 现在读本地）；不得以注记收窄规范 | 语义要求删「或」锁死账本为唯一权威；读者映射表 AC；负向 AC |
| 歧义（P0） | ① 「或明确定义的权威口径」/「或一致」两处逃逸口；② 价格来源归属未交代（`cost_per_token_for` 是 `budget_controller.cpp:17-34` 的 file-static，默认价 `0.000001`）；③ 「只做 USD、token 归因在 H2」边界不成立（若走装饰器回填则需 H2 同款归因）；④ 精度语义未定义（`to_ledger_usage` 只要 `cost_usd > 0.0` 就标 `exact`，`agent_harness.cpp:237-240`；默认价/ `llround` 成 0 ⇒ `{0, exact}`）；⑤ 局部 double 与账本 int64 容差未定义；⑥ AC-2/AC-3 用私有 `cost_micro_`；AC-3 留「或按 D3 真值表归因」 | 全部按建议修：删「或」；补定价来源 + 精度 AC；二选一写死路径（本提案选**填 `TurnUsage.cost_usd`** 与 harness 现有 `submit` 同一 `call_id`，独立于 H2 归因机制）；补微单位取整/容差/混合精度 AC；改用 `cost_micro()` 公开读法；AC-3 锁死 `scope=="run" && kind=="max_cost_usd"` |
| AI slop 风险 | 把「L1 缺口」升级为必改 `TurnUsage` 契约：需先枚举读者（`to_ledger_usage`、`agent_harness.cpp:636` 未挂账本分支、`tests/test_chat_session_llm_scope.cpp:329/:361/:371`）；「有负向断言」不具体 | 加「读者迁移 AC」（全量读者清单 + 改前/改后断言）；负向断言写具体（`entry_count==1` / `total_cost_usd` 只增一次） |
| 缺失的验收标准 | 权威源裁定 AC（逐读者映射）；拒绝三元组精确断言；精度 AC（命中价目表/未命中默认价/本地 0 价）；微单位取整 AC；混合精度求和 AC（`add_dim` `run_ledger.cpp:33-48` 依赖 map 迭代顺序）；`estimated` 是否计入 `cost_micro_`（现状计入；`run_ledger.cpp:180-183`）；`max_cost_usd<=0`→`-1` / 恰好等于 / 跨阈值边界 | 写入 AC-2/3/4/5/6/7/8/9 |
| 边界情况 | 混合条目 `exact + not_applicable` 落 else 分支顺序相关 ⇒ `agent_harness.cpp:627-630` 会把非 0 exact 总额投影成 `0.0`；本地 `llama/gguf/local` 0 价是**正确**的（不得被 AC 误伤，精度仍 `not_applicable`）；legacy `chat_session.cpp:1063` 走 `enable_turn_loop=false` 与账本口径要说明；`max_cost_usd_micro` `llround(double*1e6)`，`admit` 用 `>=` | 写入「边界与夹具约束」；AC 逐条覆盖 |
| 建议修改 | P0 7 条 + P1 3 条（按 metis 逐条采纳）；Why「总成本无界」措辞收窄（事后记账，上界=累计+单次过冲） | 见上 |

## 共享不变量与接口（与 `run-ledger-subengine-wiring`、`run-ledger-token-silent-loss` 共用）

- **一处物理 provider 响应 = 一条账本条目**（`issue_call_id()` + `submit` 幂等）；本提案走 **`TurnUsage.cost_usd` 填入**路径（与 harness 现有 `submit` 同一 `call_id`）——**独立于 H2 的归因机制**（不依赖装饰器回填）。
- **token / USD 各自唯一权威源**：本提案定 **USD 权威源 = `RunLedger`**（`cost_micro()` 可读）；本地 `CostTracker.total_cost_usd` 与读者（见 AC-2 表）须按此裁定迁移。
- **本地 USD 双加（`CostTrackingDecorator` + `ToolRegistry::cost_callback_`）→ 归 H1 防双写对拍**。
- **负向 AC（三份共同）**：验收报告/commit 不得写「D4 已闭合 / V4 判据全证」类结论；ADR 注记回填仅留待办（architect 写集）。
- **范围锁拒绝规则**：触碰 AC-1 白名单外文件 ⇒ 停手报用户/planner。
- **行号口径**：代码行号 as-of HEAD `ef27f48e`（`git diff --name-only 51caccbc..HEAD -- src pdk include tests examples lib` 为空）；ADR 行号只引 `:47`/`:50`/`:59`。

## Why

- **oracle 复核发现（2027-01-01，`.rddf/reviews/adr-0096-d4-ruling.md` H3）**：本仓主流生产 `set_llm_provider`（L1 → `TurnProviderAdapter`）链上 **USD 根本没有进入 `RunLedger`**：
  1. `src/common/llm/turn_provider_adapter.cpp:104` — `usage.cost_usd` 保持 **0**（金额只记在 `CostTrackingDecorator`）；
  2. `pdk/chat_session/src/agent_harness.cpp:237-243` `to_ledger_usage` 把它标为 `Precision::not_applicable`（值 0）；
  3. `src/common/runtime/run_ledger.cpp:180-183` 只在 `exact`/`estimated` 时累加 `cost_micro_` ⇒ **`cost_micro_` 恒不增长**。
- **后果一**：`RunLedger::admit` 的成本硬上限判断 `cost_micro_ >= limits_.max_cost_usd_micro`（`run_ledger.cpp:89-90`；限额来自 `chat_session.cpp:945-949` 的 `AgentConfig.max_cost_usd`）在这条链上**永远不会因花费触发**；本地 `ExecutionBudget::exceeded()` 也根本不检查 USD（`src/core/types/budget.h:81-91`）。⇒ 该链的 USD 成本无上界（**注意：`admit` 在调用前判定 ⇒ 即便修好也只能做到「累计后下一次 `admit` 拒绝」（事后记账），上界 = 累计 + 单次过冲，不是严格硬上限**）。
- **后果二**：`HarnessRunResult.cost_usd` / `ChatResult.cost_usd` 从账本 `not_applicable` 读出 **`0.0`**（`agent_harness.cpp:627-630`、`chat_session.cpp:991`；usage entry 随之只写 `tokens` 有效或 `cost_usd=0`，`:1174-1182`）；真实 USD 只累加在本地 `CostTracker.total_cost_usd`（`budget_controller.cpp:109-111`），经 `get_total_cost_usd()`（`:134-137`，**不读账本**）供 `engine->get_session_cost()`（`engine.cpp:186-187`）、`budget.checked`（`chat_session.cpp:1086`）和持久化 `budget.used`（`:1375`）读取。
- **既有 V4 测试恰好没覆盖这条链**：`tests/test_chat_session_llm_scope.cpp:329` 设 `cost_usd=0.0`、`:346-349` 用独立 `BudgetController bc` 直接挂账本（provider 未套 `CostTrackingDecorator`）、`:371` 断的是 `0.0 == 0`；真值表成本测试（如 `tests/test_run_ledger_truth_table.cpp:139`）手工提交 exact cost，绕过了 `TurnUsage` 恒 0 的契约。
- **为什么现在做**：D4 订正注已把「USD 维未入 RunLedger」写进现行口径；若只留文档限定而无实现归属 ⇒ 成本准入（`max_cost_usd`）长期失效、cost 投影长读 `0.0`。

## What Changes

**In Scope**：
- **USD 维入账本（路径写死：填 `TurnUsage.cost_usd`）**：使 `set_llm_provider`（L1→`TurnProviderAdapter`）链的 provider 响应 USD 经 `to_ledger_usage` → `RunLedger::submit` 入账、`cost_micro()` 可读且非 0；定价来源（`cost_per_token_for`，`budget_controller.cpp:17-34`）的归属/搬移由 design 定。
- **`max_cost_usd` 准入可触发**：真实 `CostTrackingDecorator` + `set_llm_provider` 链测非零 USD → `RunLedger::admit` 的成本硬上限可命中（`scope == "run" && kind == "max_cost_usd"`，`run_ledger.cpp:97-98`）。
- **投影口径一致**：`ChatResult.cost_usd` / `HarnessRunResult.cost_usd` 与权威成本口径一致（非 `0.0`），usage entry（`chat_session.cpp:1174-1182`）随之正确。
- **权威源裁定**：USD 权威源 = `RunLedger`；列全读者映射表（见 AC-2），本地 `CostTracker.total_cost_usd` 与账本不双计。
- **V4 cost 夹具迁移**：`tests/test_chat_session_llm_scope.cpp:329,:371` 及 `TurnUsage.cost_usd` 全量读者（`to_ledger_usage`、`agent_harness.cpp:636`）按新契约改写（不删）。
- **`add_dim` 混合精度缺陷**（`run_ledger.cpp:33-48` 顺序相关）：修 + 顺序无关断言（本提案范围明确含 `run_ledger.*`）。

**Out of Scope**：
- D4 `:59` 未接的调用面接线（H1 `run-ledger-subengine-wiring`）。
- token 静默丢失（H2 `run-ledger-token-silent-loss`）；本提案走 `TurnUsage.cost_usd` 路径，**不依赖 H2 的归因机制**。
- 改 `CostTrackingDecorator` 计价算法（模型价目 / 估算语义）——除非 design 判定必须（若必须 → 须与 H2 对拍）。
- `ExecutionBudget::exceeded()` 加 USD 检查（如需要，design 判 / 另案）。
- 本地 USD 双加（`cost_callback_` + decorator）→ 归 H1 防双写对拍。

## 关键场景

- `set_llm_provider` + `CostTrackingDecorator` 链 ⇒ provider 响应非零 `cost_usd` ⇒ 账本 `cost_micro()` 累加 ⇒ `HarnessRunResult.cost_usd` / `ChatResult.cost_usd` 非 0。
- `max_cost_usd` 累计达到阈值 ⇒ `RunLedger::admit` 因花费拒绝（`scope=="run" && kind=="max_cost_usd"`）。
- 本地 `CostTracker.total_cost_usd` 与账本权威源统一（不双计）。
- `not_applicable` 精度仍用于真正无成本字段的路径；本地 0 价模型（`llama/gguf/local`）仍 `not_applicable`。
- 混合条目（exact + not_applicable）求和与顺序无关。

## Acceptance Criteria

- [ ] **AC-1（范围锁 / baseline）**：`<change-base>` = builder 开工基线（`git rev-parse HEAD` 实测）；改动仅限 `src/common/llm/turn_provider_adapter.*`、`pdk/chat_session/src/agent_harness.*`、`src/common/runtime/run_ledger.*`（**需要**：`add_dim` 混合精度缺陷）、`src/common/llm/cost_tracking_decorator.*`（如需）、`src/modules/budget/budget_controller.*`（如需）、测试、验收报告、台账；不碰 ADR / 不碰 `pdk/loop_agent` 接线（H1 范围）。触碰白名单外文件 ⇒ 停手报用户/planner。
- [ ] **AC-2（权威源裁定 + 读者映射表，删「或」）**：明确规定 **USD 权威源 = `RunLedger`**；列全读者并写明改后读谁：`HarnessRunResult.cost_usd`、`ChatResult.cost_usd`（`chat_session.cpp:991`）、legacy `chat_session.cpp:1063`、`budget.checked`（`:1086/:1121`）、持久化 `budget.used`（`:1375`）、`budget_controller.cpp:134-137`、`engine.cpp:186-187`；负向断言「同一响应只在一处累加」。
- [ ] **AC-3（USD 入账本 + 拒绝三元组）**：`set_llm_provider` 链单测：provider 响应非零 `cost_usd` ⇒ `RunLedger::cost_micro()`（公开读法，`run_ledger.h:113`）非 0（不再是 `not_applicable`/0）；`max_cost_usd` 命中时断言 `constraint.hit == true && scope == "run" && kind == "max_cost_usd"`（`run_ledger.cpp:97-98`，真值表 T8 `tests/test_run_ledger_truth_table.cpp:136-149` 同款）。
- [ ] **AC-4（精度 AC — 三输入）**：USD 在「模型名命中价目表 / 未命中（默认价 `0.000001`）/ 本地模型（0.0）」三种输入下的精度枚举（`exact` / `estimated` / `unavailable`）断言；**未知模型不得标 `exact`**（D4 `:66`）；`not_applicable` 仅用于真正无成本字段的路径（负向：本地 0 价路径仍 `not_applicable`，不被一刀切改 exact）。
- [ ] **AC-5（微单位取整 + 容差）**：极小花费 `llround(cost*1e6)`（`agent_harness.cpp:239`）为 0 时不得 `{0, exact}`（改累加策略或定义「0 微单位时精度不得为 exact」）；本地 `double` 与账本 `int64` 的「一致」定义容差（或改累加方式）；边界断言阈值。
- [ ] **AC-6（混合精度求和 + `add_dim` 修复）**：`add_dim`（`run_ledger.cpp:33-48`）`exact + not_applicable` 落 else 分支 ⇒ 结果依赖条目顺序（`agent_harness.cpp:627-630` 会把非 0 exact 总额投影成 `0.0`）；要求**顺序无关断言** + 修 `add_dim`；`estimated` + `exact` 的 `add_dim` 结果亦有断言。
- [ ] **AC-7（`estimated` 是否计入 `cost_micro_`）**：现状 `run_ledger.cpp:180-183` 计入 `estimated` ⇒ 是否允许估算值触发 `max_cost_usd` 拒绝须写死并断言（design 判）。
- [ ] **AC-8（读者迁移 + legacy 路径）**：枚举 `TurnUsage.cost_usd` 全部读者（至少 `to_ledger_usage`、`agent_harness.cpp:636` 未挂账本分支 `out.cost_usd += resp.usage.cost_usd`、`tests/test_chat_session_llm_scope.cpp:329/:361/:371`）并给改前/改后值断言；`tests/test_chat_session_llm_scope.cpp:329,:371` 的 `0.0`/`not_applicable` 断言按新契约改写（不删）；`chat_session.cpp:1063` legacy 路径与账本口径的关系说明（不改但别声称一致）。
- [ ] **AC-9（边界 + 负向）**：`max_cost_usd <= 0` → `-1`（不限）、恰好等于阈值、跨阈值三类边界（`chat_session.cpp:945-949`、`run_ledger.cpp:89-90` 的 `>=`）；L3 `set_provider` 路径不受影响（负向 AC）；不双计（`entry_count==1`、`total_cost_usd` 只增一次）。
- [ ] **AC-10（门禁 + 验收报告 + 台账）**：`ctest --test-dir build-test -LE must_realllm -j<budget>` rc=0；验收报告 `.rddf/reviews/run-ledger-usd-cost-wiring-verify.md`；objective §11 台账行；索引/台账守卫 rc=0；**不得写「D4 已闭合 / V4 判据全证」类结论**。

## 边界与夹具约束（必须遵守）

- **`TurnUsage.cost_usd 恒 0` 是既有契约**（`turn_provider_adapter.cpp:104` 注释、`agent_harness.cpp:223` 注释、`tests/test_chat_session_llm_scope.cpp:329/:361/:371`）⇒ 改它前先枚举读者（AC-8），不先枚举不动手。
- **`to_ledger_usage` 精度**：`cost_usd > 0.0` 就标 `Precision::exact`（`agent_harness.cpp:237-240`）⇒ 未知模型/默认价/取整 0 不得 exact（D4 `:66`）。
- **`add_dim` 混合精度缺陷**（`run_ledger.cpp:33-48`）：结果依赖 map 迭代顺序（else 分支 `return v.precision`）—— 本提案范围内修。
- **`max_cost_usd_micro` 由 `llround(double*1e6)` 产生**（`chat_session.cpp:945-949`）；`admit` 用 `>=`；`max_cost_usd <= 0` 映射为 `-1`（不限）。
- **本地 0 价模型**：`cost_per_token_for` 对 `llama/gguf/local` 返回 0.0（`budget_controller.cpp:21-23`）⇒ 这条链 USD 恒 0 是**正确**的，不应被误伤；精度仍 `not_applicable`。
- **`estimated` 也算 `cost_micro_`**（`run_ledger.cpp:180-183`）⇒ 准入会被估算触发，需 design 定口径。
- **按 `submit` 早于 `!resp.ok` 判断**（`submit` 在 `agent_harness.cpp:620`）⇒ 失败响应也产生条目。
- **与 H2 的边界**：本提案走 `TurnUsage.cost_usd` 填入路径（同一 `call_id`），**独立于 H2**；改 `CostTrackingDecorator` 时与 H2 design 对拍。
- **`ExecutionBudget::exceeded()` 不检查 USD**（`src/core/types/budget.h:81-91`）：若需要，另案 / design 判。
- **不碰**：`docs/adr/**`；Gate 条件；`enable_turn_loop` 默认值；`pdk/loop_agent` 接线。

## Capabilities

- `set_llm_provider` 链的 USD 经账本可读且非 0（`HarnessRunResult/ChatResult.cost_usd` 不再恒 `0.0`）。
- `max_cost_usd` 成本准入可被累计花费触发（事后记账，上界 = 累计 + 单次过冲）。
- 本地 `CostTracker` 与账本 USD 口径统一（不双计）。

## Impact

- **改动面**：`src/common/llm/turn_provider_adapter.{h,cpp}`、`pdk/chat_session/src/agent_harness.{h,cpp}`、`src/common/runtime/run_ledger.*`（需要：`add_dim`）、`src/common/llm/cost_tracking_decorator.*`（如需）、`src/modules/budget/budget_controller.*`（如需）；测试 + 验收报告。
- **风险**：① `TurnUsage.cost_usd` 恒 0 是既有契约 ⇒ 改它会影响其它读者（AC-8 全量枚举）；② 与 `CostTracker` 双计风险（须负向断言）；③ `add_dim` 混合精度缺陷；④ 真实 USD 计价语义（模型价目）不在本提案。
- **估时**：中（跨 llm/budget/ledger 三层的契约改动 + 链测）。
- **依赖**：architect 裁决已出（`.rddf/reviews/adr-0096-d4-ruling.md` H3，commit `ef27f48e`）；**重叠文件**（`cost_tracking_decorator.*`、`budget_controller.*`、`agent_harness.*`、`run_ledger.*`）→ 建议实施顺序：H2 的 call_id 归因契约先于 H3（若 H3 选装饰器/预算回填候选；本提案已选 `TurnUsage` 路径，可与 H1 并行）。
