# loop-subengine-policy-audit-v2-v4-closure — 验收报告

- **change**: `loop-subengine-policy-audit-v2-v4-closure`（ADR-0097 V2/V3/V4 证据缺口 + D8 判别力实验）
- **worktree**: `.rddf/wt/loop-subengine-policy-audit-v2-v4-closure`（branch `openspec/loop-subengine-policy-audit-v2-v4-closure`）
- **基线**: `7188e81e`（P0/P1 产物 commit）
- **日期**: 2026-12-25
- **判据来源**: `openspec/changes/loop-subengine-policy-audit-v2-v4-closure/proposal.md` §Acceptance（AC-1..AC-5）
- **已用轮次**: 1

## 逐条判定

### AC-1 V2 错误码端到端 — PASS

- 产品改动：`pdk/loop_agent/src/pdk_entry.cpp` 新增 `child_result_error_code()`；`run_execute_plan`（:~569）与 `loop/run`（:~1263）不再硬编码 `"Unknown"`，读 `ExecutionResult.error_code`（`error_code == nullopt` 才保留 `Unknown`）；早退路径（provider 缺失 / 参数非法 / catch）不动；`loop/meta_loop` 不动。
- 测试：`examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp`
  - `AC-1: loop/execute_plan propagates ToolNotRegistered (not Unknown)` → PASS
  - `AC-1: loop/execute_plan propagates PermissionDenied (missing metadata -> fail-closed)` → PASS（`llama-default` 在子引擎 registry 中 `has_tool=true` 但无注册元数据 ⇒ `missing_metadata` ⇒ PermissionDenied）
  - `AC-1: child error_code==nullopt keeps Unknown (negative case)` → PASS
  - `AC-1: loop/run propagates child error_code (not Unknown)` → PASS（临时 `HYDRAFORGE_LOOP_DIR` + 最小 `react.agent.md`）
  - `AC-1: harness three-point E2E (meta / tool.execution.end / tool.audit.completed)` → PASS：`ToolCoordinator` + `InMemoryBus`，四处断言
    ToolResult.meta.error_code == `ToolNotRegistered`、tool message 含该码、`tool.execution.end` args.error_code、
    `tool.audit.completed` args/meta.error_code。
- 证据：`ctest --test-dir build-test -R test_subengine_error_code_e2e` → `All tests passed (51 assertions in 8 test cases)`。

**既有 `Unknown` 断言迁移清单**（开工 grep）：`tests/test_simple_orchestrator.cpp:176`、`tests/test_tool_result.cpp:59/397`（非 loop）、`examples/pdk_chat_demo/tests/test_loop_agent_plugin.cpp:357`（execute_plan 无 provider 早退路径，D1 不改 ⇒ 保持）、`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:588/644`（meta_loop，不改）。**无需迁移**，全部保持原样并全绿。

### AC-2 V3 真实嵌套与确定性并发 — PASS

- 测试：`tests/test_subengine_policy_matrix.cpp` 新增两用例
  - `ADR-0097 V2/V3 closure: real parent-child DSLEngine nested denial`：真父子 `DSLEngine`（父 `probe/child` → lambda 内建子引擎并注入 `inherit_parent_policy` + 共享 policy/transport/sink + origin）→ 父拒绝 ⇒ 子 `sub/tool` 调用计数 0；`asks == 1`；审计 `caller_source` 逐层可辨（`loop/probe:parent` / `loop/run:nested-child`，后者 `policy_result=denied_by_approval`）。
  - `ADR-0097 V3 closure: parallel same tool_call_id asks once (deterministic barrier)`：`std::barrier{2}` 双线程同一 `NodeExecutor` 同一 node_path；`ApprovalHandler` timeout=200ms；总耗时 < 5s；`asks == 1`；审计 1 次。
- 产品改动（被迫放宽 `node_executor.*`）：`subengine_memo_` 加 `in_flight` / `audit_in_flight` / `audit_failed` + `condition_variable`（`wait_for` 5s 上限）；`dispatch_to_tool` 原子占位（锁外调审批）、`deny_tool_call` 先写审计再发布结论 + `notify_all`；memo 占位移到危险命令守卫之后（避免早退留下悬空 `in_flight`）。
- 证据：`ctest -R test_subengine_policy_matrix` → `All tests passed (259 assertions in 5 test cases)`。

### AC-3 V4 实际 loop 路径审计父侧可断言 — PASS

- 产品改动：`ToolCallContext` 追加 additive 字段 `std::shared_ptr<IAuditSink> subengine_audit_sink`（`src/common/policy/execution_policy.h`，前置声明 `class IAuditSink;`）；`LoopScopeBinding::audit_sink` ← `ctx.subengine_audit_sink`；`apply_loop_subengine_contract(..., binding)` 优先用父侧 sink（空则新建，行为不变）；
- 测试：
  - `AC-3: real loop/execute_plan exposes audit records to the parent sink` → 5 字段非空 + `caller_source=loop/execute_plan:execute_plan` + JSON 不含 `policy_result`/`caller_source`（审计明细不进模型可见 JSON）
  - `AC-3: real loop/run exposes audit records to the parent sink` → `caller_source=loop/run:run`
  - `AC-3: FailingSink seam fails closed on the real loop path` → `sink->attempts >= 1`、`error_code == PermissionDenied`
- ABI：`breaking`（如实），见 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`；`bash tests/test_sync_pdk_contract.sh` → `0 错误`（4/4 PASS）。

### AC-4 D8 判别力实验 — PASS

| 突变 | 命令 | 结果 |
|---|---|---|
| ① 移除契约注入（`apply_loop_subengine_contract` 直接 `return true`） | `cmake --build build-test --target LoopAgent test_subengine_error_code_e2e` + `ctest -R "test_subengine_error_code_e2e\|test_subengine_security_defaults"` | `test_subengine_error_code_e2e` **Failed**（4 处断言：log 行 151/260/299/316）；`50% tests passed, 1 tests failed out of 2` |
| ② 折叠 `PermissionDenied` → `ToolNotRegistered`（`child_result_error_code`） | `cmake --build build-test --target LoopAgent test_subengine_error_code_e2e` + `ctest -R test_subengine_error_code_e2e` | **Failed**（行 151 AC-1 PermissionDenied、318 FailingSink）；`0% tests passed, 1 tests failed out of 1` |
| ③ 审计写失败放行（`audit_tool_call` 恒 `ok=true`） | `cmake --build build-test --target test_subengine_error_code_e2e test_subengine_security_defaults test_subengine_policy_matrix` + `ctest -R "…"` | **Failed 3/3**：e2e（151/318）、matrix（:235）、security_defaults（:198/200）；`0% tests passed, 3 tests failed out of 3` |

三次突变后均**恢复实现**（`grep -n MUTATION …` = 0 命中；恢复后目标 4 测试重跑全绿）。

全量验证（恢复后）：
- `nice -n 10 cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"` → rc=0
- `ctest --test-dir build-test -LE must_realllm -j"$(…build-budget.sh)"` → **397/397 100% passed, 0 failed**（其中 `housekeeping_pdk_closure` 环境 SKIP；基线 396 + 新用例 1 = 397 不减少）
- `bash tests/test_sync_pdk_contract.sh` → 4/4 PASS，0 错误
- 另修：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1822` 的 `tls_parent_provider` 行号白名单因 E3.5 插入行整体后移（命中集合未变，9 行）——按 E3 同款方式更新注释 + 行号。
- `build-test` configure：补 `-DAGENTICDSL_INSTALL_SDK=ON`（与主仓 cache 一致）后 test 总数 411（基线 410 + 1 新用例）。

### AC-5 ADR-0097 回填 — 待 architect（本 change 只登记待办）

按范围：AC-5 属 architect 角色（oracle→critic 复审后勾选 V2/V3/V4 + AC 映射/证据指针）。**builder 不勾选 V、不改 ADR-0097 正文**。

## 遗留清扫

- 改动文件中无 `TODO` / `FIXME` / 注释掉的代码 / 临时调试日志 / 跳过的测试 / 未替换的 mock。
- `MUTATION-*` 标记均已撤回（恢复后 grep 0 命中）。
- 新测试 `[subengine][v2][error-code]` / `[v4][audit]` / `[adr-0097][subengine][matrix][v3][nested|concurrent]`，无 `must_realllm` 标签。
- 已知遗留（登记，不本次处理）：ADR-0097 V3「父拒绝则子拒绝」在生产 `loop/*` 路径仍不成立（范围裁决 (a)：生产父策略通道 (b) 另立 ADR/change）；`node_executor` 的 `tool_call_count_++` 在并发测试下为已有数据竞争（E3 既有，不在本 change 范围）。
