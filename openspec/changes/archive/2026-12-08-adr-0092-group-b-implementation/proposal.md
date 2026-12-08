# Proposal — ADR-0092 组 B 的实施（B1 / B2 / B7）

## Why

ADR-0092 §Verification 的组 B 仍有 3 项未做，它们共同的缺陷是**同一句**：

> 工具调用送到执行层时，**注册表里的元数据没有传过去** —— 调用点现造了一份。

后果（ADR-0092 §背景已推演，不是假设）：

- 路径 3（命令侧 `fork/clone/branch`）：`fork_command.cpp:31-34` 现造 `meta`，只填
  `name`/`description`/`domain`，**不填 `category` / `approval`** ⇒ 策略看到的 `category`
  是未定义值（`ToolMetadata::category` 无默认初始化），`force_approval_always` 恒 false。
- 路径 3（`node_executor`）：`node_executor.cpp:528-530` 现造
  `ToolMetadata{name, category=Execute}`，丢掉 `approval` / `exposure` / `domain`。
- 无策略路径（`node_executor.cpp:564-568`）：**连判定都不发生**，直接 `call_tool`。

组 B 的 B3/B4/B5 已于 2026-12-08 成立；本 change 只做 **B1 / B2 / B7**。

## What Changes

1. **B1 — 命令侧传注册元数据**：`fork_command.cpp` / `branch_command.cpp` /
   `clone_command.cpp` 不再现造 `ToolMetadata`，改为**查注册表**（`list_metadata()` 按名取）。
   查不到 ⇒ **拒绝执行**并给出可读原因（D1.2）。
2. **B2 — `node_executor` 传注册元数据**：`dispatch_to_tool` 不再现造 meta，改为按
   `tool_name` 查 `tool_registry_`；查不到 ⇒ 拒绝。
3. **B7 — 无策略路径按 D6 判定**：`dispatch_to_tool` 的「无 coordinator / 无 approval_handler」
   分支不再直调，改为走 **D6 的默认策略**（见 design D2）。
4. **`ToolCategory` fail-safe 默认**（D6 的 MUST）：`ToolMetadata::category` 加默认值
   （取非 `ReadOnly`），避免「读未定义内存做安全判定」。

## Acceptance Criteria

> 逐条**带证据**才勾。

- [ ] **AC-1 B1 命令侧查注册表**：`fork/branch/clone` 的 `ToolMetadata` 来自
      `registry.list_metadata()`（不是现造）；三个命令仍正常工作（既有 `/fork` `/branch`
      `/clone` 测试全绿）。
- [ ] **AC-2 B2 node_executor 查注册表**：`dispatch_to_tool` 的 meta 来自注册表；
      用一个 `force_approval_always = true` 的 `WriteFile` 工具走分发路径，**注入
      `approval_handler`**，断言它被审批门拦住且工具 handler 未被调用。
      ⚠️ **不是** coordinator 分支：该分支因既有 `caller_layer` 缺失恒失败于 layer check
      （`parse_layer("")` 抛）⇒ 到不了审批判定，且那里的 `CHECK_THROWS` 会被 layer check
      平凡满足（判别力为零）。见 proposal「实施中发现的既有缺陷」。
- [ ] **AC-3 B7 无策略路径按 D6**：无 coordinator / 无 approval_handler 时，
      5 行判定逐格成立（`mcp:` / force / `kModelOnly` / 非 ReadOnly ⇒ 拒；
      内部 ReadOnly 且无底线 ⇒ 放行）。
- [ ] **AC-4 D6 的 MUST**：`ToolMetadata::category` 有 fail-safe 默认（非 `ReadOnly`）；
      未初始化的 meta 落 row 5 拒绝。
- [ ] **AC-5 零回归**：根 `ctest -LE must_realllm -j2 -E test_skill_interpreter` 全绿；
      examples `-LE must_realllm` 全绿；直接构造 `NodeExecutor` 的用例
      （`test_executor` / `test_stream_runtime` / `test_engine_bus_integration` /
      `test_dsl_engine_ctx_bridge` / `test_yield_node`）零回归。
- [ ] **AC-6 负向对照**：把某直接构造用例的工具改成 `WriteFile` ⇒ D6 应拒（红）；
      把 `domain` 改成 `mcp:x` ⇒ 应拒（红）。
- [ ] **AC-7 门禁**：build 零 error；`openspec validate --strict` valid；`adr_lint` ✓；
      `docs_drift_audit` 0/0；`gen-improvement-index --check` ✓。

## 非目标

- 不改 `--yolo` 定义、`CoordinatorBackend`、`AgentModePolicy`、`AgentHarness`。
- **不修** stream 分支缺 `kHidden` 闸口（ADR-0092 §后果 8 已登记为既有缺陷 ⇒ 另立项）。
- **不修** `approval_handler.h:48-49` 的注释顺序错误（ADR 裁定文档已登记 ⇒ 顺带可做，不阻塞）。
- 不做 B6（属 4.3 change 的文档面，且本轮未核）。

## 实施中发现的既有缺陷（登记，不在本 change 修）

| 缺陷 | 事实 | 为什么不在本 change 修 |
|---|---|---|
| `dispatch_to_tool` **从不设 `tool_ctx.caller_layer`** | `git show HEAD:src/modules/executor/node_executor.cpp \| grep -c caller_layer` = **0**；而 `ToolCoordinator::execute` 第一步是 `parse_layer(ctx.caller_layer)`（`tool_coordinator.cpp:682`），空串 ⇒ 抛 `std::invalid_argument` ⇒ 返回 `ErrorCode::Unknown`。⇒ **DSL `tool_call` 走 coordinator 分支时恒失败** | 与本 change 的「元数据来源」无关（是 caller_layer 的缺失）。修它会改变 DSL 路径的行为（从「恒失败」变成「可能成功」）⇒ 需要独立的回归面评估与守卫，混进来会让本 change 的责任边界失焦。⚠️ **影响本 change 的 B2 验证方式**：见下 |
| B2 的验证只能用 `approval_handler_` 分支 | 因上一行，`set_tool_coordinator` 的 DSL 路径无法作为「元数据来自注册表」的证据（它先在 layer check 就失败） | 已在 `test_dispatch_metadata_from_registry` 的 B2 用例改用 `approval_handler_` 分支（同样会读 meta，且能真正触达审批判定） |


## 生产路径的行为翻转（review 后补登记）

`dispatch_to_tool` 的 **`approval_handler_` 分支**（引擎默认路径：`engine.cpp:109-113`
恒注入 `ApprovalHandler`）此前用**现造**的 `ToolMetadata{name, category=Execute}` ⇒
`AgentModePolicy::can_skip`（`ReadOnly && !force`）**恒 false** ⇒ 回调必被调用。
本 change 改用真实 category 后，`ReadOnly` 工具会命中 `can_skip` ⇒ **不再经过审批回调**。

- **这是 ADR-0092 D1.1 授权的语义**（审批判据必须看到真实元数据），不是副作用。
- **影响**：宿主若注入了「拒绝型 / 审计型」回调，`ReadOnly` 工具从此绕过它。
- **守卫**：`test_dispatch_metadata_from_registry` 的 B2 用例用 `WriteFile + force`
  （`can_skip` 为 false）钉住「需要审批的仍被拦」；`ReadOnly` 的放行由
  `FailClosedReadonlyPolicy` 的 row 4 覆盖（两条路径同宽，ADR-0092 D6 已论证）。
- ⚠️ **未加**「回调计数从 1 变 0」的专项探针 —— 若将来需要，属独立 change。
