# loop-runtime-execution-scope-e1-5 — 回滚切换演练（AC-E15-5 / V5-b）

日期：2026-12-22 · 角色：builder · worktree：`.rddf/wt/loop-runtime-execution-scope-e1-5`

依据：归档 change `openspec/changes/archive/2026-12-22-loop-runtime-execution-scope-e1/design.md` §5 四步。

## Step 1 — 单点回滚开关（`loop/meta_loop` provider 解析改回仅 TLS）

- 临时 patch：`run_meta_loop` 的 `provider = resolve_loop_provider(binding)` → `provider = tls_parent_provider`
- 切换前（正常实现）：
  - `test_meta_loop_bridge "loop/meta_loop: ChatSession harness path resolves the provider from the run scope"` → **PASS**
- 切换后（单点回滚）：
  - 同一条测试 → **FAIL**（`test cases: 1 | 1 failed`；harness 路径无 TLS 权威 ⇒ scope 不再被解析）
- 库内对照组（legacy 直调走 TLS）：
  - `test_loop_agent_plugin "loop/process_task: normal call with MockProvider"` → **PASS**（6 assertions）
- 恢复：`pdk_entry.cpp` 恢复，重跑目标测试 PASS。

## Step 2 — 取消域回滚（`AgentHarness::run` 不再传 scope）

- 临时 patch：`pdk/chat_session/src/chat_session.cpp` 两处 `harness_->run(..., &run_scope)` → 传 `nullptr`
- 切换前（正常实现）：`test_meta_loop_bridge "loop/meta_loop: ChatSession harness path resolves the provider from the run scope"` → **PASS**
- 切换后（取消域回滚）：
  - 同一条 scope 解析测试 → **FAIL**（`test cases: 1 | 1 failed`，scope 不再传达到工具）
  - 备注：`harness: external stop_token during an in-flight provider call yields Cancelled` 在该 patch 下仍 PASS（chat 自身 turn token 取消链仍在，取消退回到「只到 harness/provider 边界」形态，不退更差 —— 与 §5 第 2 步预期一致）。
- 库内对照组：`test_loop_agent_plugin "loop/process_task: normal call with MockProvider"` → **PASS**。
- 恢复：`chat_session.cpp` 恢复，重跑 12 个相关测试目标全绿。

## Step 3 — 库内对照组

- legacy SECTION / legacy 直调测试在 Step 1、Step 2 两次回滚下均 **PASS**（见上）。

## Step 4 — 不得回退项（ADR-0096 D5）核对

- 回滚路径未引入「以 TLS 为权威」的双权威并存（回滚只在临时 patch 中，恢复后 scope 仍是唯一权威，TLS 命中仅白名单行）。
- 未删除旧测试断言：`git diff --numstat examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` = `378 0`（只增不减）；旧 SECTION 标题逐字保留（grep 各命中 1 次）。

## 恢复确认

恢复后重建并重跑：
```
ctest --test-dir build-test -R '^(test_meta_loop_bridge|test_loop_agent_plugin|test_loop_agent_fork_join|test_loop_agent_autonomous|test_loop_agent_cancellation|test_plan_execute_loop_integration|test_fork_join_loop_integration|test_run_scope_provider|test_chat_session_llm_scope|test_cancellation_registry|test_provider_llm_tool_empty|test_fork_join_dsl_real_parallel)$'
→ 100% tests passed, 0 tests failed out of 12
```
