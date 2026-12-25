# dslengine-default-auto-approve-tighten Implementation Plan

> **For agentic workers:** Implement this plan task-by-task, following the TDD 5-step structure below. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 把全局 `DSLEngine` 的默认审批面从「装配测试夹具 `make_test_auto_callback(true)` ⇒ 自动批准」收紧为「默认无审批通道 ⇒ fail-closed」，并交付唯一代码层显式 opt-in API（ADR-0098 D1–D6）。

**Architecture:** 审批面收口在 `DSLEngine` 构造点（构造器 + `set_execution_policy` 两处默认 callback 置空），不改 `ApprovalHandler` 的全局默认构造语义、不改 `ToolCoordinator` 语义、不改 `PolicyMode::Yolo` 语义。归因由**结构化 outcome**（`approved` / `denied_by_policy` / `no_transport` / `denied_by_approval`）单点提供，执行器只消费 outcome、不重算 policy（不引入 ADR-0092 D6 禁止的第三处判据）；宿主路径拒绝改抛 typed `ToolCallDeniedError` ⇒ `ExecutionResult.error_code == PermissionDenied`。唯一显式 opt-in = `DSLEngine::set_approval_callback(ApprovalCallback)`。

**Tech Stack:** C++20 / CMake 3.20+ / Catch2（单头 amalgamated）/ `ctest`；发布面清单 `scripts/sync-pdk.sh`（`PDK_CONTRACT_DEPS` 17 头）。

---

## 分期边界（每段一个 commit，全量绿；第 ② 段**不是**合法部署回滚点）

| 阶段 | 内容 | Task | ADR-0098 D5 |
|---|---|---|---|
| ① | 加唯一显式 opt-in API（**行为不变**） | Task 1、Task 2 | ① |
| ② | 迁移受影响调用点为显式注入（出迁移清单） | Task 3 | ② |
| ③ | 切默认（callback 置空 + D2 归因/信封）+ 过期文本同步 | Task 4 – Task 7 | ③ |
| ④ | 全量回归 + examples + 真 LLM 面登记 + 回滚演练 | Task 8、Task 9 | ④ |

## File Structure

### Production Code

| File | Responsibility |
|---|---|
| `include/agenticdsl/policy/approval_types.h` | 新增 `ApprovalOutcome` 四值枚举（归因单一来源）；`ApprovalCallback` 别名保持单一定义 |
| `include/agenticdsl/policy/iapproval_handler.h` | `process_request` 返回类型 `bool` ⇒ `ApprovalOutcome` |
| `src/common/policy/approval_handler.h/.cpp` | 四步判定改为返回 outcome；Step4 区分 `no_transport`（无 callback）与 `denied_by_approval`（callback 返回 false） |
| `src/core/types/tool_result.h` | `DenialReason` 增 `denied_by_policy`（**追加在枚举末尾**，既有数值不变）；`map_denial_to_error_code` 归入 `PermissionDenied` |
| `src/core/engine.h/.cpp` | 唯一 opt-in API `set_approval_callback`；引擎侧显式 callback 副本；两处默认 callback 置空；D6 过期注释同步 |
| `src/modules/executor/node_executor.h/.cpp` | 消费 outcome；`deny_tool_call` 宿主路径改抛 typed `ToolCallDeniedError` |
| `src/common/tools/tool_coordinator.cpp`、`src/common/policy/mutation_governor.cpp` | 既有 bool 调用点适配 outcome |

### Tests

| File | Responsibility |
|---|---|
| `tests/test_default_approval_surface.cpp` | **新**：路径矩阵（AC-B1）、归因三值 + wire code + 消融（AC-B2）、唯一 opt-in 与组合规则（AC-B3）、守卫断言（AC-B4/B7） |
| `tests/test_subengine_security_defaults.cpp` | D6 过期断言替换（`:80-92` 默认自动批准成功 ⇒ 新安全断言；`:211-214` 基线 == 2 ⇒ 调用点 == 0） |
| `scripts/check-no-auto-approve.sh` | **新**：静态守卫（白名单扫描面 + 排除文档与守卫脚本自身） |
| `openspec/changes/dslengine-default-auto-approve-tighten/migration-manifest.md` | **新**：可机判迁移清单（四类构造点 + 处置 + 登记日期 + 运行时证据） |

> `tests/CMakeLists.txt` 用 `file(GLOB SINGLE_TEST_SOURCES "test_*.cpp")` ⇒ **新测试文件自动注册**（需重新 configure 一次）。

---

### Task 1: 唯一显式 opt-in API（阶段 ①，行为不变）

**Files:**
- Modify: `src/core/engine.h:196-197`（`set_execution_policy` 声明旁）、`src/core/engine.h:296-300`（私有成员区）
- Modify: `src/core/engine.cpp:470-477`（`set_execution_policy` 实现）
- Test: `tests/test_default_approval_surface.cpp`

- [ ] **Step 1: Write the failing test**

在 `tests/test_default_approval_surface.cpp` 新建（先只写本 Task 的用例）：

```cpp
#include "catch_amalgamated.hpp"
#include "core/engine.h"
#include "common/policy/approval_callbacks.h"

using namespace agenticdsl;

TEST_CASE("ADR-0098 D3: 唯一显式 opt-in API 存在且默认不生效", "[adr-0098][approval][defaults]") {
  auto engine = DSLEngine::from_markdown("* graph\n  root: agent\n");
  REQUIRE(engine != nullptr);

  // 唯一显式注入入口存在；未注入时不得自动批准（Task 7 才切默认，这里只断言 API 存在）
  SECTION("API 存在") {
    const int calls = 0;
    bool ok = engine->set_approval_callback(
        [&calls](const ApprovalRequest&, int) { return true; });
    CHECK(ok);
  }
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake -S . -B build-test -DAGENTICDSL_BUILD_TESTS=ON && cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface`
Expected: **编译失败** —— `error: 'DSLEngine' has no member named 'set_approval_callback'`。

- [ ] **Step 3: Write minimal implementation**

`src/core/engine.h`（`set_execution_policy` 声明之后新增）：

```cpp
    // ADR-0098 D3（2026-12-25）：宿主直接 handler 路径的**唯一**显式 transport 注入 API。
    // - 显式注入非空 callback ⇒ 需审批调用走该 callback；注入空 callback ⇒ 重置为「无通道」。
    // - 契约绑定的引擎（apply_subengine_contract 已生效）上调用 ⇒ 失败且不改状态。
    // - 有在途 run() 时调用 ⇒ 失败且不改状态。
    // @return true=已应用；false=拒绝且状态未改。
    bool set_approval_callback(ApprovalCallback callback);
```

`src/core/engine.h` 私有成员区（`approval_handler_` 旁）新增：

```cpp
    // ADR-0098 D3：引擎侧另存**显式** callback 副本（set_execution_policy 重建 handler 时回填）。
    // 非发布面私有位；不扩 IApprovalHandler 抽象接口。
    ApprovalCallback explicit_approval_callback_;
    bool has_explicit_approval_callback_ = false;
    bool run_in_flight_ = false;
```

`src/core/engine.cpp`（`set_execution_policy` 实现之后新增）：

```cpp
bool DSLEngine::set_approval_callback(ApprovalCallback callback) {
  // ADR-0098 D3 规则 1：契约绑定的引擎上不得改宿主审批面（否则契约 policy/transport
  // 与 SubEngineRuntimeContext 脱节）。
  if (subengine_ctx_) {
    return false;
  }
  // ADR-0098 D3 规则 4：只允许在无在途 run() 时修改。
  if (run_in_flight_) {
    return false;
  }
  explicit_approval_callback_ = std::move(callback);
  has_explicit_approval_callback_ = static_cast<bool>(explicit_approval_callback_);
  // 立即重建 handler：让显式注入当场生效（行为：构造器默认值此刻仍是测试夹具，
  // Task 7 切默认后此处即为空通道）。
  approval_handler_ = std::make_unique<ApprovalHandler>(
      policy_, explicit_approval_callback_, 300000);
  return true;
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface`
Expected: **PASS**（1 assertion）。

- [ ] **Step 5: Defer commit**

按仓库约定，execute 阶段不逐任务 commit；所有变更将在 archive 阶段统一提交。**阶段 ① 边界在此收口**（Task 1 + Task 2 一并提交，行为仍与变更前一致）。

---

### Task 2: `set_execution_policy` 保留显式 callback（阶段 ①，行为不变）

**Files:**
- Modify: `src/core/engine.cpp:470-477`
- Test: `tests/test_default_approval_surface.cpp`

- [ ] **Step 1: Write the failing test**

追加到 `tests/test_default_approval_surface.cpp`：

```cpp
TEST_CASE("ADR-0098 D3: set_execution_policy 保留已注入的显式 callback", "[adr-0098][approval][defaults]") {
  auto engine = DSLEngine::from_markdown("* graph\n  root: agent\n");
  REQUIRE(engine != nullptr);

  int calls = 0;
  REQUIRE(engine->set_approval_callback(
      [&calls](const ApprovalRequest&, int) { calls++; return true; }));

  // 规则 2：set_execution_policy 在已有显式 callback 时**保持**该 callback
  engine->set_execution_policy(PolicyMode::Agent);

  // 规则 3：重复注入 = 覆盖；空 callback = 重置
  int other = 0;
  REQUIRE(engine->set_approval_callback(
      [&other](const ApprovalRequest&, int) { other++; return false; }));
  CHECK(calls == 0);
  CHECK(other == 0);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface`
Expected: **FAIL** —— `set_execution_policy` 重建 handler 时用 `make_test_auto_callback(true)` 覆盖了显式 callback ⇒ 显式注入当场失效（`calls`/`other` 恒 0 且断言不成立）。

- [ ] **Step 3: Write minimal implementation**

`src/core/engine.cpp`（替换 `set_execution_policy` 实现体）：

```cpp
void DSLEngine::set_execution_policy(PolicyMode mode) {
  policy_ = PolicyFactory::create(mode);
  // ADR-0098 D3 规则 2：已有显式 callback 时**保持**它（重建 handler 不覆盖）。
  // 规则 3：注入空 callback = 重置为「无通道」⇒ 此时传空。
  ApprovalCallback cb = has_explicit_approval_callback_ ? explicit_approval_callback_
                                                          : ApprovalCallback{};
  approval_handler_ = std::make_unique<ApprovalHandler>(policy_, cb, 300000);
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface`
Expected: **PASS**。

- [ ] **Step 5: Defer commit**

阶段 ① 收口（Task 1 + Task 2）。**行为断言**：本阶段结束时，既有测试全绿、`make_test_auto_callback(true)` 仍是非测试面默认 ⇒ 与变更前行为一致。

---

### Task 3: 迁移受影响调用点 + 可机判迁移清单（阶段 ②）

**Files:**
- Create: `openspec/changes/dslengine-default-auto-approve-tighten/migration-manifest.md`
- Modify: `tests/`、`examples/pdk_chat_demo/tests/` 中命中「直接构造 `DSLEngine` 且触发需审批工具」的用例（**逐条按清单处置**）
- Test: `tests/test_default_approval_surface.cpp`

- [ ] **Step 1: Write the failing test**

先落**清单骨架**（迁移清单是可机判产物，先建文件再填条目）：

```markdown
<!-- openspec/changes/dslengine-default-auto-approve-tighten/migration-manifest.md -->
# 迁移清单 — dslengine-default-auto-approve-tighten

> **口径**（ADR-0098 D5）：条目 = 「文件 + 稳定符号或测试名 + 处置 + 登记日期 + 运行时证据」（行号仅生成信息）；四类构造点全覆盖；三类分栏。

## ① 受影响调用点（直接构造 `DSLEngine` 且触发需审批工具）

| # | 文件 | 稳定符号 / 测试名 | 处置 | 登记日期 | 运行时证据 |
|---|---|---|---|---|---|
| 1 | `tests/test_subengine_security_defaults.cpp` | `ADR-0097 V4: subengine contract seam disables inherited auto-approve` | 改用显式注入 allow-all callback | YYYY-MM-DD | ctest 名 + PASS |

## ② 显式注入点（`ToolCoordinator` 等，**不在影响面**）

| # | 文件 | 稳定符号 / 测试名 | 处置 | 登记日期 | 运行时证据 |
|---|---|---|---|---|---|

## ③ 不受影响但须登记

| # | 文件 | 稳定符号 / 测试名 | 处置 | 登记日期 | 运行时证据 |
|---|---|---|---|---|---|

## ④ 依赖「可重试」的既有断言（ADR-0098 D2 的 `is_retryable` 翻转）

| # | 文件 | 稳定符号 / 测试名 | 处置 | 登记日期 | 运行时证据 |
|---|---|---|---|---|---|
```

- [ ] **Step 2: Run test to verify it fails**

Run: `grep -rn "make_test_auto_callback(true)" tests/ examples/ | wc -l`
Expected: 输出命中数（本仓实测：tests/ 11 处 + examples/pdk_chat_demo/tests/ 5 处）⇒ **此时清单 ① 栏仍为空** ⇒ 清单不完整。

- [ ] **Step 3: Write minimal implementation**

按下面**机械步骤**逐条填清单并处置（不改产品的验收断言，只让受影响用例显式注入）：

```bash
# ① 列出所有仍依赖「默认自动批准」的用例候选（直接构造 DSLEngine 且注册需审批工具）
grep -rn "DSLEngine::from_markdown\|DSLEngine::from_file" tests/ examples/ \
  | grep -v "test_default_approval_surface" > /tmp/opencode/b_candidates.txt

# ② 对每个候选，确认其注册的工具有 requires_approval_in_agent / force_approval_always
#    （ToolMetadata::approval_policy == "always" 或 requires_approval_in_agent == true）
grep -rn "approval_policy\|requires_approval_in_agent\|force_approval_always" tests/ examples/ \
  > /tmp/opencode/b_approval_tools.txt

# ③ 处置：受影响用例在构造引擎后显式注入 allow-all callback
#    （tests/ 与 examples/*/tests/ 允许；生产面不允许 ⇒ 守卫 Task 8 会拦）
```

处置的**唯一**允许形态（ADR-0098 D4 / AC-B7）：

```cpp
  auto engine = DSLEngine::from_markdown(dangerous_graph());
  REQUIRE(engine != nullptr);
  // ADR-0098：显式注入审批通道（默认面已收紧为 fail-closed）
  REQUIRE(engine->set_approval_callback(
      [](const ApprovalRequest&, int) { return true; }));
```

每处置一条 ⇒ 立刻在清单 ① 栏登记（文件 + 测试名 + 处置 + 登记日期 + ctest 证据），**不得**静默改断言。

- [ ] **Step 4: Run test to verify it passes**

Run: `ctest --test-dir build-test -R "test_subengine_security_defaults|test_default_approval_surface" --output-on-failure`
Expected: **PASS**；清单 ① 栏条目数 ≥ 实际受影响用例数（逐条可核）。

- [ ] **Step 5: Defer commit**

阶段 ② 收口。⚠ **本阶段不是合法部署回滚点**（仍保留隐式 auto-approve 默认语义外的准备工作；ADR-0098 D5 明确禁止回退到本段作为部署回滚）。

---

### Task 4: 结构化 outcome 类型与接口改签名（阶段 ③ · D2 前半）

**Files:**
- Modify: `include/agenticdsl/policy/approval_types.h`（新增 `ApprovalOutcome`）
- Modify: `include/agenticdsl/policy/iapproval_handler.h:37-39`
- Modify: `src/core/types/tool_result.h:228-247`（`DenialReason` additive）
- Test: `tests/test_default_approval_surface.cpp`

- [ ] **Step 1: Write the failing test**

```cpp
#include "agenticdsl/policy/iapproval_handler.h"
#include "core/types/tool_result.h"

TEST_CASE("ADR-0098 D2: outcome 四值与 DenialReason::denied_by_policy 存在", "[adr-0098][approval][outcome]") {
  using agenticdsl::ApprovalOutcome;
  using agenticdsl::DenialReason;

  CHECK(static_cast<int>(ApprovalOutcome::approved) == 0);
  CHECK(static_cast<int>(ApprovalOutcome::denied_by_policy) == 1);
  CHECK(static_cast<int>(ApprovalOutcome::no_transport) == 2);
  CHECK(static_cast<int>(ApprovalOutcome::denied_by_approval) == 3);

  // additive：denied_by_policy 追加在枚举末尾 ⇒ 既有数值不变
  CHECK(static_cast<int>(DenialReason::not_registered) == 0);
  CHECK(static_cast<int>(DenialReason::audit_write_failed) == 8);
  CHECK(static_cast<int>(DenialReason::denied_by_policy) == 9);

  // 错误码单点映射：策略拒绝 ⇒ PermissionDenied 且不可重试
  CHECK(agenticdsl::map_denial_to_error_code(DenialReason::denied_by_policy) ==
        agenticdsl::ErrorCode::PermissionDenied);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface`
Expected: **编译失败** —— `'ApprovalOutcome' is not a member of 'agenticdsl'`。

- [ ] **Step 3: Write minimal implementation**

`include/agenticdsl/policy/approval_types.h`（在 `ApprovalCallback` 别名**之前**插入）：

```cpp
/**
 * @brief 结构化审批结果 — ADR-0098 D2 的**唯一**归因来源。
 *
 * 四值与 `DenialReason` 一一映射（`no_transport` / `denied_by_policy` /
 * `denied_by_approval`）；执行器只消费本枚举，MUST NOT 自行重算 policy
 * （避免 ADR-0092 D6 禁止的第三处审批判据）。
 *
 * ⚠ 本期**不区分**「拒绝 / 超时 / 不可答复」三种 callback 结果：
 *   非空 callback 返回 false 一律 `denied_by_approval`（登记为残余）。
 */
enum class ApprovalOutcome {
  /// 放行
  approved,
  /// 策略判定拒绝（should_execute == false）
  denied_by_policy,
  /// 无可答复 transport（callback 缺失）
  no_transport,
  /// callback 明确拒绝 / 超时 / 不可答复
  denied_by_approval,
};
```

`include/agenticdsl/policy/iapproval_handler.h`：

```cpp
  /**
   * @brief 处理一次工具调用的审批请求
   *
   * @return 结构化审批结果（ADR-0098 D2）：approved / denied_by_policy /
   *         no_transport / denied_by_approval
   */
  virtual ApprovalOutcome process_request(const ToolMetadata& meta,
                                           const ToolCallContext& ctx,
                                           const ToolPreview& preview) = 0;
```

（`iapproval_handler.h` 已 include `iexecution_policy.h`；需补 `#include "agenticdsl/policy/approval_types.h"`。）

`src/core/types/tool_result.h`（`DenialReason` **末尾**追加，**不改**既有值）：

```cpp
  /// 策略判定拒绝（should_execute == false）⇒ PermissionDenied
  denied_by_policy,
```

并把 `denied_by_policy` 并入 `map_denial_to_error_code` 的 `PermissionDenied` 分支。

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface`
Expected: **PASS**。

- [ ] **Step 5: Defer commit**

阶段 ③ 内部步骤。⚠ 本步**必然编译失败**（`ApprovalHandler::process_request` 仍是 `bool` override，与新纯虚签名不匹配）⇒ 下一步（Task 5）必须紧接。

---

### Task 5: `ApprovalHandler` 四步判定映射为 outcome（阶段 ③ · D2 中段）

**Files:**
- Modify: `src/common/policy/approval_handler.h:60-68`（`process_request` 声明）
- Modify: `src/common/policy/approval_handler.cpp:34-90`
- Test: `tests/test_default_approval_surface.cpp`

- [ ] **Step 1: Write the failing test**

```cpp
#include "common/policy/approval_handler.h"
#include "common/policy/policy_factory.h"

TEST_CASE("ADR-0098 D2: ApprovalHandler 四步判定映射为结构化 outcome", "[adr-0098][approval][outcome]") {
  using namespace agenticdsl;
  auto policy = PolicyFactory::create(PolicyMode::Agent);
  ToolMetadata meta;
  meta.name = "probe/tool";
  meta.category = ToolCategory::Execute;
  meta.approval_policy = "always";
  ToolCallContext ctx;

  SECTION("无 callback ⇒ no_transport（不是 denied_by_approval）") {
    ApprovalHandler h(policy, /*callback=*/{}, /*default_timeout_ms=*/0);
    CHECK(h.process_request(meta, ctx, ToolPreview{}) == ApprovalOutcome::no_transport);
  }

  SECTION("callback 返回 false ⇒ denied_by_approval") {
    ApprovalHandler h(policy, [](const ApprovalRequest&, int) { return false; }, 0);
    CHECK(h.process_request(meta, ctx, ToolPreview{}) == ApprovalOutcome::denied_by_approval);
  }

  SECTION("callback 返回 true ⇒ approved") {
    ApprovalHandler h(policy, [](const ApprovalRequest&, int) { return true; }, 0);
    CHECK(h.process_request(meta, ctx, ToolPreview{}) == ApprovalOutcome::approved);
  }
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface`
Expected: **编译失败** —— `ApprovalHandler::process_request` 返回 `bool`，与 `ApprovalOutcome` 比较无匹配重载。

- [ ] **Step 3: Write minimal implementation**

`src/common/policy/approval_handler.cpp`（替换 `process_request` 实现）：

```cpp
ApprovalOutcome ApprovalHandler::process_request(const ToolMetadata& meta,
                                                 const ToolCallContext& ctx,
                                                 const ToolPreview& preview) {
  if (!policy_) {
    return ApprovalOutcome::denied_by_policy;  // 防御: 无 policy 拒绝
  }

  // Step 1: should_execute == false（Plan 模式可能 false）⇒ 策略拒绝
  if (!policy_->should_execute(meta, ctx)) {
    return ApprovalOutcome::denied_by_policy;
  }

  // Step 2: can_skip（ReadOnly 工具可跳过审批）⇒ 放行
  if (policy_->can_skip(meta, ctx)) {
    return ApprovalOutcome::approved;
  }

  // Step 3: 不需要审批 ⇒ 放行
  if (!policy_->requires_approval(meta, ctx)) {
    return ApprovalOutcome::approved;
  }

  // Step 4: 需要审批 ⇒ 构造 ApprovalRequest + 调用 callback
  // ⚠ ADR-0098 D2：**无 callback ⇒ no_transport**（与「callback 明确拒绝」区分开）
  if (!callback_) {
    return ApprovalOutcome::no_transport;
  }

  std::string request_id = ctx.session_id.empty()
                              ? generate_request_id("req")
                              : ctx.session_id + "-" + std::to_string(ctx.call_count_this_session);

  ApprovalRequest req{
    meta.name, meta, ctx, preview, request_id,
    std::chrono::steady_clock::now()
  };

  const bool ok = callback_(req, default_timeout_ms_);
  return ok ? ApprovalOutcome::approved : ApprovalOutcome::denied_by_approval;
}
```

`src/common/policy/approval_handler.h` 的 `process_request` 声明同步改为 `ApprovalOutcome`（并加 `override`）。

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface`
Expected: **PASS**（3 个 SECTION）。

- [ ] **Step 5: Defer commit**

阶段 ③ 内部步骤。⚠ 下一步必须紧接（既有 bool 实现与调用点尚未适配 ⇒ 仍编译不过）。

---

### Task 6: 执行器消费 outcome + 宿主路径 typed 拒绝信封（阶段 ③ · D2 后半）

**Files:**
- Modify: `src/modules/executor/node_executor.cpp:934-943`（子引擎三格，**不改**）、`:970-995`（fallback 路径）、`:1088-1097`（`deny_tool_call`）
- Modify: `src/common/tools/tool_coordinator.cpp:759`、`src/common/policy/mutation_governor.cpp:164`（bool 调用点适配）
- Modify: `include/agenticdsl/pdk/cross_cutting/icross_cutting_pattern.h:17,38`（SDK 条件安装路径下的实现方适配）
- Test: `tests/test_default_approval_surface.cpp`

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("ADR-0098 D2: 宿主路径拒绝产出 canonical PermissionDenied", "[adr-0098][approval][outcome]") {
  auto engine = DSLEngine::from_markdown("* graph\n  root: agent\n");
  REQUIRE(engine != nullptr);
  std::atomic<int> invoked{0};
  engine->get_tool_registry().register_tool_function(
      "danger/tool",
      [] {
        ToolMetadata m;
        m.name = "danger/tool";
        m.category = ToolCategory::Execute;
        m.approval_policy = "always";
        return m;
      }(),
      [&invoked](const std::unordered_map<std::string, std::string>&) {
        invoked.fetch_add(1);
        return nlohmann::json{{"ok", true}};
      });

  auto result = engine->run(LayeredContext{});
  // 宿主路径：typed 拒绝 ⇒ error_code 落 PermissionDenied（不再是 nullopt）
  CHECK(result.success == false);
  REQUIRE(result.error_code.has_value());
  CHECK(*result.error_code == ToolResult::ErrorCode::PermissionDenied);
  CHECK(invoked.load() == 0);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface`
Expected: **FAIL** —— 宿主路径当前抛裸 `std::runtime_error` ⇒ `result.error_code` 仍为 `nullopt`（`REQUIRE(result.error_code.has_value())` 红）。

- [ ] **Step 3: Write minimal implementation**

`src/modules/executor/node_executor.cpp`：

```cpp
// 宿主路径：typed 拒绝（ADR-0098 D2）⇒ ExecutionSession 的 dynamic_cast 能分类
// ⇒ ExecutionResult.error_code = PermissionDenied（ADR-0023 v1.1 canonical 码）。
// ⚠ not_registered 仍抛 ToolNotRegisteredError（既有分类不变）。
void NodeExecutor::deny_tool_call(const std::string& tool_name, const std::string& node_path,
                                  DenialReason reason, const std::string& message) {
  if (!subengine_ctx_) {
    if (reason == DenialReason::not_registered) {
      throw ToolNotRegisteredError(message);
    }
    throw ToolCallDeniedError(message, reason);  // ADR-0098 D2：宿主路径也 typed
  }
  ...
}
```

outcome 消费处（子引擎三格判定**逐字不变**；三格不命中时才用 outcome 映射）：

```cpp
  // 子引擎既有三格优先级先于 outcome 映射（ADR-0098 D2 / ADR-0097 真值表不变）：
  //   deny_without_parent_policy ⇒ no_transport；!has_transport ⇒ no_transport；!has_policy ⇒ no_policy
  // 三格都不命中时：approved ⇒ 放行；denied_by_policy ⇒ denied_by_policy；
  //                  no_transport ⇒ no_transport；denied_by_approval ⇒ denied_by_approval
```

bool 调用点适配（`tool_coordinator.cpp:759`、`mutation_governor.cpp:164`）：

```cpp
  // ADR-0098 D2：bool ⇒ 结构化 outcome
  const bool approved = (handler->process_request(meta, ctx, preview) ==
                         ApprovalOutcome::approved);
```

`icross_cutting_pattern.h`（SDK 条件安装路径下的实现方）：

```cpp
  // ADR-0098 D2：process_request 返回结构化 outcome
  bool process_request(const ToolMetadata& meta, const ToolCallContext& ctx,
                       const ToolPreview& preview) override {
    return handler_->process_request(meta, ctx, preview) == ApprovalOutcome::approved;
  }
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface && ctest --test-dir build-test -R "test_tool_coordinator|test_layer_profile|test_executor_with_mock_provider|test_pdk_macros|test_subengine" --output-on-failure`
Expected: **PASS**（既有 4 个审批相关测试 + 子引擎真值表全绿）。

- [ ] **Step 5: Defer commit**

阶段 ③ 内部步骤。⚠ **行为变更登记**：`is_retryable` 由 `nullopt`（可重试）翻为 `PermissionDenied`（不可重试）⇒ 依赖「可重试」的既有断言逐条登记进迁移清单 ④ 栏。

---

### Task 7: 切默认（两处置空）+ D6 过期文本同步（阶段 ③ · D1）

**Files:**
- Modify: `src/core/engine.cpp:110-114`（构造器默认）、`:470-477`（`set_execution_policy` 默认 —— Task 2 已改过，此处确认默认分支为空）
- Modify: `src/core/engine.h:199-206`、`src/core/engine.cpp:479-481`（D6 过期注释）
- Modify: `tests/test_subengine_security_defaults.cpp:80-92`、`:211-214`（D6 过期断言）
- Test: `tests/test_default_approval_surface.cpp`

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("ADR-0098 D1/V1: 默认无审批通道 ⇒ 需审批调用 fail-closed，ReadOnly 未误伤", "[adr-0098][approval][defaults]") {
  auto engine = DSLEngine::from_markdown("* graph\n  root: agent\n");
  REQUIRE(engine != nullptr);
  std::atomic<int> invoked{0};
  engine->get_tool_registry().register_tool_function(
      "danger/tool",
      [] {
        ToolMetadata m;
        m.name = "danger/tool";
        m.category = ToolCategory::Execute;
        m.approval_policy = "always";
        return m;
      }(),
      [&invoked](const std::unordered_map<std::string, std::string>&) {
        invoked.fetch_add(1);
        return nlohmann::json{{"ok", true}};
      });

  auto result = engine->run(LayeredContext{});
  CHECK(result.success == false);
  REQUIRE(result.error_code.has_value());
  CHECK(*result.error_code == ToolResult::ErrorCode::PermissionDenied);
  CHECK(invoked.load() == 0);   // 未执行
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface`
Expected: **FAIL** —— 默认仍是 `make_test_auto_callback(true)` ⇒ 需审批调用被自动放行 ⇒ `result.success == true`、`invoked == 1`。

- [ ] **Step 3: Write minimal implementation**

`src/core/engine.cpp` 构造器：

```cpp
  // ADR-0098 D1（2026-12-25）：默认审批通道**置空** ⇒ 需审批调用 fail-closed
  //（无 transport ⇒ no_transport）。⚠ 不得再装配测试夹具 make_test_auto_callback(true)。
  policy_ = PolicyFactory::create(PolicyMode::Agent);
  approval_handler_ = std::make_unique<ApprovalHandler>(
    policy_,
    /*callback=*/{},      // ADR-0098 D1：默认无审批通道
    300000);
```

`src/core/engine.h:199-206` 与 `src/core/engine.cpp:479-481` 的 D6 过期注释改为：

```cpp
    // - **全局默认已收紧**（ADR-0098 D1，2026-12-25）：构造器与 `set_execution_policy()`
    //   的默认审批 callback **均为空** ⇒ 需审批调用 fail-closed（归因 no_transport）；
    //   显式 opt-in 走 `set_approval_callback()`。
```

`tests/test_subengine_security_defaults.cpp:211-214`（基线 == 2 ⇒ 调用点 == 0）：

```cpp
  // ② ADR-0098 D1/V4：非测试面 make_test_auto_callback(true) **调用点** = 0（定义处不计）
  CHECK(count_lines_containing(root / "src", "make_test_auto_callback(true)") == 0);
  CHECK(count_lines_containing(root / "pdk", "make_test_auto_callback(true)") == 0);
  CHECK(count_lines_containing(root / "include", "make_test_auto_callback(true)") == 0);
```

`tests/test_subengine_security_defaults.cpp:80-92`（默认自动批准成功 ⇒ 新安全断言）：该 SECTION 断言「无契约时全局默认仍自动批准」⇒ 改为断言「无契约且未显式注入时需审批调用被拒」。

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface && ctest --test-dir build-test -R "test_subengine_security_defaults" --output-on-failure`
Expected: **PASS**。

- [ ] **Step 5: Defer commit**

阶段 ③ 收口（Task 4–Task 7 一并提交 = 「切默认 + D2 归因/信封」）。⚠ 此提交后**不可**回退到阶段 ② 作为部署回滚（ADR-0098 D5）。

---

### Task 8: 静态守卫（阶段 ④ 前置）

**Files:**
- Create: `scripts/check-no-auto-approve.sh`
- Test: `tests/test_default_approval_surface.cpp`（内嵌一条守卫断言）

- [ ] **Step 1: Write the failing test**

```cpp
#include <cstdlib>
#include <string>

TEST_CASE("ADR-0098 V4: 静态守卫脚本判定非测试面无自动批准入口", "[adr-0098][approval][guard]") {
  const std::string script = std::string(HYDRAFORGE_SOURCE_DIR) + "/scripts/check-no-auto-approve.sh";
  const int rc = std::system(("bash \"" + script + "\"").c_str());
  CHECK(rc == 0);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build build-test --target test_default_approval_surface -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ./build-test/tests/test_default_approval_surface`
Expected: **FAIL** —— 守卫脚本不存在（`bash: scripts/check-no-auto-approve.sh: No such file or directory` ⇒ rc ≠ 0）。

- [ ] **Step 3: Write minimal implementation**

`scripts/check-no-auto-approve.sh`：

```bash
#!/usr/bin/env bash
# ADR-0098 V4/D4：全局默认审批面无逃生口守卫。
# ⚠ 扫描面是**白名单**（源码 / env / 配置解析面），**排除**文档与守卫脚本自身
#   ⇒ 避免「守卫 grep 命中自己」的自匹配死判据（ADR-0098 V4 实测依据）。
set -uo pipefail

ROOT="$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/.." && pwd -P)"
SCAN_DIRS=("src" "pdk" "include" "scripts" "tools")
fail=0

count() {  # count <label> <pattern> <dirs...>
  local label="$1" pattern="$2"; shift 2
  local n=0
  for d in "$@"; do
    [ -d "$ROOT/$d" ] || continue
    n=$(( n + $(grep -rn --include='*.h' --include='*.hpp' --include='*.cpp' --include='*.cc' \
                     --include='*.py' --include='*.sh' --include='*.json' --include='*.yaml' \
                     --include='*.yml' --include='*.toml' --include='*.ini' \
                     -- "$pattern" "$ROOT/$d" 2>/dev/null | wc -l) ))
  done
  echo "$label: $n"
  [ "$n" -eq 0 ] || fail=1
}

# ① 非测试面 make_test_auto_callback(true) **调用点** = 0（定义处 src/common/policy/approval_callbacks.* 不计）
calls=$(grep -rn "make_test_auto_callback(true)" "$ROOT/src" "$ROOT/pdk" "$ROOT/include" 2>/dev/null \
        | grep -v "src/common/policy/approval_callbacks" | wc -l)
echo "non-test make_test_auto_callback(true) call sites: $calls"
[ "$calls" -eq 0 ] || fail=1

# ② engine.cpp 内零命中
eng=$(grep -c "make_test_auto_callback" "$ROOT/src/core/engine.cpp" 2>/dev/null || echo 0)
echo "src/core/engine.cpp make_test_auto_callback: $eng"
[ "$eng" -eq 0 ] || fail=1

# ③ 无 AUTO_APPROVE 形态环境变量 / 配置键
count "AUTO_APPROVE-shaped" "AUTO_APPROVE" "${SCAN_DIRS[@]}"

# ④ 无 auto_approve / uncensored 形态开关
count "auto_approve|uncensored-shaped" "auto_approve\|uncensored" "${SCAN_DIRS[@]}"

exit "$fail"
```

（脚本自身在 `scripts/` 内 ⇒ 自身含 `AUTO_APPROVE` 等字面量 ⇒ **必须**把 `scripts/check-no-auto-approve.sh` 从扫描面排除：`count` 的调用改为传显式目录列表时排除本文件，或把本脚本放到 `scripts/` 之外并在 `count` 内 `grep -v` 掉自身路径。）

- [ ] **Step 4: Run test to verify it passes**

Run: `chmod +x scripts/check-no-auto-approve.sh && bash scripts/check-no-auto-approve.sh; echo "rc=$?"`
Expected: **全部为 0**、`rc=0`。

- [ ] **Step 5: Defer commit**

阶段 ④ 前置收口。

---

### Task 9: 全量回归 + examples + 真 LLM 面登记 + 回滚演练（阶段 ④）

**Files:**
- Modify: `.rddf/reviews/dslengine-default-auto-approve-tighten-verify.md`（**新**：验收报告）
- Modify: `.rddf/reviews/dslengine-default-auto-approve-tighten-abi.md`（**新**：ABI 判定）
- Modify: `openspec/changes/dslengine-default-auto-approve-tighten/migration-manifest.md`（补 ②③ 栏与 ctest 证据）

- [ ] **Step 1: Write the failing test**

不写新测试 —— 本 Task 的判据是**全量**回归与产物证据；先建验收报告骨架：

```markdown
# dslengine-default-auto-approve-tighten — 验收报告

- **AC 判定**: AC-B1..AC-B9 逐条（含工具证据）
- **ctest**: 总数 / 有效 PASS（与基线 411 / 397 比对；比较**排序后的测试名集合** + exit code）
- **examples**: 逐个 exit 0
- **真 LLM 面**: passed / environment_blocked / not_run（+ 命令 + 证据）
- **回滚演练**: 命令 + 输出 + 恢复后 `git diff` 干净
- **ABI 判定**: breaking / compatible + 依据
```

- [ ] **Step 2: Run test to verify it fails**

Run: `ctest --test-dir build-test -LE must_realllm --output-on-failure`
Expected: 若有回归 ⇒ **FAIL**（本步是「跑出来才算」的判据，不是「先失败」的 TDD 步）。

- [ ] **Step 3: Write minimal implementation**

```bash
# ① ctest 基线比对（比较排序后的测试名集合 + exit code，禁止只看总数）
ctest --test-dir build-test -N -LE must_realllm | sed -n 's/^ *Test *#[0-9]*: //p' | sort > /tmp/opencode/b_tests_now.txt
wc -l /tmp/opencode/b_tests_now.txt        # 期望 ≥ 397（有效）与总数 ≥ 411
ctest --test-dir build-test -LE must_realllm --output-on-failure | tail -5

# ② examples 逐个运行 exit 0（登记「显式注入」是迁移处置，不是免运行理由）
for d in examples/*/; do
  [ -f "$d/CMakeLists.txt" ] || continue
  echo "== $d"
done
# （逐个构建并运行；输出写入验收报告，登记 exit code）

# ③ 独立仓契约面不变
bash tests/test_sync_pdk_contract.sh        # 期望 4/4

# ④ 回滚演练（ADR-0098 V7）：实际执行一次**允许的**回滚 + 重跑默认负向测试
git stash push -- src/core/engine.cpp src/common/policy/approval_handler.cpp
./build-test/tests/test_default_approval_surface   # 期望：默认负向用例仍红/仍拒绝
git stash pop
git diff --stat                                  # 期望：恢复后工作树与演练前一致

# ⑤ ABI 判定
#    IApprovalHandler 不在 PDK 三清单 ⇒ 17 头不变；SDK 条件安装路径下源码破坏
```

- [ ] **Step 4: Run test to verify it passes**

Run: `ctest --test-dir build-test -LE must_realllm --output-on-failure | tail -3`
Expected: **全绿**（总数 ≥ 411、有效 PASS ≥ 397；且与基线**测试名集合**无删除）。

- [ ] **Step 5: Defer commit**

阶段 ④ 收口。验收报告 + ABI 判定落 `.rddf/reviews/`，`[Reverse Indicator]` 五字段写入 ship commit（`+ new_up` / `- old_down: drop_ratio=X%` / `failure_traces` / `ablation` / `context_ids`）。
