# loop-subengine-policy-audit-v2-v4-closure Implementation Plan

> **For agentic workers:** Implement this plan task-by-task, following the TDD 5-step structure below. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 补齐 ADR-0097 V2/V3/V4 的证据缺口（错误码端到端、真实父子引擎嵌套+确定性并发、实际 loop 路径审计父侧可断言）并执行 D8 三项判别力实验。

**Architecture:** 产品改动集中在两处：`pdk/loop_agent/src/pdk_entry.cpp`（两处 `Unknown` 折叠改为读 `ExecutionResult.error_code`；子引擎 audit sink 改由调用方 `ToolCallContext::subengine_audit_sink` 提供/缺省新建）与 `src/modules/executor/node_executor.{h,cpp}`（子引擎去重 memo 原子化，扛并发同行同 id）。其余是测试与证据。

**Tech Stack:** C++20/23, Catch2, CMake, nlohmann_json, InMemoryBus, pdk plugin loader（libLoopAgent.so）

---

## File Structure

### Production Code

| File | Responsibility |
|---|---|
| `pdk/loop_agent/src/pdk_entry.cpp` | D1 helper + 两处错误码透传；D2 `LoopScopeBinding::audit_sink` + `apply_loop_subengine_contract` 接 binding |
| `src/common/policy/execution_policy.h` | D2 `ToolCallContext` additive 字段 `subengine_audit_sink`（+ `class IAuditSink;` 前置声明） |
| `src/modules/executor/node_executor.h` | D4：memo 三态 + `condition_variable` |
| `src/modules/executor/node_executor.cpp` | D4：原子占位（审批 / 审计），wait_for 上限，notify_all |

### Tests

| File | Responsibility |
|---|---|
| `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp`（新） | AC-1 三层 E2E（`PermissionDenied` / `ToolNotRegistered` / `nullopt→Unknown`）；AC-3 真实 loop 路径父侧审计 + FailingSink |
| `examples/pdk_chat_demo/tests/CMakeLists.txt` | 注册新测试（带 `LOOP_AGENT_SO_PATH`） |
| `tests/test_subengine_policy_matrix.cpp` | AC-2 新 SECTION：真父子引擎嵌套链 + barrier 并发 |

---

### Task 1: 开工清单 — 基线、迁移清单与 ABI 报告

**Files:**
- Create: `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`

- [ ] **Step 1: 落既有 `Unknown` 断言迁移清单**

Run: `grep -rn '"Unknown"' tests/*.cpp examples/pdk_chat_demo/tests/*.cpp | grep -i "error_code"`
Expected: 6 命中（`test_simple_orchestrator.cpp:176`、`test_tool_result.cpp:59/397`、`test_loop_agent_plugin.cpp:357`、`test_meta_loop_bridge.cpp:588/644`）；逐条判定：loop 子引擎路径 = `test_loop_agent_plugin.cpp:357`（`execute_plan` 无 provider 早退，D1 不改 ⇒ 保留）+ 两条 `meta_loop`（不改）；其余非 loop。把该清单写进 `.rddf/plans/…` 执行记录（验收报告引用）。

- [ ] **Step 2: 记 ABI 基线（D2 发布面变更预告）**

把 "基线 = `3e026343`；变更头 = `common/policy/execution_policy.h`（`ToolCallContext` additive 字段）；结论预判 = breaking（sizeof 变）" 写入 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`。

- [ ] **Step 3: 记 ctest 基线**

Run: `ctest --test-dir build-test -N | tail -3`
Expected: `Total Tests: 410`

---

### Task 2: AC-1 `loop/execute_plan` 错误码透传

**Files:**
- Modify: `pdk/loop_agent/src/pdk_entry.cpp:540-565`
- Test: `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp`（本任务先建最小夹具）

- [ ] **Step 1: Write the failing test**

在 `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp` 写夹具（照 `test_meta_loop_bridge.cpp` 的 `find_loop_agent_so()` + `PluginLoader::load_so`）：

```cpp
#include "catch_amalgamated.hpp"
#include <agenticdsl/plugin/plugin_loader.h>
#include "common/policy/execution_policy.h"
#include "common/tools/registry.h"
#include "core/engine.h"
// ... ensure_plugin_path_env() 同 test_meta_loop_bridge.cpp:71-81

TEST_CASE("AC-1: loop/execute_plan propagates child ToolNotRegistered (not Unknown)",
          "[subengine][v2][error-code]") {
  ensure_plugin_path_env();
  hydraforge::PluginLoader loader;
  agenticdsl::ToolRegistry registry;
  REQUIRE(loader.load_so(find_loop_agent_so(), registry));
  // 子引擎注册表无 foo/not_registered（且不传 provider 时 plan 仍可跑到 tool_call：
  // 用 loop/set_parent_provider 传 MockLLMProvider*，或本 plan 无 llm_call 节点）
  const std::string plan = R"(### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/t"]}
  - {id: t, type: tool_call, tool: "foo/not_registered", arguments: {}, output_keys: [r]}
# --- END AgenticDSL ---
```)";
  auto out = registry.call_tool("loop/execute_plan",
      std::unordered_map<std::string, std::string>{{"plan", plan}});
  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", true) == false);
  REQUIRE(out.value("error_code", std::string()) == "ToolNotRegistered");
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_subengine_error_code_e2e -j4 && ctest --test-dir build-test -R test_subengine_error_code_e2e --output-on-failure`
Expected: FAIL（`error_code` 实际为 `"Unknown"`）

- [ ] **Step 3: Write minimal implementation**

`pdk/loop_agent/src/pdk_entry.cpp`（`apply_loop_subengine_contract` 附近）加 helper 并在 `run_execute_plan` 调用：

```cpp
static std::string child_result_error_code(const ::agenticdsl::ExecutionResult& r) {
    if (r.error_code.has_value())
        return ::agenticdsl::detail::error_code_to_string(*r.error_code);
    return "Unknown";
}
// run_execute_plan（:552-554）改成：
output["error_code"] = result.success
    ? nlohmann::json(nullptr)
    : nlohmann::json(child_result_error_code(result));
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build build-test --target test_subengine_error_code_e2e test_LoopAgent -j4 2>/dev/null || cmake --build build-test -j4`
然后：`cmake --build build-test --target test_subengine_error_code_e2e -j4 && ctest --test-dir build-test -R test_subengine_error_code_e2e --output-on-failure`
Expected: PASS

- [ ] **Step 5: Defer commit**

按仓库约定，execute 阶段不逐任务 commit；所有变更在 archive 阶段统一提交。

---

### Task 3: AC-1 `loop/run` 错误码透传

**Files:**
- Modify: `pdk/loop_agent/src/pdk_entry.cpp:1240-1244`
- Test: `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp`

- [ ] **Step 1: Write the failing test**

用临时 `HYDRAFORGE_LOOP_DIR`（照 `test_meta_loop_bridge.cpp` 的 `TempLoopDir`）放一个最小 `custom_fail.agent.md`：图内 `tool_call` 调 `foo/not_registered`；用 `MockLLMProvider`（经 `loop/set_parent_provider` 传 `provider_ptr` 或 `ToolCallContext::llm_provider_resolver`）给 provider，然后：

```cpp
TEST_CASE("AC-1: loop/run propagates child error_code (not Unknown)",
          "[subengine][v2][error-code]") {
  // ... load plugin + MockLLMProvider + TempLoopDir(custom_fail.agent.md) ...
  auto out = registry.call_tool_with_context("loop/run",
      {{"loop_type", "custom_fail"}, {"prompt", "x"}}, ctx);
  REQUIRE(out.value("ok", true) == false);
  REQUIRE(out.value("error_code", std::string()) == "ToolNotRegistered");
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_subengine_error_code_e2e -j4 && ctest --test-dir build-test -R test_subengine_error_code_e2e --output-on-failure`
Expected: FAIL（`"Unknown"`）

- [ ] **Step 3: Write minimal implementation**

`pdk/loop_agent/src/pdk_entry.cpp:1243`：

```cpp
output["error_code"] = result.success
    ? nlohmann::json(nullptr)
    : nlohmann::json(child_result_error_code(result));
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build build-test --target test_subengine_error_code_e2e -j4 && ctest --test-dir build-test -R test_subengine_error_code_e2e --output-on-failure`
Expected: PASS

- [ ] **Step 5: Defer commit**

不逐任务 commit。

---

### Task 4: AC-1 harness 三层 E2E（PermissionDenied / ToolNotRegistered / nullopt→Unknown）

**Files:**
- Test: `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp`

- [ ] **Step 1: Write the failing test**

用 `transfer`：`execute_tool_calls(registry, {ToolCall{"tc-1","loop/execute_plan",R"({"plan":"..."})"}}, "sess", bus)` + `std::make_shared<agenticdsl::InMemoryBus>()`，断言四处：

```cpp
TEST_CASE("AC-1: harness three-point E2E for subengine error codes",
          "[subengine][v2][error-code][e2e]") {
  // permission_denied 场景：子引擎图调「已注册需审批」工具（无 transport ⇒ no_transport）
  // ⇒ PermissionDenied；not_registered 场景：调 foo/not_registered ⇒ ToolNotRegistered
  // 1) loop 工具 JSON 顶层 error_code == 期望码
  // 2) outcome.result.meta["error_code"] == 期望码（ToolCoordinator 归一后）
  // 3) tool.execution.end 事件 args["error_code"] == 期望码
  // 4) tool.audit.completed 事件 args["error_code"] == 期望码
  //    且其 meta["error_code"] 同值（bus->wait_for_drain() 后从 bus 取事件清点）
  // 负向：child error_code==nullopt（图内 llm_call 失败/普通 throw，ErrorCode 无值）
  //       ⇒ loop JSON error_code == "Unknown" 保留
}
```

（事件读取参考 `tests/test_tool_execution_events.cpp` / `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 里的 `HarnessErrorLog` 订阅写法。）

- [ ] **Step 2: Run test to verify it fails**

Run: `ctest --test-dir build-test -R test_subengine_error_code_e2e --output-on-failure`
Expected: FAIL（PermissionDenied 场景当前为 `Unknown`）

- [ ] **Step 3: Write minimal implementation**

无需新生产代码（Task 2/3 已落）；若 PermissionDenied 场景未产出该码，按 `node_executor.cpp` 子引擎拒绝分支（`deny_tool_call` → `ToolCallDeniedError` → `execution_session.cpp:358`）核对路径，不得新造判定。

- [ ] **Step 4: Run test to verify it passes**

Run: `ctest --test-dir build-test -R test_subengine_error_code_e2e --output-on-failure`
Expected: PASS

- [ ] **Step 5: Defer commit**

不逐任务 commit。

---

### Task 5: AC-3 父侧可读 audit sink 通道（D2）

**Files:**
- Modify: `src/common/policy/execution_policy.h`（`ToolCallContext` 追加字段）
- Modify: `pdk/loop_agent/src/pdk_entry.cpp`（`LoopScopeBinding` + `apply_loop_subengine_contract` + 3 装配点）

- [ ] **Step 1: Write the failing test**

`examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp`：

```cpp
TEST_CASE("AC-3: real loop/execute_plan exposes audit records to the parent sink",
          "[subengine][v4][audit]") {
  auto sink = std::make_shared<agenticdsl::InMemoryAuditSink>();
  agenticdsl::ToolCallContext ctx;
  ctx.caller_layer = "workflow";
  ctx.subengine_audit_sink = sink;
  // 子引擎图调 foo/not_registered
  auto out = registry.call_tool_with_context("loop/execute_plan",
      {{"plan", plan_not_registered}}, ctx);
  REQUIRE(out.value("ok", true) == false);
  auto recs = sink->records();
  REQUIRE(recs.size() >= 1);
  CHECK(recs.back().caller_source == "loop/execute_plan:execute_plan");
  CHECK(recs.back().tool == "foo/not_registered");
  CHECK(!recs.back().policy_result.empty());
  CHECK(!recs.back().trace_id.empty());
  CHECK(!recs.back().tool_call_id.empty());
  CHECK(out.dump().find("policy_result") == std::string::npos);  // 审计明细不进模型可见 JSON
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_subengine_error_code_e2e -j4`
Expected: 编译失败（`ToolCallContext` 无 `subengine_audit_sink`）

- [ ] **Step 3: Write minimal implementation**

`src/common/policy/execution_policy.h`（命名空间内 `ToolCallContext` 定义之前）：`class IAuditSink;`；`ToolCallContext` 末尾追加：

```cpp
 // ===== ADR-0097 V4 additive: 子引擎审计 sink（调用方持有 / 按 invocation 隔离）=====
 /// 非空 ⇒ loop 子引擎必须用它作审计 sink（父侧可读 records）；空 ⇒ 每次调用新建。
 std::shared_ptr<IAuditSink> subengine_audit_sink;
```

`pdk/loop_agent/src/pdk_entry.cpp`：

```cpp
struct LoopScopeBinding {
    ::agenticdsl::LlmProviderResolver resolver{};
    std::stop_token token{};
    bool scope_hit = false;
    std::shared_ptr<::agenticdsl::IAuditSink> audit_sink{};   // ADR-0097 V4：父侧提供
};
// binding_from_tool_context: b.audit_sink = ctx.subengine_audit_sink;
static bool apply_loop_subengine_contract(::agenticdsl::DSLEngine& child,
                                          const std::string& parent_tool,
                                          const std::string& subengine_kind,
                                          const LoopScopeBinding& binding) {
    ...
    contract.audit_sink = binding.audit_sink
        ? binding.audit_sink
        : std::make_shared<::agenticdsl::InMemoryAuditSink>();
    ...
}
```

三处调用点（`:526` / `:721` / `:1130`）补 `binding` 实参；`#include "common/policy/subengine_contract.h"` 已在（确认 include）。

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build build-test -j4 && ctest --test-dir build-test -R "test_subengine_error_code_e2e|test_subengine_policy_matrix|test_subengine_security_defaults" --output-on-failure`
Expected: PASS

- [ ] **Step 5: Defer commit**

不逐任务 commit。

---

### Task 6: AC-3 真实 loop/run 路径 + FailingSink fail-closed

**Files:**
- Test: `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp`

- [ ] **Step 1: Write the failing tests**

```cpp
class FailingAuditSink : public agenticdsl::IAuditSink {
 public:
  int attempts = 0;
  bool record(const agenticdsl::SubEngineAuditRecord&) override { ++attempts; return false; }
};

TEST_CASE("AC-3: real loop/run audit readable by parent; FailingSink fails closed",
          "[subengine][v4][audit]") {
  // ① loop/run 经 call_tool_with_context + ctx.subengine_audit_sink=InMemoryAuditSink
  //    ⇒ recs 非空、5 字段齐备（caller_source == "loop/run:run"）、返回 JSON 无审计明细
  // ② ctx.subengine_audit_sink = make_shared<FailingAuditSink>()
  //    ⇒ 子引擎内需审批/危险调用不执行（工具调用计数 0），error_code == PermissionDenied，
  //       sink.attempts >= 1
  // ③ loop/execute_plan 同上（至少 ①）
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `ctest --test-dir build-test -R test_subengine_error_code_e2e --output-on-failure`
Expected: FAIL（FailingSink 未被使用 / recs 空，取决于 Task 5 完成度）

- [ ] **Step 3: Write minimal implementation**

按失败点补：若 `run_execute_plan` / `loop/run` 未把 binding 传给 `apply_loop_subengine_contract`，补齐；不得在生产代码里为测试拼 FailingSink 逻辑。

- [ ] **Step 4: Run test to verify it passes**

Run: `ctest --test-dir build-test -R test_subengine_error_code_e2e --output-on-failure`
Expected: PASS

- [ ] **Step 5: Defer commit**

不逐任务 commit。

---

### Task 7: AC-2 真实父子引擎嵌套链

**Files:**
- Test: `tests/test_subengine_policy_matrix.cpp`（新 SECTION，追加到 T16/T17/T18/T19 的 `TEST_CASE` 或新 `TEST_CASE`）

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("ADR-0097 V2/V3 closure: real parent-child DSLEngine nested denial",
          "[adr-0097][subengine][matrix][v3][nested]") {
  // parent: DSLEngine::from_markdown(parent_graph)  — tool_call probe/child (Execute, 需审批)
  //   parent registry 注册 probe/child（lambda 内建 child engine）
  // parent 契约: inherit_parent_policy + 共享 policy + 共享 transport callback + 共享 sink
  // child: from_markdown(child_graph) — tool_call sub/tool (Execute, 需审批)
  // child 契约: inherit_parent_policy + 同 policy/transport + 同 sink
  //   origin: {parent_tool:"loop/run", subengine_kind:"nested-child", run_scope_id:"trace-nested"}
  //   parent origin: {parent_tool:"loop/probe", subengine_kind:"parent", ...}
  // 断言:
  //   - 父 run 失败且 sub/tool 调用计数 == 0
  //   - asks == 1（同链只问一次）
  //   - sink records 至少 1 条，caller_source 含 "nested-child"（逐层可辨）
}
```

假设：`DSLEngine::from_markdown` + `register_tool_function` + `apply_subengine_contract` 均为现有 API（`tests/test_subengine_security_defaults.cpp:95-123` 同款）。

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_subengine_policy_matrix -j4 && ctest --test-dir build-test -R test_subengine_policy_matrix --output-on-failure`
Expected: FAIL（嵌套场景当前未覆盖/不成立；依断言点看失败信息）

- [ ] **Step 3: Write minimal implementation**

若失败源于 `NodeExecutor` 子引擎嵌套时 `subengine_ctx_` 未透传给子引擎（`execution_session` / `DSLEngine` 构造链），在 `from_markdown`/`DSLEngine` 装配点补透传（只加不改）；否则调整测试构造直到真实链成立（不得把断言降级成单 NodeExecutor + origin 标签）。

- [ ] **Step 4: Run test to verify it passes**

Run: `ctest --test-dir build-test -R test_subengine_policy_matrix --output-on-failure`
Expected: PASS

- [ ] **Step 5: Defer commit**

不逐任务 commit。

---

### Task 8: AC-2 确定性并发（barrier + 短 timeout + 原子去重）

**Files:**
- Modify: `src/modules/executor/node_executor.h` / `node_executor.cpp`（memo 三态 + cv）
- Test: `tests/test_subengine_policy_matrix.cpp`

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("ADR-0097 V3 closure: parallel same tool_call_id asks once (deterministic barrier)",
          "[adr-0097][subengine][matrix][v3][concurrent]") {
  // 单 NodeExecutor + 单 ctx（inherit_parent_policy + has_policy + has_transport）+ sink
  // std::barrier sync{2}; 两线程同时进 dispatch_to_tool_for_test(name, "/main/same", {})
  // callback 计数 asks，ApprovalHandler timeout 200ms；steady_clock 起止 < 5s
  // 断言: asks == 1; sink->snapshot().size() == 1; 耗时 < 5s; 两线程均返回/抛出且已 join
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_subengine_policy_matrix -j4 && ctest --test-dir build-test -R test_subengine_policy_matrix --output-on-failure`
Expected: FAIL（TOCTOU ⇒ `asks == 2`）

- [ ] **Step 3: Write minimal implementation**

`node_executor.h`：memo 条目加 `bool in_flight = false; bool audit_in_flight = false; bool audit_done = false;` + `std::condition_variable subengine_memo_cv_;`
`node_executor.cpp` `dispatch_to_tool`（:833-846）：持锁判定 `decided` → 直接走；`in_flight` → `cv.wait_for(lock, timeout, decided)` 后按结论；否则置 `in_flight=true`，锁外调审批，结束时持锁写 `decided/denied/reason` + `notify_all`。
`audit_tool_call`（:1024-1044）：同上 `audit_done` / `audit_in_flight`。

- [ ] **Step 4: Run test to verify it passes**

Run: `ctest --test-dir build-test -R test_subengine_policy_matrix --output-on-failure`
Expected: PASS

- [ ] **Step 5: Defer commit**

不逐任务 commit。

---

### Task 9: AC-4 D8 判别力实验 + 全量验证 + 报告

**Files:**
- Create: `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-verify.md`
- Create: `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`（收口 Task 1 的预判为实测）

- [ ] **Step 1: 突变 ①（移除 seam ⇒ 默认安全用例 FAIL）**

临时改 `pdk_entry.cpp` 让 `apply_loop_subengine_contract` 直接 `return true`（不注入）→ 重建 → `ctest --test-dir build-test -R "test_subengine_security_defaults|test_subengine_error_code_e2e" --output-on-failure` → 记输出 → 恢复。
Expected: FAIL（至少一条 AC-3/默认安全用例红）；恢复后 `git diff -- pdk/loop_agent/src/pdk_entry.cpp` 与改前一致。

- [ ] **Step 2: 突变 ②（折叠 PermissionDenied ⇒ AC-1 FAIL）**

临时在 `child_result_error_code` 里把 `PermissionDenied` 返回成 `"ToolNotRegistered"` → 重建 → `ctest -R test_subengine_error_code_e2e` → 记输出 → 恢复。
Expected: FAIL（AC-1 断言红）。

- [ ] **Step 3: 突变 ③（审计写失败放行 ⇒ AC-3 FAIL）**

临时让 `NodeExecutor::audit_tool_call` 在 `record()` 返回 false 时仍 `return true` → 重建 → `ctest -R "test_subengine_security_defaults|test_subengine_error_code_e2e"` → 记输出 → 恢复。
Expected: FAIL（FailingSink 用例红）。

- [ ] **Step 4: 全量验证**

Run: `cmake --build build-test -j4 && ctest --test-dir build-test -LE must_realllm -j4`
Expected: 全绿，总数 ≥ 410/396 基线不减少。
Run: `bash tests/test_sync_pdk_contract.sh`
Expected: 4/4 PASS。
Run: `cmake --build build-test --target LoopAgent -j4`（或全量构建）确认 plugin 重编。
Run: `git diff --stat`（恢复后确认只剩本轮实现改动）

- [ ] **Step 5: 落报告 + Defer commit**

把三次突变命令/输出、ctest 结果、迁移清单、ABI 结论写入 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-verify.md`；`.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md` 填实测结论（`breaking`）。AC-5（architect 回填）只登记待办，不自己改 ADR。
