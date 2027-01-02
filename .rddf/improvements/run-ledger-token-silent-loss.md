# run-ledger-token-silent-loss

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: bugfix
**主题**: token 静默丢失（挂载窗口内未 submit 的 CostTrackingDecorator 调用）：调用归因/去重机制 + 不双写对拍
**Baseline items**: （无）
**架构依据**: [ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md) D4（`:59` 单账本多投影；2027-01-01 现行口径订正「代价」句）+ D3（`:47`/`:50` 父子预算）+ [`.rddf/reviews/adr-0096-d4-ruling.md`](../reviews/adr-0096-d4-ruling.md)（architect 2027-01-01 裁决 Q4 行 + H2）+ [`.rddf/reviews/adr-0096-d4-wiring-gap-audit.md`](../reviews/adr-0096-d4-wiring-gap-audit.md) §「token 静默丢失链路」（as-of `51caccbc`）
**delta**: added run-ledger-token-silent-loss
**语义要求**: 挂载 `run_ledger` 的窗口内，每次真实 provider 响应 MUST 有且仅有一次 token 记账（**挂载窗口内 token 唯一口径 = 账本**；未挂账本才本地计数） | `submit` 过的调用 MUST NOT 被二次计入本地计数（`tokens_consumed == 0` 语义保持） | `run_ledger` 只读投影 MUST 仍只读账本 | 同 `call_id` 不同 usage 的 `submit` 静默失败（`run_ledger.cpp:170-171`）MUST NOT 被当成正确路径

<!-- ledger-required -->

## Status: ✅ SHIPPED（2027-01-02 直接 builder 切片（未建 openspec change）：最小归因去重机制落盘（harness bind call_id + record_llm_call 未绑定入账）；commit `75fe30cd`；H2 机制用例通过；全量 `ctest -LE must_realllm` rc=0；verify `.rddf/reviews/run-ledger-token-silent-loss-verify.md`；**不宣称 D4 已闭合 / V4 判据全证**）

## metis 结论（2027-01-01 · 立项 gap 分析，预算 1 轮 · 批量三份之一）

| metis 面 | 结论（要点） | 本提案处置 |
|---|---|---|
| 隐藏意图 | 一处物理 provider 响应 = 一条账本条目（不双写也不静默丢）；token/USD 各自唯一权威源；不得以注记收窄规范 | 语义要求锁死「挂载窗口内 token 唯一口径 = 账本」；共享不变量段；负向 AC |
| 歧义（P0） | ① AC-3 的「进账本或本地」把不变量拆软（挂载时 `projected_tokens_consumed()` 只读账本 ⇒ 进本地仍从投影消失 + 撞 `tokens_consumed==0` 断言）；② 「所有非 submit 调用方」无枚举集（漏 `engine.cpp:130` `cost_callback_`、`examples/pdk_chat_demo_evolution/evolution_session.cpp:211`）；③ `chat_session.cpp:2087/:2256` 窗口内外未定；④ AC-6「design + 测试消融证明」不可落地；⑤ 同 `call_id` 不同 usage 静默返回 false（`run_ledger.cpp:170-171`）未写；⑥ 改 `record_llm_call` 签名影响面不止 ABI —— `IBudgetController::record_llm_call` 是虚接口（`budget_controller.h:49`），有多个 mock 覆写（`tests/test_transition_guard.cpp:52`、`tests/test_cost_tracking_decorator.cpp:41`、`tests/test_harness_rsi_pilot.cpp:45/:69` 等） | 全部按建议修：语义要求/AC-3 二选一锁定账本；AC-5 加调用方枚举表 AC；AC-6 改可执行版本；加静默失败守卫 AC；mock 影响面 AC |
| AI slop 风险 | 把机制选择写成 AC-2「三选一或等效」（设计自由≠验收判据）；缺「负向断言」具体形态 | AC-2 改「design 给归因键 + `call_id` 来源 + 可执行断言」；负向 AC 写明 `entry_count == 物理响应数`、`commit_count==1` |
| 缺失的验收标准 | 可证伪归因 AC（会 submit 的 harness 调 vs 不经 submit 调 对照：① `commit_count==1`、`tokens_consumed==0`；② 账本 1 条归属且 `tokens_consumed==0`；合计 `entry_count == 物理响应数`）；调用方枚举表 AC；静默失败守卫；零 token 响应口径（`cost_tracking_decorator.cpp:41` `total_tokens > 0` 门）；mock 影响面 | 写入 AC-2/AC-3/AC-4/AC-5/AC-6/AC-7 |
| 边界情况 | `set_run_ledger`（`chat_session.cpp:953/:984`）与 `record_llm_call`（`budget_controller.cpp:104`）的 `shared_ptr` 读写竞争（并行 worker 线程）——本切片正踩其上；夹具陷阱：`test_meta_loop_bridge.cpp:328` 裸 mock（不在装饰链）不能当复现；自定义 summarizer `chat_session.cpp:2080-2081` 不调 provider 不调 `record_llm_call`；`submit` 在 `:620` 早于 `!resp.ok` | 写入「边界与夹具约束」；AC-7 加并发/生命周期一行；夹具写明必须 `set_llm_provider` + `CostTrackingDecorator` 链（`engine.cpp:284-288`） |
| 建议修改 | P0 5 条 + P1 3 条（按 metis 逐条采纳） | 见上 |

## 共享不变量与接口（与 `run-ledger-subengine-wiring`、`run-ledger-usd-cost-wiring` 共用）

- **一处物理 provider 响应 = 一条账本条目**：`submit` 的 `call_id` 由 `RunLedger::issue_call_id()` 签发（`src/common/runtime/run_ledger.h:80/:93`）；同 `call_id` 重复 `submit` 幂等（`run_ledger.cpp:169-171`）；同 `call_id` 不同 usage 的 `submit` **静默返回 false**（`run_ledger.cpp:170-171`；`refine` 只允许 `estimated→exact` 一次 `:187-203`）。
- **token 唯一权威源**：挂载窗口内 = `run_ledger`（`projected_tokens_consumed()` 只读账本，`budget_controller.cpp:123-133`）；未挂账本才本地 `tokens_consumed`。
- **USD 双加（`CostTrackingDecorator` + `ToolRegistry::cost_callback_`）→ 归 H1 防双写对拍**。
- **负向 AC（三份共同）**：验收报告/commit 不得写「D4 已闭合 / V4 判据全证」类结论；ADR 注记回填仅留待办（architect 写集）。
- **范围锁拒绝规则**：触碰 AC-1 白名单外文件 ⇒ 停手报用户/planner。
- **行号口径**：代码行号 as-of HEAD `ef27f48e`（`git diff --name-only 51caccbc..HEAD -- src pdk include tests examples lib` 为空）；ADR 行号只引 `:47`/`:50`/`:59`。

## Why

- **代码链路（as-of `51caccbc`，`.rddf/reviews/adr-0096-d4-wiring-gap-audit.md` §「token 静默丢失链路」）**：
  1. `CostTrackingDecorator::decorate_generate`（`src/common/llm/cost_tracking_decorator.cpp:42`）→ `budget_->record_llm_call(total_tokens, model)`（装饰器由 `src/core/engine.cpp:284-288` 强制装配）。
  2. `BudgetController::record_llm_call`（`src/modules/budget/budget_controller.cpp:104-106`）：挂上 `run_ledger_` 时**跳过** `cost_tracker_.tokens_consumed.fetch_add(...)`（`if (!run_ledger_)` 才累加）；`:109-111` 仍累加 `total_cost_usd`。
  3. `BudgetController::projected_tokens_consumed()`（`:123-133`）在有 `run_ledger_` 时**只读** `run_ledger_->total()`。
  4. ⇒ 当「`run_ledger` 已挂载 + 内层 provider 经 `CostTrackingDecorator` 绑同一父 `BudgetController` + 内层未 `submit`」**三条件同时成立**时，该响应的 token **既不进账本**（只有 harness `agent_harness.cpp:620` submit）**也不进本地计数**（`:104-106` 跳过）⇒ 从所有 token 投影消失（`run_ledger.total()` / `HarnessRunResult.tokens_used` / `ChatResult.total_tokens` / `projected_tokens_consumed()` / 事件 tokens）。
- **不止子引擎**：`run_ledger` 挂载窗口（`pdk/chat_session/src/chat_session.cpp:939-984`）内的 harness `overflow` 压缩摘要 `maybe_compact("overflow")` → `chat_session.cpp:963` → `Impl::maybe_compact`（定义 `:2023`）→ `:2087`（`turn_provider_->generate`）同样满足三条件 ⇒ **harness `chat()` 自身路径就可触发**。
- **architect 裁决（2027-01-01）Q4**：另案**独立**小切片（不并入 H1）；**不得只改 `budget_controller.cpp:104-106` 开关**；不预设「H1 接线后自动闭合」。

## What Changes

**In Scope**：
- **design 先定「调用归因 / 去重机制」**（核心）：
  - `BudgetController::record_llm_call(int tokens, const std::string& model)`（`src/modules/budget/budget_controller.h:49`；`IBudgetController::record_llm_call` 为**虚接口**）**无 `call_id`、无输入/输出拆分、无精度**；
  - harness 自身调用也**先**经 `TurnProviderAdapter` → `CostTrackingDecorator` → `record_llm_call`，**之后**才在 `agent_harness.cpp:620` `submit` ⇒ 无法靠开关区分「该入账本的未 submit 内层调用」与「随后会 submit 的 harness 调用」；
  - 必须先定义归因/去重机制（如 `call_id` 关联、或 submit 时的幂等回填、或装饰器侧延后记账），**并写清与 `submit` 幂等 / 同 call_id 不同 usage 静默失败（`run_ledger.cpp:170-171`）的避让**，再改实现。
- **覆盖 `run_ledger` 挂载窗口内所有非 submit 的 `record_llm_call` 调用方**（枚举表见 AC-5）：至少 `chat_session.cpp:963→:2087`（overflow 摘要）、`TrackingStream`（`cost_tracking_decorator.cpp:80,90`）、`engine.cpp:130`（`ToolRegistry::cost_callback_`，来自 `registry.cpp:355/:368/:407`）。
- **与 harness `submit` 的不双写对拍**：`tests/test_chat_session_llm_scope.cpp:302,382` 的 `tokens_consumed == 0` / 不双写断言（语义等价物）必须仍成立。
- **测试**：覆盖挂载窗口内未 submit 的 `CostTrackingDecorator` 调用 → token 记账归属（**挂载窗口内唯一口径 = 账本**）。

**Out of Scope**：
- D4 `:59` 未接的三类调用面接线（H1 `run-ledger-subengine-wiring`）。
- USD 维入账本 / `max_cost_usd` 准入（H3 `run-ledger-usd-cost-wiring`）。
- 改 `CostTrackingDecorator` 的 USD 估算语义（除非 design 判定必须，且需对拍）。

## 关键场景

- **overflow 摘要**：`chat()` 挂载 `run_ledger`（`:953`）→ `hres.stop_reason == "length"` → `maybe_compact("overflow")` → `chat_session.cpp:963` → `:2087` `turn_provider_->generate` ⇒ 三条件成立 ⇒ 当前 token 静默丢失；修后该调用有且仅有一次记账。
- **未 submit 的内层调用**：子引擎 / `generate_subgraph`（H1 接线前 / 之后残留路径）⇒ token 不丢。
- **harness 自身 submit 路径**：不得双写（`tokens_consumed == 0` 语义保持）。
- **TrackingStream**：流结束/析构 `record_llm_call(max_tokens_estimate_, ...)`（`cost_tracking_decorator.cpp:80,90`）⇒ 估算值记账，精度标记合理。
- **无装饰器链路**：内层 token 与本地装饰器 USD 均未入父账本（「未入父账本」档，D4 订正注原文）。
- **夹具**：复现「三条件」必须用 `set_llm_provider` + `CostTrackingDecorator` 链（`engine.cpp:284-288`），**不能**用 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:328` 的裸 mock（`ScopeChatFixture` 不在装饰链）。

## Acceptance Criteria

- [ ] **AC-1（范围锁 / baseline）**：`<change-base>` = builder 开工基线（`git rev-parse HEAD` 实测）；改动仅限 `src/modules/budget/budget_controller.*`、`src/common/llm/cost_tracking_decorator.*`、`pdk/chat_session/src/chat_session.cpp`（必要点）、测试、验收报告、台账；不碰 ADR / 不碰 `pdk/loop_agent` 接线（H1 范围）。触碰白名单外文件 ⇒ 停手报用户/planner。
- [ ] **AC-2（归因键 + call_id 来源 — 可执行断言，非说明文）**：design 给出归因键与 `call_id` 来源；测试对照两类调用：① 会 `submit` 的 harness 调用 → `commit_count == 1`、`tokens_consumed == 0`；② 不经 `submit` 的调用（overflow 摘要 / `TrackingStream` / `cost_callback_`）→ 账本收到 1 条（挂载窗口内唯一口径 = 账本）且 `tokens_consumed` 仍为 0；两者合计 `entry_count == 物理响应数`。
- [ ] **AC-3（overflow 摘要 · 锁定账本口径）**：`chat_session.cpp:963→:2087` 路径在挂载窗口内被单测覆盖：未 submit 的内层调用 token 进**账本**（不得「进本地」——`projected_tokens_consumed()` 挂载时只读账本，见 `budget_controller.cpp:123-133`）；`tokens_consumed` 仍 0。
- [ ] **AC-4（覆盖 TrackingStream + 零 token 响应）**：`cost_tracking_decorator.cpp:80,90` 的估算调用被覆盖；`total_tokens > 0` 门（`cost_tracking_decorator.cpp:41`）的 0-token 响应 ⇒ 走 `unavailable` 而非静默无记录（或明确排除并写理由）。
- [ ] **AC-5（调用方枚举表 AC）**：验收报告给出 `grep -rn 'record_llm_call(' src pdk include` 与 `grep -rn 'turn_provider_->generate' pdk/chat_session` 的**全部**命中，逐行标注「窗口内/外 + 是否由本切片覆盖 + 原因」（必须点名 `engine.cpp:130`、`chat_session.cpp:2087/:2256`、`examples/pdk_chat_demo_evolution/evolution_session.cpp:211`（窗口外，标排除理由）；自定义 summarizer `chat_session.cpp:2080-2081` 不调 provider → 标出）。
- [ ] **AC-6（静默失败守卫 AC）**：同 `call_id` 不同 usage 的第二次 `submit`（`run_ledger.cpp:170-171` 返回 false）会被测试发现（断言返回 true 或断言 `commit_count`），不能用「没抛异常」通过。
- [ ] **AC-7（AC-6 可执行版本 + 并发/生命周期）**：至少一条测试直接断言「不经 `submit` 的调用仍产生记账归属」（覆盖未 submit 调用）；保留「不得只改 `if (!run_ledger_)` 开关」的文字约束；`set_run_ledger`（`chat_session.cpp:953/:984`）与 `record_llm_call`（`budget_controller.cpp:104`）的 `shared_ptr` 读写竞争**是否在本切片修**须明确（design 写死）。
- [ ] **AC-8（mock 影响面）**：若改 `IBudgetController::record_llm_call`（`budget_controller.h:49`）签名 ⇒ 列出全部覆写者（`tests/test_transition_guard.cpp:52`、`tests/test_cost_tracking_decorator.cpp:41`、`tests/test_harness_rsi_pilot.cpp:45/:69` 等）并纳入 AC（同步改）。
- [ ] **AC-9（与 harness submit 不双写）**：harness 自身 `submit` 路径仍只记一次（`tests/test_chat_session_llm_scope.cpp:302,382` 的 `tokens_consumed == 0` / 不双写断言语义等价物保持）。
- [ ] **AC-10（不预设 H1 自动闭合）**：本切片独立于 `run-ledger-subengine-wiring` 验收；不把「H1 接线后自动闭合」写入依赖/判据。
- [ ] **AC-11（门禁 + 验收报告 + 台账）**：`ctest --test-dir build-test -LE must_realllm -j<budget>` rc=0；验收报告 `.rddf/reviews/run-ledger-token-silent-loss-verify.md`；objective §11 台账行；索引/台账守卫 rc=0；**不得写「D4 已闭合 / V4 判据全证」类结论**。

## 边界与夹具约束（必须遵守）

- **不得只改 `budget_controller.cpp:104-106` 开关**（三条机制理由见 Why / In Scope）。
- **`record_llm_call` 签名改动影响面**：`IBudgetController::record_llm_call` 是虚接口（`budget_controller.h:49`）⇒ 有多个 mock 覆写者；改签名须同步全部。
- **夹具陷阱**：`test_meta_loop_bridge.cpp:328` 的 `ScopeChatFixture` 用裸 mock provider（不在装饰链）⇒ 三条件不成立；复现必须用 `set_llm_provider` + `CostTrackingDecorator` 链。
- **自定义 summarizer**：`chat_session.cpp:2080-2081` `compaction_summarizer_` 分支不调 provider、不调 `record_llm_call` ⇒ 无需覆盖（枚举表标出）。
- **并发/生命周期**：`set_run_ledger`（`chat_session.cpp:953/:984`）与 `record_llm_call`（`budget_controller.cpp:104`）的 `shared_ptr` 读写竞争（并行 worker 线程）—— 本切片正踩在上。
- **`submit` 在 `:620` 早于 `!resp.ok` 判断**（失败响应也产生条目）。
- **四态精度**（`estimated` / `unavailable` / `not_applicable`）不得用 0 伪装。
- **与 H1 的边界**：H1 做 `admit`/`submit`/`release` 接线 + 防双写（含本地 USD 双加）；本切片做「未 submit 调用」的归因/去重。
- **不碰**：`docs/adr/**`；Gate 条件；`enable_turn_loop` 默认值。

## Capabilities

- 挂载 `run_ledger` 窗口内，任何经 `CostTrackingDecorator` 的 provider 响应 token 均有记账归属（不静默丢失）。
- 与 harness `submit` 不双写。
- `run_ledger` 投影语义不变（只读账本）。

## Impact

- **改动面**：`src/modules/budget/budget_controller.{h,cpp}`、`src/common/llm/cost_tracking_decorator.{h,cpp}`、`pdk/chat_session/src/chat_session.cpp`（必要点）、测试 + 验收报告。
- **风险**：① 归因/去重机制设计不当会撞破现有不双写断言（`test_chat_session_llm_scope.cpp:302,382`）；② 改 `record_llm_call` 签名会影响多个 mock 覆写者（见 AC-8）；③ 与 H1 防双写边界重叠需对拍；④ `shared_ptr` 竞争。
- **估时**：小～中（机制设计 + 定向测试）。
- **依赖**：architect 裁决已出（`.rddf/reviews/adr-0096-d4-ruling.md` Q4 行 + H2，commit `ef27f48e`）；**重叠文件**（`cost_tracking_decorator.*`、`budget_controller.*`、`agent_harness.*`、`run_ledger.*`）→ 建议实施顺序：H2 的 call_id 归因契约先于 H3（若 H3 选装饰器/预算回填候选）；H1 可并行。

## 附：裁决原文指针（不重写）

- architect 裁决 Q4 行见 `.rddf/reviews/adr-0096-d4-ruling.md` §一 Q4 行；移交约束见 §三 H2 行。
- 代码链路分级见 `.rddf/reviews/adr-0096-d4-wiring-gap-audit.md` §「token 静默丢失链路」。
