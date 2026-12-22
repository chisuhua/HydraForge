# loop-runtime-execution-scope-e1-5 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use skill_use("execute") to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 闭合 ADR-0096 v1.1 amendment D3.2 矩阵中归 E1.5 的 9 个可测子项（V1-a/c/d/e/f、V2-c/d/e、V5-b），含 2 处实现修复（嵌套子引擎 provider 传播、fork 分支 `loop/process_task` 的 TLS + 空 token）。

**Architecture:** 在 `pdk/loop_agent/src/pdk_entry.cpp` 内引入文件级 `LoopScopeBinding`（resolver + token + scope_hit；**不**改 `ToolCallContext` 结构），把 `loop/run` / `loop/execute_plan` / `loop/process_task` 改为 contextual 注册并让 child 工具闭包继承同一 binding；child engine 一律经父 run 的 `RunScopeProvider` 取 provider + 取消 token。legacy 直调保留 TLS 兜底（命中行集合 ⊆ 白名单）。

**Tech Stack:** C++20, Catch2 v3, 既有 `IToolRegistry::register_tool_function_contextual` / `RunScopeProvider` / `ProviderLLMTool`。

---

## Pre-flight (已核实)

- ADR-0096 v1.1 amendment ✅ Approved（D2 已落地，commit `23b06d48`）。
- 现状缺陷锚点：`pdk/loop_agent/src/pdk_entry.cpp:372-394`（run_process_task TLS+空 token）、`:409-431`（run_execute_plan TLS）、`:900-1085`（loop/run TLS）、`:212-296`（child 非 contextual）。
- 既有 E1 范式：`run_meta_loop`（`:597-620`）— contextual + scope resolver + `RunScopeProvider`。

---

### Task 1: `LoopScopeBinding` + `run_process_task` scope 化（V2-c/V2-d 基础）

**Files:**
- Modify: `pdk/loop_agent/src/pdk_entry.cpp`

- [ ] Step 1: 定义文件内 `struct LoopScopeBinding { LlmProviderResolver resolver; std::stop_token token; bool scope_hit=false; };` + `binding_from_ctx(const ToolCallContext&)` + `resolve_provider(binding)`（scope_hit ⇒ 只调 resolver；否则/返回 null ⇒ `tls_parent_provider` 兜底）。
- [ ] Step 2: `run_process_task(args, const LoopScopeBinding&)`：provider 走 `resolve_provider`；`generate(req, binding.token)`（不再固定空 token）；缺失 provider 返回 `ProviderNotConfigured` 原文（legacy 缺失保留现有错误口径，需与既有测试对齐）。
- [ ] Step 3: 主 registry 的 `loop/process_task` 改 `register_tool_function_contextual`，handler 由 `ctx` 构造 binding 并调用 `run_process_task(args, b)`。
- [ ] Step 4: 编译 `build-test` 目标，跑既有 `test_meta_loop_bridge` / `test_fork_join_loop_integration` 回归（先绿后改测试）。

### Task 2: `loop/execute_plan` + `loop/run` scope 化与 child 继承（V1-d）

**Files:**
- Modify: `pdk/loop_agent/src/pdk_entry.cpp`

- [ ] Step 1: `register_react_support_tools_for_child(child, const LoopScopeBinding&)` 改经 `child.get_tool_registry().register_tool_function_contextual` 注册 `loop/process_task` / `loop/execute_plan`，闭包捕获同一 binding（**不新建** child scope）。
- [ ] Step 2: `run_execute_plan(args, const LoopScopeBinding&)`：provider 走 `resolve_provider`；`RunScopeProvider(*provider, binding.token)` 包装后用于 `from_markdown` + `llama-default`；`register_react_support_tools_for_child(*child, binding)`。
- [ ] Step 3: `loop/execute_plan` 主注册改 contextual；`loop/run` 主注册改 contextual：provider 走 `resolve_provider(binding)`；token 取 `ctx.cancel_token`（legacy 保留 `args.cancellation_id` 路径，不双权威）；child engine 用 `RunScopeProvider`；`register_react_support_tools_for_child(*child, binding)`。
- [ ] Step 4: 确认 scope 命中时不再读 TLS 权威（grep 核对 `:942/:953/:989` 等旧读点已改）。

### Task 3: AC-E15-1(a)(b)(e) 测试 — 并行 meta_loop+calculate / 串行 chat 切换 / provider 生命周期

**Files:**
- Modify: `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`
- Modify: `tests/test_run_scope_provider.cpp`
- Modify: `tests/test_chat_session_llm_scope.cpp`

- [ ] Step 1: 同 turn 并行 `loop/meta_loop` + `calculate` 各一条 → 均 `ok=true`（V1-a）。
- [ ] Step 2: 同 session 串行两次 `chat()`，各设不同 provider → 按调用归属断言（V1-c）。
- [ ] Step 3: provider 切换 + 析构顺序用例：换 provider 后旧 run 不读新 provider；会话析构后无 UAF（V1-f；ASan 由 CI preset 承担）。
- [ ] Step 4: 分别跑目标测试确认新增用例先红（对旧实现）/ 后绿（对修复）。

### Task 4: AC-E15-1(c)(d) 测试 — 嵌套子引擎 + TLS 命中白名单 + scope 对抗

**Files:**
- Modify: `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`
- Modify: `tests/test_run_scope_provider.cpp`

- [ ] Step 1: 嵌套 `loop/run` → `loop/execute_plan`：父 scope resolver 返回 provider Y + TLS 设 provider X ⇒ 结果来自 Y（V1-d）。
- [ ] Step 2: TLS 命中行集合测试：`grep -n tls_parent_provider pdk/loop_agent/src/pdk_entry.cpp` 的命中行 ⊆ 测试内白名单集合（file:line），白名单与 `design.md` D4 同源（V1-e）。
- [ ] Step 3: fork 分支内 `loop/process_task` 同样 scope 对抗断言（provider 来自 Y）。

### Task 5: AC-E15-2(a)(b)(c) 测试 — 外部 token → 工具 / fork 分支 / 并行批次

**Files:**
- Modify: `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`
- Create: `examples/pdk_chat_demo/tests/test_fork_branch_scope_cancel.cpp` (or extend `tests/test_fork_join_loop_integration.cpp` — 择一并在 PR 记录)
- Modify: `examples/pdk_chat_demo/tests/CMakeLists.txt` (若新增 target)

- [ ] Step 1: 外部 `stop_token` → 阻塞工具取消（V2-c）。
- [ ] Step 2: 构造 `lib/loop/fork_join.agent.md` 形态 fork 图（task_a/b/c `tool_call loop/process_task`）：阻塞 provider + 外部 token ⇒ fork 分支内调用被 scope token 取消，错误码 `Cancelled`（V2-d）。
- [ ] Step 3: 外部 token → 并行 tool worker 批次内在途 provider 调用取消（V2-e）。
- [ ] Step 4: 目标测试跑红/绿验证；新 target 不得打 `must_realllm` 标签。

### Task 6: AC-E15-4 生命周期与残留

**Files:**
- Modify: `tests/test_chat_session_llm_scope.cpp`
- Modify: `tests/test_cancellation_registry.cpp`

- [ ] Step 1: 取消 / provider 抛异常 / 嵌套 provider 缺失 / 并行批次取消 四条路径后 `CancellationRegistry` 活跃条目数 == 0。
- [ ] Step 2: 嵌套 provider 缺失 ⇒ 错误码 `ProviderNotConfigured` 原文（不得降级 `Unknown`）。
- [ ] Step 3: 跑目标测试确认全绿。

### Task 7: AC-E15-3 变异实验（判别力）

**Files:**
- Read: `pdk/loop_agent/src/pdk_entry.cpp`
- Create: `.rddf/reviews/loop-runtime-execution-scope-e1-5-mutation-drills.md` (或在验收报告内登记)

- [ ] Step 1: 变异 M1：临时移除 fork 内 scope provider 传递 ⇒ AC-E15-2(b) 必须 FAIL，记录输出后恢复。
- [ ] Step 2: 变异 M2：临时移除 scope cancel token 传递 ⇒ AC-E15-2(b)/(c) 必须 FAIL，记录后恢复。
- [ ] Step 3: 变异 M3：临时移除 child engine 继承父 scope ⇒ AC-E15-1(c) 必须 FAIL，记录后恢复。
- [ ] Step 4: 确认恢复后目标测试重新全绿。

### Task 8: AC-E15-5 回滚切换演练（输出对照）

**Files:**
- Create: `.rddf/reviews/loop-runtime-execution-scope-e1-5-rollback-drill.md`

- [ ] Step 1: 按 `openspec/changes/archive/2026-12-22-loop-runtime-execution-scope-e1/design.md` §5 四步做临时 patch：单点回滚开关 → 重跑对照；取消域回滚 → 重跑；库内 legacy 对照组全绿；不得回退项检查。
- [ ] Step 2: 记录「切换前 vs 切换后」测试输出摘要（命令 + 关键断言 PASS/FAIL）。
- [ ] Step 3: 恢复实现并重跑对应测试确认全绿。

### Task 9: AC-E15-6/7/8 旧断言保留 + 构建验证 + 治理回填登记

**Files:**
- Modify: `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`
- Modify: `docs/active-status.md` (若计数变更需要；builder 写集)
- Create: `.rddf/reviews/loop-runtime-execution-scope-e1-5-verify.md` (留 verifier)

- [ ] Step 1: `git diff --numstat examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 只增不减；旧 SECTION 标题逐字保留（`no TLS provider and no run scope -> ProviderNotConfigured (V7)`、`legacy direct call: no scope token -> an in-flight provider call is not interrupted (V7)`）。
- [ ] Step 2: `bash tests/test_sync_pdk_contract.sh` 4/4；`ctest --test-dir build-test -LE must_realllm` 全绿；独立仓本地构建 + ctest + examples（`PDK_SYNC_WORK_DIR=... PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh`，不 commit/push）。
- [ ] Step 3: 登记 AC-E15-8 治理回填待办（ADR-0096 V1/V2 勾选与 AC 映射，architect 侧动作）并交回主会话。
