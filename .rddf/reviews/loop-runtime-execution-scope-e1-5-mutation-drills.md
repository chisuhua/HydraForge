# loop-runtime-execution-scope-e1-5 — 变异实验记录（AC-E15-3）

日期：2026-12-22 · 角色：builder · worktree：`.rddf/wt/loop-runtime-execution-scope-e1-5`

判据：每项变异使指定测试**必须 FAIL**（记录输出后恢复实现并确认重新 PASS）。

## M1 — 移除 fork 内 scope provider 传递

- 变异：`run_process_task(args, binding)` → `run_process_task(args, LoopScopeBinding{})`（child 注册的 `loop/process_task` 不再带父 binding）
- 命令：`cmake --build build-test --target LoopAgent -j<budget>` 后跑
  `./build-test/examples/pdk_chat_demo/tests/test_meta_loop_bridge "E1.5: loop/process_task resolves scope provider and propagates cancel token (V2-c/V2-d)"`
- 结果：**FAIL** — `REQUIRE( started.load() == 1 )` 失败（`0 == 1`），输出：
  ```
  fork blocking started=0 out={"error":"Branch execution failed at /main/task_a:
  Node execution failed: Tool 'loop/process_task' failed: parent provider not set.
  Call loop/set_parent_provider first.","error_code":"Unknown","ok":false,...}
  ```
- 恢复后：目标测试重新 PASS。

## M2 — 移除 scope cancel token 传递

- 变异：`auto res = provider->generate(req, binding.token);` → `auto res = provider->generate(req, std::stop_token{});`
- 命令：同上（target 改后重跑同一测试）
- 结果：**FAIL**（2 断言失败）：`cancelled_code` 为 false（`error_code` 非 `Cancelled`），fork 分支 `dump_has_cancelled` 为 false；输出显示 provider 在 token 未传递时走非取消路径（`"error":"Node execution failed: LLM generation failed: cancelled"`，`error_code:"Unknown"`）。
- 恢复后：目标测试重新 PASS。

## M3 — 移除 child engine 继承父 scope

- 变异：`register_react_support_tools_for_child(*child, binding);` → `register_react_support_tools_for_child(*child, LoopScopeBinding{});`（两处 child 创建点）
- 命令：
  `./build-test/examples/pdk_chat_demo/tests/test_meta_loop_bridge "E1.5: nested loop/run -> loop/execute_plan inherits parent run scope (V1-d)"`
- 结果：**FAIL** — `REQUIRE( scope_calls >= 3 )` 失败（`2 >= 3`）；子引擎 `loop/execute_plan` 未走 scope provider（scope 调用数少 1）。
- 恢复后：目标测试重新 PASS。

## 恢复确认

恢复实现（并重建 `LoopAgent` + `pdk_chat_session` + `test_meta_loop_bridge`）后，12 个相关测试目标全绿：

```
ctest --test-dir build-test -R '^(test_meta_loop_bridge|test_loop_agent_plugin|test_loop_agent_fork_join|test_loop_agent_autonomous|test_loop_agent_cancellation|test_plan_execute_loop_integration|test_fork_join_loop_integration|test_run_scope_provider|test_chat_session_llm_scope|test_cancellation_registry|test_provider_llm_tool_empty|test_fork_join_dsl_real_parallel)$'
→ 100% tests passed, 0 tests failed out of 12
```
