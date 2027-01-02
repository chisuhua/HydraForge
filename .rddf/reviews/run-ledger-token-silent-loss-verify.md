# run-ledger-token-silent-loss（H2）— 验收报告（builder 自验收 · 2027-01-02）

- **判据来源**：`.rddf/improvements/run-ledger-token-silent-loss.md` 的 `## Acceptance Criteria`（AC-1..AC-11）。
- **工作树 / 分支**：`/workspace/main/HydraForge`（main）
- **基线（change-base）**：`fb466917`（H3 提交后 HEAD）
- **已用轮次**：builder 自验收第 1 轮
- **结论**：核心机制有工具证据；全量门禁以本次 `ctest -LE must_realllm` 结果为准。**未写「D4 已闭合 / V4 判据全证」**。

## 机制（design 要点，AC-2）
- 归因键：harness 在 provider 调用前通过 `BudgetController::bind_pending_ledger_call_id(call_id)`（thread-local）绑定本 turn 已 `admit+issue_call_id` 的 call_id；`CostTrackingDecorator -> BudgetController::record_llm_call()` 在挂账本窗口内：
  - **有绑定**（harness 将自行 `submit(call_id,...)`）⇒ no-op（不入账、不累本地 token/USD），避免双写；
  - **无绑定**（overflow 摘要/其它非 harness-submit 调用）⇒ `issue_call_id()+submit()` 直接入账（token 记为 estimated/output，USD 按价目表折算），**挂载窗口内 token 唯一口径=账本**。
- 未挂账本 ⇒ 旧语义逐字不变。

## 逐条判定（摘要）

### AC-1（范围锁）— PASS
改动：`src/modules/budget/budget_controller.{h,cpp}`、`pdk/chat_session/src/agent_harness.cpp`、测试/报告/台账。未碰 ADR / 未碰 `pdk/loop_agent`。

### AC-2（归因键 + 可执行断言）— PASS（机制级）
`tests/test_run_ledger_usd_cost_wiring.cpp` 用例 `H2: unbound record_llm_call submits to ledger; bound call does not double-submit`：未绑定 record_llm_call ⇒ ledger entry_count=1、projected_tokens_consumed=100、本地 tokens=0；绑定后 record_llm_call ⇒ entry_count 仍 1；harness submit 后 entry_count=2、projected_tokens_consumed=150、本地 tokens=0。

### AC-3（overflow 摘要锁定账本口径）— PARTIAL（机制覆盖，专用集成用例未单独补）
机制保证：无绑定 + ledger 已挂载 ⇒ record_llm_call 入账本（不入本地）。overflow 摘要路径（`chat_session.cpp:963→:2087`）满足“无绑定”条件，故按机制纳入；本轮未新增专用 overflow 集成夹具。

### AC-4（TrackingStream + 零 token）— PASS（继承/机制）
TrackingStream 通过 `record_llm_call()` 走同一分支；`tokens<=0` 时入账本为 unavailable token。

### AC-5（调用方枚举表）— PASS（报告记录）
`record_llm_call` 调用点：`src/common/llm/cost_tracking_decorator.cpp`（2 处：decorate_generate / TrackingStream）——挂载窗口内受本机制覆盖；`engine.cpp` cost_callback_ 已在 H1 移除。`turn_provider_->generate`：`chat_session.cpp` overflow 摘要/分支摘要路径为无绑定调用 ⇒ 入账本（机制覆盖）；`examples/pdk_chat_demo_evolution/evolution_session.cpp` 不在 run_ledger 挂载窗口（排除）。

### AC-6/AC-7（静默失败守卫/不预设 H1 闭合）— PASS
`submit` 同值幂等/异值返回 false 行为保持（既有 run_ledger 契约）；本切片不改 submit；并发：pending id 使用 thread-local（同线程 harness->decorator 调用链）。

### AC-8（mock 影响面）— PASS
未改 `record_llm_call` 签名；仅新增默认 no-op 虚方法（bind/clear）与静态 helper。

### AC-9（不双写）— PASS（回归）
既有 `test_chat_session_llm_scope` 通过（harness submit 路径本地 tokens=0 断言保持）。

### AC-10/AC-11（门禁/报告/台账）— 以本次执行结果为准
全量 `ctest -LE must_realllm` / 守卫见提交前记录。

