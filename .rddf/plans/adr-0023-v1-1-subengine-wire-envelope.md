# adr-0023-v1-1-subengine-wire-envelope Implementation Plan

> **For agentic workers:** Implement this plan task-by-task, following the TDD 5-step structure below. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 修复 ADR-0023 v1.1 V1 ③ 段子引擎内部工具失败 wire code 丢码：为 `ExecutionResult` 补 `wire_error_code` 载体并贯通 handle_tool_errors / ExecutionSession / topo_scheduler / pdk_entry / emit_failed / fork，使 A′ 6 行矩阵（5 码 wire + 1 码预算回归）在 tool message / end / audit 三投影上原文无损。

**Architecture:** 方案 A′（无 seam 真桥接单 run 端到端矩阵）+ 决议 (b) wire-only。只加 wire 字符串载体（两处 `ExecutionResult` 末尾追加 `optional<string> wire_error_code=nullopt`）；`ExecutionSession` 捕获新 typed 异常时**只写 wire 不写 typed**（`is_retryable()` 语义不变，R2）；`child_result_error_code` 优先级 wire→typed→Unknown；fork/emit_failed 一并闭合；不新增 `ErrorCode` 枚举值、不加测试 seam、不改 ADR 正文。ABI breaking（sizeof 变）⇒ clean 全量重编 + ABI 判定文档。

**Tech Stack:** C++20, CMake/Ninja, Catch2 v3 (`Catch2::Catch2WithMain`), nlohmann::json, 项目内 DSLEngine/TopoScheduler/ExecutionSession/NodeExecutor/pdk_entry/ToolCoordinator。

---

## File Structure

### Production Code

| File | Responsibility |
|---|---|
| `src/core/types/execution_result.h` | 末尾追加 `std::optional<std::string> wire_error_code = std::nullopt;`（默认值，保持既有成员顺序） |
| `src/modules/scheduler/execution_session.h` | 同上（同名结构） |
| `src/modules/executor/node_executor.h` | 新增携带 wire 的 typed 异常（`std::runtime_error` 派生）；为测试提供 `handle_tool_errors` 的窄访问口（显式声明，不用 `#define private public`） |
| `src/modules/executor/node_executor.cpp` | `handle_tool_errors` 读 wire（meta 胜 typed，typed fallback，控制流码 `string_to_error_code(wire)`，Retry/Abort/Skip 文案/行为逐字保留）；default 分支抛新 typed 异常；`emit_failed` 写 `tr.meta["error_code"]=wire` 防覆写；stream(`:496`) / 非 stream(`:562`) 两调用点复用 |
| `src/modules/scheduler/execution_session.cpp` | catch 顺序：`ToolCallDeniedError` 先判；新 typed 异常次之 ⇒ **只写 `wire_error_code`，不写 typed `error_code`**；不嗅探 message |
| `src/modules/scheduler/topo_scheduler.cpp` | `:288-290` 显式拷贝 `r.wire_error_code = session_result.wire_error_code;`；`:279-284` terminated 分支 `wire_error_code=nullopt`；`:534-537` fork 分支保留 wire（抛/转 typed 异常并在入口转为失败 `ExecutionResult`）；其它出口（`:743-746,753-756,777-778`）nullopt |
| `pdk/loop_agent/src/pdk_entry.cpp` | `child_result_error_code` 优先级 wire(has_value&&非空)→typed(`error_code_to_string`)→`"Unknown"`；`:863-869` inline 改走同一 helper；三入口真值表（run_execute_plan / run_meta_loop / loop/run）按 P0-9；三处 catch 保持 `"Unknown"` |

### Tests / Docs

| File | Responsibility |
|---|---|
| `tests/test_subengine_wire_envelope.cpp` | A′ 矩阵 + 辅助行 + emit_failed + fork + 流路径 + typed fallback（tag `[subengine][wire-envelope][e2e]`） |
| `tests/test_tool_result.cpp` | AC-12：表驱动 +4 行（仅追加） |
| `tests/CMakeLists.txt` | 仅在需要 dlopen `libLoopAgent.so` 时加 `-Wl,--export-dynamic` + `add_dependencies(<test> LoopAgent)`（参考 `:326`/`test_loop_parent_policy_propagation`） |
| `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-abi.md` | ABI breaking 判定文档（体例照 `loop-subengine-policy-audit-v2-v4-closure-abi.md`） |
| `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-verify.md` | 验收报告（AC-1..19 逐条证据、消融 5/5 红记录、R1/R2 残余列名、「不得写全链无损」） |

---

## 任务前置（硬约束）

- `<change-base>` = 本提交之后的 main `HEAD`（P0 重入时已记录为 `46df1edc` 的后续基线；**以实际 `git rev-parse HEAD` 为准**）。AC-1/AC-10 的 `git diff <change-base>..HEAD` 一律**文件级 pathspec**，禁 `:90-94`。
- clean 全量重编后再跑测试（ABI breaking）。构建命令：`cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"`。
- 默认门禁：`ctest --test-dir build-test -LE must_realllm -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --output-on-failure`。
- 不改 `src/core/types/tool_result.h` 的 `enum class ErrorCode`（19→19，不含 `ProviderNotConfigured`）；不改 `docs/adr/**`、`examples/`。

### Task 1: wire 载体 + topo_scheduler 显式拷贝 + ABI 文档骨架

**Files:**
- Modify: `src/core/types/execution_result.h`
- Modify: `src/modules/scheduler/execution_session.h`
- Modify: `src/modules/scheduler/topo_scheduler.cpp:279-291,534-537,743-746,753-756,777-778`
- Create: `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-abi.md`

- [ ] **Step 1: Write the failing test**

在 `tests/test_subengine_wire_envelope.cpp` 先写最小可编译骨架（仅 1 个用例）：构造自建 `DSLEngine` + 注册探针工具返回 `{"ok":false,"meta":{"error_code":"InvalidParams"}}`（经子引擎 registry 的 tool_call 路径触发失败信封），执行后断言 `result.wire_error_code.has_value() && *result.wire_error_code == "InvalidParams"` 且 `result.error_code.has_value() == false`。标签 `[subengine][wire-envelope][e2e]`。

```cpp
#include <catch2/catch_test_macros.hpp>
#include "agenticdsl/core/engine.h"
// TODO(body): include the minimal headers needed for a probe tool returning ToolResult::fail with meta.error_code
TEST_CASE("wire_error_code carries subengine meta.error_code (probe)", "[subengine][wire-envelope][e2e]") {
  // build DSLEngine from minimal markdown with one tool_call node to probe tool
  // probe tool returns ok=false, meta.error_code="InvalidParams", error_code typed nullopt/Unknown
  auto r = engine.run(ctx);
  REQUIRE_FALSE(r.success);
  REQUIRE(r.wire_error_code.has_value());
  CHECK(*r.wire_error_code == "InvalidParams");
  CHECK_FALSE(r.error_code.has_value()); // wire-only (b)
}
```

（实现时把 TODO 换成真实可编译代码；禁止 `SKIP`。）

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_subengine_wire_envelope && ctest --test-dir build-test -R test_subengine_wire_envelope --output-on-failure`
Expected: 编译失败（`wire_error_code` 成员不存在）或断言失败（字段未传播）。

- [ ] **Step 3: Write minimal implementation**

在两处 `ExecutionResult` **末尾**追加：
```cpp
std::optional<std::string> wire_error_code = std::nullopt; // ADR-0023 v1.1 V1: wire 串载体（append-only）
```
`topo_scheduler.cpp`：`:288-290` 在 `r.error_code = ...` 同处显式 `r.wire_error_code = session_result.wire_error_code;`；`:279-284` terminated 分支保持 `wire_error_code=nullopt`（已由默认值保证，但加注释）；其它出口保持 nullopt。`execution_session.h` 同样追加字段。

- [ ] **Step 4: Run test to verify it passes (或定位下一阻塞点)**

Run: `cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_subengine_wire_envelope && ctest --test-dir build-test -R test_subengine_wire_envelope --output-on-failure`
Expected: PASS（若仍 FAIL，记录是「载体有了但 handle_tool_errors 未抛 wire 异常」——进入 Task 2）。

- [ ] **Step 5: Defer commit**

按仓库约定，execute 阶段不逐任务 commit；archive 阶段统一提交。记录 ABI 文档骨架（`wire_error_code` 追加、`sizeof` 变、源码兼容、需 clean 全量重编）。

### Task 2: handle_tool_errors 读 wire + typed 异常 + ExecutionSession 只写 wire

**Files:**
- Modify: `src/modules/executor/node_executor.h`
- Modify: `src/modules/executor/node_executor.cpp`
- Modify: `src/modules/scheduler/execution_session.cpp`

- [ ] **Step 1: Write the failing test**

扩展 Task 1 的测试：① meta 与 typed 冲突时 meta 胜；② meta 缺 typed 在 ⇒ 取 typed；③ `meta.error_code="ProviderNotConfigured"`（扩展码，typed Unknown/null）⇒ 结果 wire 为 `"ProviderNotConfigured"`；④ `error_code.has_value()==false`。覆盖 Retry/Abort/Skip 行为不变的断言（可复用既有用例名/模式，不改既有断言）。

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_subengine_wire_envelope && ctest --test-dir build-test -R test_subengine_wire_envelope --output-on-failure`
Expected: FAIL（handle_tool_errors 仍只读 typed/抛裸 runtime_error）。

- [ ] **Step 3: Write minimal implementation**

- `node_executor.h`：新增 `class ToolFailureWithWireError : public std::runtime_error { public: explicit ToolFailureWithWireError(std::string msg, std::string wire); const std::string& wire_error_code() const; private: std::string wire_; };`；为窄测试访问提供显式 friend/静态包装（**不** `#define private public`）。
- `node_executor.cpp:handle_tool_errors`：取 wire = `result.meta.value("error_code","")`；若空则回落 typed `error_code_to_string`（当 has_value）；控制流 `Retry/Abort/Skip` 仍按 `string_to_error_code(wire_or_typed)` 特判并**保留原文案/行为**；default 分支抛 `ToolFailureWithWireError(message, wire_or_typed_or_Unknown)`。
- `execution_session.cpp` catch 顺序：`ToolCallDeniedError` 先判（保持）→ `ToolFailureWithWireError` 次之（**只写 `result.wire_error_code = e.wire_error_code();`，不写 typed**）→ 其它 `std::exception` 保持现状（不伪造 wire）。

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_subengine_wire_envelope && ctest --test-dir build-test -R test_subengine_wire_envelope --output-on-failure`
Expected: PASS。

- [ ] **Step 5: Defer commit**

### Task 3: pdk_entry 三入口真值表 + typed fallback

**Files:**
- Modify: `pdk/loop_agent/src/pdk_entry.cpp` (`:194-199,657,863-869,1367,664-666,889-891,1401-1407`)

- [ ] **Step 1: Write the failing test**

新增用例：顶层 `execute_tool_calls → loop/execute_plan`，plan 内单个 `foo/not_registered` 节点（无外层再嵌套）⇒ 外层可观测投影 `error_code == "ToolNotRegistered"`（S7-a，pre-fix 预期绿/typed fallback）；另一个用例：wire 非空时优先 wire（与 typed 不同值）——可用子引擎探针构造。

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_subengine_wire_envelope && ctest --test-dir build-test -R test_subengine_wire_envelope --output-on-failure`
Expected: wire 优先级用例 FAIL（当前只读 typed）。

- [ ] **Step 3: Write minimal implementation**

`child_result_error_code` 改为：`if (r.wire_error_code && !r.wire_error_code->empty()) return *r.wire_error_code; if (r.error_code) return error_code_to_string(*r.error_code); return "Unknown";`。`:863-869` inline 改调同一 helper（禁止两处分叉）。`run_execute_plan`/`run_meta_loop`/`loop/run` 按 P0-9 真值表：`run_meta_loop` 保留 `terminated => BudgetExhausted` 优先；`loop/run` 保留 `error = result.success ? "" : message`；三处 catch 仍 `"Unknown"`。

- [ ] **Step 4: Run test to verify it passes**

Run: 同上，Expected: PASS。

- [ ] **Step 5: Defer commit**

### Task 4: fork 分支保留 wire

**Files:**
- Modify: `src/modules/scheduler/topo_scheduler.cpp`（`execute_single_branch` `:534-537` + 入口处理）

- [ ] **Step 1: Write the failing test**

构造含 fork 的最小 DSL，fork 分支内工具失败（可复用探针/未注册工具）⇒ 断言 `ExecutionResult.wire_error_code == <code>`（AC-16）。先记录既有 fork 测试名，确保不改断言。

- [ ] **Step 2: Run test to verify it fails**

Run: build + `ctest --test-dir build-test -R test_subengine_wire_envelope --output-on-failure`
Expected: FAIL（当前抛裸 runtime_error 丢码 → 最终 Unknown）。

- [ ] **Step 3: Write minimal implementation**

`execute_single_branch` 在 `!session_result.success` 时不再抛裸 `runtime_error` 丢码；改为抛携带 wire 的 typed 异常（复用 Task 2 类型）或返回携带 wire 的失败路径；`TopoScheduler` 入口捕获并转 `ExecutionResult{success=false, message=..., wire_error_code=...}`。若与既有 fork 断言冲突 ⇒ 停下回 architect（不得静默改）。

- [ ] **Step 4: Run test to verify it passes**

Run: build + `ctest --test-dir build-test -R "test_subengine_wire_envelope|fork" --output-on-failure`
Expected: PASS；既有 fork 用例仍绿。

- [ ] **Step 5: Defer commit**

### Task 5: emit_failed meta 覆写（防御性加固）

**Files:**
- Modify: `src/modules/executor/node_executor.cpp` (`:1191-1200`)

- [ ] **Step 1: Write the failing test**

注入 bus 的 `DSLEngine`，触发扩展码失败 ⇒ 断言 `execution.failed` 事件 `payload.meta.value("error_code") == "VendorProprietaryCode"`（非 `"Unknown"`）；`Retry/Abort/Skip` 文案/行为回归不断（AC-15, S5）。

- [ ] **Step 2: Run test to verify it fails**

Run: build + `ctest --test-dir build-test -R test_subengine_wire_envelope --output-on-failure`
Expected: FAIL（当前 `ToolResult::error` 会把 meta 覆写为枚举串）。

- [ ] **Step 3: Write minimal implementation**

```cpp
auto tr = ToolResult::error(ctrl_code, err_msg, extras);
tr.meta["error_code"] = wire; // 防 tool_result.h:382 以枚举字符串覆写传入的 meta
emit_failed(..., tr);
```
`wire` 取自 meta 优先（与 handle_tool_errors 同口径）。

- [ ] **Step 4: Run test to verify it passes**

Run: 同上，Expected: PASS。

- [ ] **Step 5: Defer commit**

### Task 6: A′ 矩阵补齐（S1-S7 / AC-5,6,7,13,17,18）+ 门禁级回归

**Files:**
- Modify: `tests/test_subengine_wire_envelope.cpp`
- Modify: `tests/CMakeLists.txt`（仅当 dlopen LoopAgent：加 `-Wl,--export-dynamic` + `add_dependencies`；file(GLOB 已自动发现 .cpp，但需 reconfigure）
- Modify: `tests/test_tool_result.cpp`（AC-12 +4 行，仅追加）

- [ ] **Step 1: Write the failing test**

按 S1-S7 把矩阵补齐：
- S1：5 码 wire（InvalidParams / Cancelled 计数 resolver / ProviderNotConfigured / ToolNotRegistered 嵌套 / PermissionDenied 嵌套）× backend+no-backend；每行断言桥接产出端 `outcomes[i].result.meta["error_code"]` + 三投影端等值；`INFO+REQUIRE`；`wait_for_drain()`；index 断言；子引擎确已运行证据。
- S2：`loop/run` + `HYDRAFORGE_LOOP_DIR` 模板 `react.agent.md` 含 `/__meta__ execution_budget.max_nodes: 0`（`max_nodes`，非 terminated_by_budget）；注明非 wire 判别力。
- S3：ok=true 负向行（end `payload.data.ok==true` 且无 error_code；message 无 meta.error_code；backend audit `error_code==""`；no-backend audit 计数 0）。
- S4/S7-a/S7-b：扩展码自建 DSLEngine 载体 + 父侧探针三投影；S7-a 顶层 typed fallback（pre-fix 绿）；S7-b 嵌套 wire（pre-fix 红）；两者 fixture 不共用。
- 流路径两调用点（stream `:496` / 非 stream `:562`）各 ≥1 行。
- AC-12：`tests/test_tool_result.cpp` 表驱动 +4 行（V3 优先级 2>3、3>4；V5 去 `ok` 的 `{"success": false}` 与 `{"error": "..."}`）——仅追加。

- [ ] **Step 2: Run test to verify it fails (消融证据)**

对 5 行 wire 用例（不引用 `wire_error_code` 字段的断言形态）在**修复前基线**做消融记录：至少保存失败输出片段（5/5 红，含 `ProviderNotConfigured` 与 `InvalidParams`）。若已在当前分支实现，则用“保留头字段、仅回退实现逻辑”方式或记录 pre-fix 证据来源（裁决 §2.1 scratch）并在报告写明方法；**不得伪造**。

Run: `cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_subengine_wire_envelope && ctest --test-dir build-test -R test_subengine_wire_envelope --output-on-failure`
Expected: 新增行按当前实现状态给出 FAIL/PASS；最终目标全 PASS。

- [ ] **Step 3: Write minimal implementation/fixes**

补齐任何遗漏的传播/断言支撑代码（仅限 P0-1..12 范围）；确保 CMake 目标可见（必要时 reconfigure）。

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ctest --test-dir build-test -R "test_subengine_wire_envelope|test_tool_result" --output-on-failure`
Expected: PASS。

- [ ] **Step 5: Defer commit**

### Task 7: clean 全量重编 + 全部门禁 + ABI/验收报告

**Files:**
- Create: `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-abi.md`
- Create: `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-verify.md`
- Modify: （无代码变更；仅报告）

- [ ] **Step 1: Write the failing test**

无新测试代码；本任务的“红”是门禁/证据缺口清单：AC-1/9/10/11/19 尚未有报告证据。

- [ ] **Step 2: Run test to verify it fails (证据缺口)**

Run: `git status --porcelain` 并确认 ABI/verify 报告不存在。
Expected: 报告缺失。

- [ ] **Step 3: Write minimal implementation**

- clean 全量重编（删除/重建 build-test 或全量重配重编；记录命令）。
- 跑默认门禁：`ctest --test-dir build-test -LE must_realllm -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --output-on-failure`。
- 产出 ABI 文档（breaking / sizeof 变 / 源码兼容 / clean rebuild 命令 / 受影响目标）与验收报告（AC-1..19 逐条证据；S1-S7 结论；消融证据；R1=`to_tool_result` / R2=`is_retryable` 残余；明确“不写‘全链无损’”；V1 保持 `[ ]`）。

- [ ] **Step 4: Run test to verify it passes**

Run: 上述 ctest 命令。
Expected: rc=0；点名用例全绿。

- [ ] **Step 5: Defer commit**

按仓库约定，execute 阶段不逐任务 commit；archive 阶段统一提交。准备提交说明时列 `<change-base>`（`git rev-parse HEAD` 当时值）与 AC 证据索引。
