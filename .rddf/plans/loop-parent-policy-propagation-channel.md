# loop-parent-policy-propagation-channel Implementation Plan

> **For agentic workers:** Implement this plan task-by-task, following the TDD 5-step structure below. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 按 ADR-0099 D1–D8 接通生产 `loop/*` 子引擎路径的父审批传播通道（显式注入 + 两轴独立 + 完整保真 transport）。

**Architecture:** `ToolCallContext` 追加一个 additive 聚合成员 `ParentApprovalPropagation`（策略轴 / transport 轴 / 两轴 provenance / depth / deadline / chain）；`DSLEngine` 维护 `policy_explicit_` 与 `has_explicit_approval_callback_` 两轴 provenance，仅显式注入时经 `SchedulerConfig` → `NodeExecutor` 填载荷；`pdk_entry.cpp::apply_loop_subengine_contract` 是三条 `loop/*` 路径共用的唯一映射点（深度检查 → 两轴真值表 → `validate_subengine_contract`）；默认路径（两轴都未显式注入）逐字节不变。

**Tech Stack:** C++20 · CMake · Catch2 (amalgamated) · nlohmann_json · 既有 `SubEngineContract` / `ApprovalHandler` / `InProcess` 审计 sink。

**Spec Source:** `openspec/changes/loop-parent-policy-propagation-channel/{proposal.md, design.md, tasks.md, specs/loop-subengine-policy-audit/spec.md}` · `docs/adr/adr-0099-loop-parent-policy-propagation-channel.md`

---

## File Structure

### Production Code

| File | Responsibility |
|---|---|
| `src/common/policy/execution_policy.h` | `struct ApprovalRequest;` 前向声明 + `ApprovalCallback` 别名 + `ParentApprovalPropagation` + `ToolCallContext::parent_approval`（D2） |
| `include/agenticdsl/policy/approval_types.h` | 复用 `execution_policy.h` 的 `ApprovalCallback` 别名（单一定义）；更新 `request_id` 过期注释（D6） |
| `src/common/policy/subengine_contract.h` | `SubEngineOrigin::depth`/`chain`（D5/D6）；`SubEngineContract::approval_deadline`（D7）；`SubEngineRuntimeContext` 传播载荷字段（D2） |
| `src/common/policy/approval_handler.cpp` | `request_id` 全路径 `generate_request_id("req")`；callback 抛异常捕获 ⇒ `denied_by_approval`（D6/D4） |
| `src/modules/scheduler/factory.h` | `SchedulerConfig::parent_approval`（宿主传播载荷） |
| `src/modules/scheduler/execution_session.h/.cpp` | `set_parent_approval` 透传（与 `set_subengine_context` 同形） |
| `src/modules/executor/node_executor.h/.cpp` | 填 `tool_ctx.parent_approval`；`caller_source` 完整链；`parent_approval_` 成员（D2/D6） |
| `src/core/engine.h/.cpp` | `policy_explicit_` 置位；`apply_subengine_contract(contract, out_reason=nullptr)`；子 `deadline`/`effective_timeout` 计算；运行时上下文传播字段；两处 run 填 `scheduler_cfg.parent_approval`（D1/D3/D7） |
| `pdk/loop_agent/src/pdk_entry.cpp` | `LoopScopeBinding` 收 `parent_approval` / `node_path` / `run_scope_id`；`apply_loop_subengine_contract` 深度检查 + 两轴真值表 + 创建期审计 + `out_reason`；三调用点按 `out_reason` 出 `PermissionDenied`+`reason`（D1/D4/D5/D6） |
| `.rddf/reviews/loop-parent-policy-propagation-channel-abi.md` | 发布面 / ABI 判定 + 独立仓编译探针（D2/D8） |

### Tests

| File | Responsibility |
|---|---|
| `tests/test_loop_parent_policy_propagation.cpp` | AC-A1..A7 新测试（真实需审批 `calculate` 子工具正反例、生产路径 E2E、2 级嵌套 + 深度三态、并发 barrier、归因四处一致 + 消融、默认不变负向） |
| `tests/test_subengine_security_defaults.cpp` | 既有默认断言保持绿（必要时补「默认不可传播」断言） |

---

### Task 1: 开工清单 — 基线实测、发布面 / ABI 探针与测试清单

**Files:**
- Modify: `docs/adr/adr-0099-loop-parent-policy-propagation-channel.md`（只读核对，不回填）
- Create: `.rddf/reviews/loop-parent-policy-propagation-channel-abi.md`

- [ ] **Step 1: 实测基线**

Run: `ctest --test-dir build-test -N | tail -2` 与 `ctest --test-dir build-test -N -LE must_realllm | tail -2`
Expected: 总数 413 / 有效 399；`grep -rn "make_test_auto_callback(true)" src/ pdk/ include/` = 0

- [ ] **Step 2: 独立仓编译探针（C′ 形态）**

Run: 确认 `scripts/sync-pdk.sh` / `tests/test_sync_pdk_contract.sh` 可跑，记录探针命令与结果
Expected: `execution_policy.h` 前向声明 + 别名可用；失败则把 `approval_types.h` 加入 `PDK_EXTRA_PUBLIC_HEADERS`

- [ ] **Step 3: 落 ABI 判定文件**

`.rddf/reviews/loop-parent-policy-propagation-channel-abi.md`：`ToolCallContext` additive 成员 ⇒ **ABI breaking（sizeof 变，源码兼容）**；`PDK_CONTRACT_DEPS` 17 头不变；探针结果登记

- [ ] **Step 4: 迁移 / 影响清单**

grep `call_count_this_session` / `request_id` 生成点 / `caller_source` 生成点 / 既有 `denied_by_approval` `no_transport` 断言

- [ ] **Step 5: Defer commit** — 按仓库约定 execute 阶段不改逐任务提交，归档阶段统一提交

### Task 2: D2 传播载体 — ToolCallContext additive 成员 + 发布头 alias（C′）

**Files:**
- Modify: `src/common/policy/execution_policy.h`
- Modify: `include/agenticdsl/policy/approval_types.h`

- [ ] **Step 1: Write the failing test**

在 `tests/test_loop_parent_policy_propagation.cpp` 加 `TEST_CASE("...")`：`ToolCallContext ctx; ctx.parent_approval.depth = 0; CHECK(ctx.parent_approval.policy == nullptr);` 等编译期存在性断言

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_loop_parent_policy_propagation`（先注册 CMake 目标）Expected: 编译失败（`parent_approval` 不存在）

- [ ] **Step 3: 实现**

`execution_policy.h`：`#include <chrono>`；`class IExecutionPolicy; struct ApprovalRequest;` 前向声明；`using ApprovalCallback = std::function<bool(const ApprovalRequest& req, int timeout_ms)>;`；`struct ParentApprovalPropagation { std::shared_ptr<IExecutionPolicy> policy; ApprovalCallback transport; bool policy_explicit=false; bool transport_explicit=false; int depth=0; std::optional<std::chrono::steady_clock::time_point> deadline; std::string chain; };`；`ToolCallContext` 加 `ParentApprovalPropagation parent_approval;`。`approval_types.h` 删除重复的 `using ApprovalCallback`（复用 execution_policy.h 的定义）

- [ ] **Step 4: Run test to verify it passes**

Run: 上述 build + `ctest --test-dir build-test -R test_loop_parent_policy_propagation --output-on-failure`
Expected: PASS

- [ ] **Step 5: Defer commit** — 同上

### Task 3: D3 两轴 provenance — DSLEngine 标志 + setter 组合规则

**Files:**
- Modify: `src/core/engine.h` / `src/core/engine.cpp`
- Modify: `src/modules/scheduler/factory.h` / `execution_session.{h,cpp}` / `node_executor.{h,cpp}`

- [ ] **Step 1: Write the failing test**

`TEST_CASE("D3 provenance")`：默认构造 `DSLEngine` → 传播载荷两标志 false；`set_execution_policy(Agent)` 后 `policy_explicit_ == true`；`set_approval_callback(cb)` 后 transport 标志 true；空 callback 重置

- [ ] **Step 2: Run test to verify it fails**

Run: build + ctest（断言 `policy_explicit_` 不存在 ⇒ 编译失败 / 运行失败）

- [ ] **Step 3: 实现**

`engine.h` 加 `bool policy_explicit_ = false;`（`has_explicit_approval_callback_` 即 transport 轴 provenance）；`set_execution_policy` 末尾 `policy_explicit_ = true;`；`run()` 与 `run_impl()` 在 `policy_explicit_ || has_explicit_approval_callback_` 时构造 `ParentApprovalPropagation`（`policy = policy_explicit_ ? policy_ : nullptr`、`transport = has_explicit_approval_callback_ ? explicit_approval_callback_ : {}`、两 flag、`depth=0`、`chain=""`、`transport_explicit` 时 `deadline = now + 300000ms`）填 `scheduler_cfg.parent_approval`。`SchedulerConfig` 加该字段；`ExecutionSession::set_parent_approval` 透传；`NodeExecutor::set_parent_approval` 持有

- [ ] **Step 4: Run test to verify it passes**

Run: ctest 上述测试 PASS + 既有 `test_execution_policy` 相关回归 PASS

- [ ] **Step 5: Defer commit**

### Task 4: D1 / D5 契约映射点 — apply_loop_subengine_contract 真值表 + 深度上限

**Files:**
- Modify: `pdk/loop_agent/src/pdk_entry.cpp`
- Modify: `src/core/engine.cpp`（`apply_subengine_contract` out_reason + 运行时上下文）
- Modify: `src/common/policy/subengine_contract.h`

- [ ] **Step 1: Write the failing test**

`TEST_CASE("D1 truth table")`：用 `LoopScopeBinding`-level 断言（或经 `loop/run` 工具 E2E）；`kMaxLoopSubengineDepth=4` 深度三态

- [ ] **Step 2: Run test to verify it fails**

Run: build + ctest ⇒ FAIL（尚未实现）

- [ ] **Step 3: 实现**

`subengine_contract.h`：`SubEngineOrigin` 加 `int depth = 0; std::string chain;`；`SubEngineContract` 加 `std::optional<std::chrono::steady_clock::time_point> approval_deadline;`；`SubEngineRuntimeContext` 加 `propagation_policy` / `propagation_transport` / `policy_explicit` / `transport_explicit` / `approval_deadline`。`engine.cpp::apply_subengine_contract(contract, out_reason=nullptr)` 传 reason；`pdk_entry.cpp`：`LoopScopeBinding` 加 `ParentApprovalPropagation parent_approval; std::string node_path; std::string run_scope_id;`，`binding_from_tool_context` 从 `ctx.parent_approval` / `ctx.target_path` / `ctx.trace_id` 复制；`apply_loop_subengine_contract(..., std::string* out_reason=nullptr)` 做深度检查（`new_depth > kMaxLoopSubengineDepth` ⇒ `max_nesting_depth` + 审计）→ 按 `propagation_requested` 写 `inherit_parent_policy` + 两轴（仅显式轴）→ `validate_subengine_contract`。三调用点按 `out_reason` 分支（`no_policy` / `max_nesting_depth` ⇒ `PermissionDenied` + `reason`）

- [ ] **Step 4: Run test to verify it passes**

Run: ctest 上述测试 PASS + 既有 `test_subengine_policy_matrix` / `test_subengine_security_defaults` PASS

- [ ] **Step 5: Defer commit**

### Task 5: D2 / D5 填充与嵌套复制 — NodeExecutor per-invocation ToolCallContext

**Files:**
- Modify: `src/modules/executor/node_executor.cpp`

- [ ] **Step 1: Write the failing test**

嵌套用例：子引擎 NodeExecutor 构造的 `ToolCallContext.parent_approval` 含 `depth` / `chain` / 两轴（父注入时）

- [ ] **Step 2: Run test to verify it fails**

- [ ] **Step 3: 实现**

`NodeExecutor::execute_tool_call` 构造 `tool_ctx` 后：若 `subengine_ctx_` 存在 ⇒ 填 `parent_approval`（来自 `subengine_ctx_->propagation_policy` / `propagation_transport` / 两 flag / `origin.depth` / `origin.chain` / `approval_deadline`）；否则填 `parent_approval_`（宿主载荷）；`binding_from_tool_context` 只读不写（已覆盖在 Task 4）

- [ ] **Step 4: Run test to verify it passes**

- [ ] **Step 5: Defer commit**

### Task 6: D4 归因与错误信封

**Files:**
- Modify: `src/modules/executor/node_executor.cpp` / `src/common/policy/approval_handler.cpp`

- [ ] **Step 1: Write the failing test**

归因矩阵：空 transport ⇒ `no_transport`；非空 callback false ⇒ `denied_by_approval`；callback 抛异常 ⇒ `denied_by_approval`（不崩溃）；`should_execute=false`（两轴均显式）⇒ `denied_by_policy`；`invoked==0`

- [ ] **Step 2: Run test to verify it fails**

- [ ] **Step 3: 实现**

`approval_handler.cpp::process_request` 的 `callback_(req, timeout)` 用 try/catch 包住 ⇒ 异常返回 `denied_by_approval`；既有三格优先级与 `reason_from_approval_outcome` 不动；`deny_tool_call` 归因路径核对 `denied_by_policy` 仅在 `approval_mode=inherit_parent_policy` + `has_policy` + `has_transport` 都成立时可用（现状 `reason_from_approval_outcome` 已支持）

- [ ] **Step 4: Run test to verify it passes**

- [ ] **Step 5: Defer commit**

### Task 7: D6 request_id 唯一化 + 审计复合键

**Files:**
- Modify: `src/common/policy/approval_handler.cpp`
- Modify: `src/modules/executor/node_executor.cpp`

- [ ] **Step 1: Write the failing test**

两组场景：同一非空 `session_id` + 相同 `call_count_this_session` 连续两次审批 `request_id` 不同；两个子引擎相同 `node_path` 的并行审批 `request_id` 不同

- [ ] **Step 2: Run test to verify it fails**

- [ ] **Step 3: 实现**

`request_id` 全路径 `generate_request_id("req")`（删 `session_id + "-" + call_count` 分支）；`audit_tool_call` 的 `caller_source`：非空 `origin.chain` 时用完整链，否则旧格式 `parent_tool:subengine_kind`；`trace_id` = `origin.run_scope_id`（空 ⇒ `unavailable`）；`tool_call_id` = `node_path`；`_compose` 不变

- [ ] **Step 4: Run test to verify it passes**

- [ ] **Step 5: Defer commit**

### Task 8: D7 协作式超时（deadline 沿链取较小者）

**Files:**
- Modify: `src/core/engine.cpp`（apply_subengine_contract 的 effective timeout + ctx deadline）
- Modify: `src/core/engine.cpp`（host deadline）

- [ ] **Step 1: Write the failing test**

回调收到 `timeout_ms == max(0, min(parent_remaining, child_limit))` 且沿嵌套链单调不增

- [ ] **Step 2: Run test to verify it fails**

- [ ] **Step 3: 实现**

`apply_subengine_contract`：`now = steady_clock::now()`；`layer = now + ms(contract.approval_timeout_ms)`；`deadline = contract.approval_deadline ? min(*contract.approval_deadline, layer) : layer`；`remaining = duration_cast<ms>(deadline - now).count()`；`effective_timeout = max(0, min(contract.approval_timeout_ms, remaining))`；`ApprovalHandler(effective_policy, contract.transport, effective_timeout)`；`ctx->approval_deadline = contract.transport ? deadline : nullopt`

- [ ] **Step 4: Run test to verify it passes**

- [ ] **Step 5: Defer commit**

### Task 9: 测试 — V1 两轴真值表 + V2 归因四处一致 + 消融（AC-A1 / AC-A2）

**Files:**
- Create/Modify: `tests/test_loop_parent_policy_propagation.cpp`

- [ ] **Step 1: 写 V1 真值表测试**（真实 `calculate` 需审批子工具，禁 mock-only）：① 两轴显式 + callback true ⇒ 成功；② callback false ⇒ `denied_by_approval` + `invoked==0`；③ 只显式策略轴 + 需审批 ⇒ `no_transport`；`requires_approval=false` / `can_skip=true` ⇒ 放行；④ `should_execute=false` ⇒ `denied_by_policy` + `invoked==0`；⑤ 只显式 transport 轴 ⇒ 创建期 `no_policy`（`error_code=PermissionDenied`、`reason=no_policy`、子未创建、`invoked==0`）；⑥ 两轴都未注入 ⇒ `no_transport` + `invoked==0`
- [ ] **Step 2: 跑 V1 测试** ⇒ PASS
- [ ] **Step 3: 写 V2 归因四处一致 + 消融**：`loop/*` 顶层 JSON `error_code` / `ToolResult.meta.error_code` / `tool.execution.end` args / `tool.audit.completed` args+meta；审计 `policy_result`；消融：把某例归因改回 `denied_by_approval` ⇒ 原因测试必红（临时改，验证后恢复）
- [ ] **Step 4: 跑 V2 测试** ⇒ PASS
- [ ] **Step 5: Defer commit**

### Task 10: 测试 — V3 默认不变 + 默认夹具不可传播（AC-A3 / AC-A4）

**Files:**
- Modify: `tests/test_loop_parent_policy_propagation.cpp`

- [ ] **Step 1: 写 V3 测试**：三条 `loop/*` 路径默认 `deny_without_parent_policy` + `no_transport`；默认构造子引擎不得自动批准（`invoked==0`）；静态守卫 `grep -rn "make_test_auto_callback(true)" src/ pdk/ include/` = 0
- [ ] **Step 2: 跑 V3 测试** ⇒ PASS
- [ ] **Step 3: 跑 `ctest --test-dir build-test -R "test_subengine_(security_defaults|policy_matrix)"`** ⇒ PASS
- [ ] **Step 4: Defer commit**

### Task 11: 测试 — V4 多层嵌套与深度上限 + V5 并发 / request_id + V6 超时语义（AC-A5 / AC-A6 / AC-A7）

**Files:**
- Modify: `tests/test_loop_parent_policy_propagation.cpp`

- [ ] **Step 1: 写 V4 测试**：真实 2 级嵌套（宿主 → `loop/run` 子 → 子内 `loop/execute_plan` 孙），每层 `caller_source` 可辨 + 完整链；父拒绝在每层都拒绝；深度三态（≤4 允许 / depth 5 拒绝 `max_nesting_depth`）；默认链同样受限；创建期 `no_policy` / `max_nesting_depth` 写审计（`policy_result` = reason）
- [ ] **Step 2: 写 V5 测试**：`std::barrier` + 短 timeout ≤200ms + 总耗时 <5s；`request_id` 互不相同；审计复合键无碰撞
- [ ] **Step 3: 写 V6 测试**：空 transport / false / 抛异常 / 超时（`timeout_ms == max(0, min(parent_remaining, child_limit))` 且沿链单调不增）；只策略轴 + `should_execute=false` ⇒ `no_transport`
- [ ] **Step 4: 跑 V4/V5/V6 测试** ⇒ PASS
- [ ] **Step 5: Defer commit**

### Task 12: 测试 — V7 工具面零变更 + 发布面守卫 + 全量回归与 verifier（AC-A8 / AC-A9 / AC-A10）

**Files:**
- Modify: `tests/CMakeLists.txt`（注册 `test_loop_parent_policy_propagation`）
- Create: `.rddf/reviews/loop-parent-policy-propagation-channel-verify.md`

- [ ] **Step 1: 写 V7 测试**：`ToolFaceMode::restricted`/`inherit` 仍确定性拒绝；无新增宿主 `fs/*`·`shell/*` 转发；三条 `loop/*` 路径同源生效
- [ ] **Step 2: 跑发布面守卫**：`bash tests/test_sync_pdk_contract.sh` 4/4；`python3 tools/check_pdk_closure.py`；`bash scripts/verify_pdk_contract_face.sh`
- [ ] **Step 3: 跑全量回归**：`ctest --test-dir build-test -LE must_realllm`（总数 ≥ 413、有效 PASS ≥ 399）
- [ ] **Step 4: 写验收报告 + verifier 判定**（`.rddf/reviews/loop-parent-policy-propagation-channel-verify.md` + `.rddf/state/verifier/.ac-verdict-*.json`）
- [ ] **Step 5: Defer commit**
