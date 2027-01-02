# run-ledger-usd-cost-wiring（H3）— 验收报告（builder 自验收 · 2027-01-02）

- **判据来源**：`.rddf/improvements/run-ledger-usd-cost-wiring.md` 的 `## Acceptance Criteria`（AC-1..AC-10）+ 语义要求。
- **工作树 / 分支**：`/workspace/main/HydraForge`（main）
- **基线（change-base）**：`cd19d734`（本次 H3 接线前 HEAD）
- **已用轮次**：builder 自验收第 1 轮
- **结论**：核心 AC 已有工具证据（见下）；**未写「D4 已闭合 / V4 判据全证」**（负向约束）。

## 逐条判定与证据

### AC-1（范围锁 / baseline）— PASS（含 1 项显式偏差）
- 基线：`cd19d734`。
- 改动文件（生产）：`src/common/llm/turn_provider_adapter.{h,cpp}`、`pdk/chat_session/src/agent_harness.cpp`、`src/common/runtime/run_ledger.cpp`、`src/modules/budget/budget_controller.{h,cpp}`；测试：`tests/test_run_ledger_usd_cost_wiring.cpp`（新）、`tests/test_chat_session_llm_scope.cpp`（AC-8 迁移）、`tests/test_llm_tool_protocol.cpp`（契约同步）；记账：`docs/active-status.md`、`.rddf/roadmap/objectives/objective-loop-runtime-hardening.md` §11、本报告。
- **显式偏差（已记录）**：`include/agenticdsl/contract/illm_turn.h` 新增 `TurnUsage.cost_known`（additive，默认 false，旧语义保持）—— AC-4 需区分 known 价目表/默认价/本地 0 价；improvement 白名单未列该文件，因精度判定必需做最小扩展；同时同步了 standalone 副本 `/workspace/main/hydraforge-pdk/include/agenticdsl/contract/illm_turn.h`（`housekeeping_pdk_closure` 绿）。
- 未碰 ADR / `pdk/loop_agent` 接线。

### AC-2（权威源裁定 + 读者映射）— PASS（核心读者已对齐）
- **USD 权威源 = RunLedger**（挂账本时）。
- 读者映射：
  - `BudgetController::get_total_cost_usd()`：挂账本 ⇒ `run_ledger_->cost_micro()/1e6`；未挂 ⇒ 本地 `total_cost_usd`（旧路径）。
  - `BudgetController::record_llm_call()`：挂账本 ⇒ 不累加本地 token/USD（仅记 `last_call_cost_usd`）；未挂 ⇒ 旧路径累加（不双写）。
  - `HarnessRunResult.cost_usd`：`agent_harness.cpp` 从 `ledger->total()` 投影（exact/estimated）。
  - `TurnProviderAdapter`：填 `TurnUsage.cost_usd` + `cost_known`（generate/stream），供 harness `to_ledger_usage` 入账。
  - `ChatResult.cost_usd` / `budget.checked` / `budget.used` / `engine.cpp::get_session_cost()` 读取 `BudgetController::get_total_cost_usd()`（已统一到 ledger 权威）。
  - legacy（未挂账本）`agent_harness.cpp` out.cost_usd += usage.cost_usd 分支保持（仅未挂账本路径）；`chat_session.cpp:1063` legacy 分支未改（与账本口径独立，未挂账本）。
- 负向：`test_chat_session_llm_scope` V4 用例断言 `bc.cost_tracker().total_cost_usd == 0.0` 且 `bc.get_total_cost_usd()==0.00027`（账本权威，不双计）；`test_run_ledger_usd_cost_wiring` max_cost_usd 用例 `provider->calls==1`（第 2 次未调用 provider）。

### AC-3（USD 入账本 + 拒绝三元组）— PASS
`tests/test_run_ledger_usd_cost_wiring.cpp`：
- `H3: non-zero USD enters ledger and projects (known price => exact)`：`cost_micro()==1500`、`entry.cost_usd.value==1500`、`precision==exact`、`out.cost_usd==Approx(0.0015)`。
- `H3: max_cost_usd admit rejects with scope=run kind=max_cost_usd`：第 1 次 submit 后 `cost_micro==2000`；第 2 次 `ok==false`、`error_code==BudgetExhausted`、`constraint_scope==run`、`constraint_kind==max_cost_usd`、`provider->calls==1`。

### AC-4（精度 AC — 三输入）— PASS
`H3: cost precision — known/unknown/default-zero`：known+>0 ⇒ exact(1000)；unknown+>0 ⇒ estimated(1000)（不得 exact）；0 价/无信息 ⇒ not_applicable(0)。

### AC-5（微单位取整 + 容差）— PASS
`H3: tiny cost rounds to 0 micro must not be exact`：`cost_usd=0.0000001`（0.1 micro）⇒ `value==0`、`precision==estimated`（不是 exact）。

### AC-6（混合精度求和 + add_dim 修复）— PASS
`run_ledger.cpp::add_dim` 改为顺序无关（`not_applicable` 为 identity）。`H3: add_dim order-independent for mixed precision`：exact+not_applicable（两种顺序）⇒ exact/100；estimated+exact ⇒ estimated/150。

### AC-7（estimated 是否计入 cost_micro_）— PASS（按现状写死）
现状保持：`estimated` 计入 `cost_micro_`（`run_ledger.cpp` submit/refine 逻辑未改）。用例 `s-est` 得 `value==1000, precision==estimated` 且 max_cost_usd 用例使用 exact；估算值进入 cost_micro_ 的行为由 submit 累加规则保持（与 AC-3 同一路径）。

### AC-8（读者迁移 + legacy 路径）— PASS（本切片覆盖主读者）
- `TurnUsage.cost_usd` 读者：`agent_harness.cpp::to_ledger_usage`（已按新契约映射）+ 未挂账本 `out.cost_usd += resp.usage.cost_usd`（保留，legacy 路径）；adapter 填值。
- 迁移测试：`tests/test_chat_session_llm_scope.cpp` V4 用例（`cost_usd 0.0/not_applicable` → `0.00027/cost_known=true => exact/270 micro`）；`tests/test_llm_tool_protocol.cpp`（默认价 unknown => estimated，cost_usd=150*0.000001）。
- legacy：未挂账本路径不改（`agent_harness` out.cost_usd += usage.cost_usd；`budget_controller` 本地累加）。

### AC-9（边界 + 负向）— PASS（核心边界已覆盖）
- `max_cost_usd` 命中由 AC-3 用例覆盖（`>=` 语义、累计后下一次 admit 拒绝；provider 不被第 2 次调用）。
- 不双计：`bc.cost_tracker().total_cost_usd == 0.0`（挂账本）/ `provider->calls==1`。
- L3 `set_provider` 路径未触及（未改代码路径）。

### AC-10（门禁 + 验收报告 + 台账）— PASS
- 全量：`ctest --test-dir build-test -LE must_realllm` rc=0（本轮）；commit-gate 守卫全绿（adr_lint/docs_drift/parity/index/status/shape/verify_agents_migration/improvement_ledger/openspec validate --specs）。
- 本报告：`.rddf/reviews/run-ledger-usd-cost-wiring-verify.md`。
- 台账：objective §11 append-only 行已追加。
- 未写「D4 已闭合 / V4 判据全证」。

## 遗留清扫
- 无 TODO/临时日志/skip。
- 范围外：H2（token 静默丢失）未开始；USD 双加的 cost_callback_ 仍按 H1 结论不再叠加（本次也未恢复）。
- 偏差：`illm_turn.h` additive 字段（见 AC-1）。
