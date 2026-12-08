# Proposal — 修复 `node_executor` 的 `caller_layer` 缺失（DSL + 裸 `ToolCoordinator` 路径恒失败）

## Why

`NodeExecutor::dispatch_to_tool` 构造 `ToolCallContext` 时**只填两个字段**
（`call_count_this_session` / `target_path`），**从不设 `caller_layer`**。
而 `ToolCoordinator::execute` 的**第一步**就是 `parse_layer(ctx.caller_layer)`
（`src/common/tools/tool_coordinator.cpp:682`），`parse_layer` 对空串**抛
`std::invalid_argument`**（`src/common/policy/layer_profile.cpp:32-33`）。

⇒ 该异常被 `tool_coordinator.cpp:703` 的 `catch (const std::invalid_argument&)` 捕获，
返回 `ToolResult::error(ErrorCode::Unknown, ...)` —— **在审批判定（Step 2）之前**返回。

**实测（2026-12-08，本 change 落库前的现场取证）**：
`NodeExecutor` + 注入 `ToolCoordinator` + 一个 `ReadOnly` 且 `requires_approval_in_agent=false`
的工具 ⇒ 分发返回 `ok=false` / `error_code=Unknown(0)`，且**工具根本没被调用**
（handler 计数 = 0）。

⇒ **「DSL `tool_call` 节点 + 注入裸 `ToolCoordinator`」这条执行路径恒失败**。

### 既有缺陷，不是本轮引入

`git show 7868cf99~1:src/modules/executor/node_executor.cpp | grep -c caller_layer` = **0**
⇒ 该缺陷在 ADR-0092 组 B 的 `7868cf99` 之前就存在，本 change 只做修复。

### 影响面（已逐条核实，不要夸大）

- **全仓另外 5 处构造 `ToolCallContext` 全部填了 `caller_layer`**：
  `examples/pdk_chat_demo/commands/{fork,clone,branch}_command.cpp`（`"workflow"`）、
  `examples/pdk_chat_demo/rpc_handler.cpp:324`（`"workflow"`）、
  `examples/pdk_chat_demo/main.cpp:977`（`"workflow"`，`CoordinatorBackend` 构造参数）。
- **本仓 in-house host 都不踩**：`DSLEngine` 恒注入 `ApprovalHandler`
  （`engine.cpp:110/463`）⇒ 走 `approval_handler_` 分支，不碰 `parse_layer`；
  demo 的 DSL 在 **child engine** 里跑（`loop/run` 工具自带引擎，child registry 无宿主工具）
  ⇒ 顶层那个注入 coordinator 的 `engine` 不执行 DSL `tool_call` 节点。
- ⇒ 准确表述是「**库使用者可能踩**」，**不是**「线上已炸」。

### 但它卡住了一件更要紧的事

ADR-0092 **B2** 的守卫（`tests/test_dispatch_metadata_from_registry.cpp`）**走的是
`approval_handler_` 分支** —— 因为 coordinator 分支当时根本走不通。
⇒ **「coordinator 路径也能看到注册元数据」这条至今无守卫**。
该限制写在 ADR-0092 §Verification 组 B 的 B2 行（「走 `approval_handler_` 分支」）。

## What Changes

1. **生产修复**：`dispatch_to_tool` 构造 `ToolCallContext` 时设
   `caller_layer = "workflow"`（**生产侧单点**，`src/modules/executor/node_executor.cpp`）。
2. **补 B2 的 coordinator 分支守卫**：`tests/test_dispatch_metadata_from_registry.cpp`
   增加一条走 coordinator 分支的用例（注册表元数据在 coordinator 路径上可见）。
3. **新增本缺陷的专属守卫**：`tests/test_node_executor_caller_layer.cpp`
   —— 钉住「工具真的被调用了」+「`caller_layer` 的**值**确实是 `workflow`」
   （后者从 `tool.audit.invoked` 事件的 `meta.caller_layer` 取，不是从实现里读）。

### 明确**不做**的事（防止把修复做成放松门禁）

- **MUST NOT** 改 `parse_layer` 让空串默认成某个层 —— 那是**消费侧**的放松，
  会静默改变所有调用方的语义，并丢掉「`caller_layer` 缺失 ⇒ 可读失败」这个 fail-closed 性质。
- **MUST NOT** 改 `check_layer_permission` 的 ADR-0004 §8 矩阵。
- **MUST NOT** 在 `node_executor` 里另写审批判据（ADR-0092 **D6** 明令禁止）。
- **MUST NOT** 让 `DSLEngine` 改成默认注入 coordinator —— 那是**装配策略**变更，超出本 change。

## Acceptance Criteria

> 逐条**带证据**才勾（沿用 4.1 / 4.3 / 4.4 的纪律）。无证据的 AC 一律不勾。

- [ ] **AC-1 缺陷可复现（RED 证据）**：修复前，`NodeExecutor` + 注入 `ToolCoordinator`
      分发一个 `ReadOnly` 且免审批的工具 ⇒ `ok=false` / `error_code=Unknown(0)`，
      且**工具 handler 未被调用**（计数 = 0）。
- [ ] **AC-2 修复后工具真的被调用**：同一场景修复后 ⇒ 工具 handler **被调用一次**，
      `ok=true`。⇒ 这条同时证明失败点从 Step 1（layer check）前移到 Step 2 之后。
- [ ] **AC-3 `caller_layer` 的值被钉死**：coordinator 分支上，
      `tool.audit.invoked` 事件的 `meta.caller_layer` MUST 等于 `"workflow"`
      （⇒ 「能跑通」与「值是对的」分开断言，避免将来被改成 `thinking` 仍然绿灯）。
- [ ] **AC-4 审批门真的被触达**：coordinator 分支上，一个
      `force_approval_always=true` 的工具 ⇒ 审批回调**被调用**，
      回调拒绝 ⇒ 工具**未执行**且返回 `PermissionDenied`
      ⇒ 证明修复没有把审批判定绕过去。
- [ ] **AC-5 B2 的 coordinator 分支守卫**：注册表元数据在 coordinator 路径上可见
      （注册 `ReadOnly` + 免审批 ⇒ 放行；注册 `force_approval_always=true` ⇒ 被拦）
      ⇒ 补上 ADR-0092 §Verification 组 B 的 B2 行所说的缺口。
- [ ] **AC-6 负向对照实测变红**：把 `caller_layer = "workflow"` 这一行去掉
      ⇒ AC-2/AC-3/AC-4 三条用例**同时变红**；还原后全绿
      ⇒ 证明守卫有判别力，不是恒绿断言。
- [ ] **AC-7 未回归**：根 scope `ctest -LE must_realllm -j2 -E test_skill_interpreter`
      **340/340**（基线 339 + 本 change 新增 binary 1 ⇒ 340；**0 failed**）；
      examples 子 scope **51/51**；`adr_lint` ✓；
      `docs_drift_audit` **0 DRIFT 0 WARNING**；`gen-improvement-index --check` ✓（101 份）；
      `openspec validate --strict` valid。
- [ ] **AC-8 ADR-0092 的 B2 行同步**：把「走 `approval_handler_` 分支」这个限制说明
      更新为「两条分支都有守卫」（AC-5 落地后才可写）。

## Out of Scope

- **ADR-0092 §D2 的解除条件**（`ExposureAwarePolicy` 仍读 `exposure`；
  `host_callback_` 缺省仍是 `return true`）—— 独立议题，本 change 不碰。
- **`--yolo` 的作用面**（demo 白名单上的工具都带底线 ⇒ `--yolo` 无可观测作用面）
  —— 已由 `2026-12-08-yolo-turn-loop-e2e` 关闭。
- **PDK 双仓同步** —— 独立任务（`execution_policy.h` 的 fail-safe 默认值同步）。
