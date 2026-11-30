# Proposal — `model_only` 档与审批门控（1.4b3）

## Why

1. **`model_only` 档至今没有落点**：提案（`.rddf/improvements/coding-agent-tool-discovery-tiering.md`）
   定义了 4 档，其中 `model_only` =「模型可见，但执行前需门控」；1.4a/1.4b1/1.4b2 都没实现它。
2. **不能靠 `ToolCoordinator` 直接接进 harness**：`ToolCoordinator::execute` 自己发
   `tool.execution.start/end`（`src/common/tools/tool_coordinator.cpp:574,709`），而 harness 的执行回路
   （`include/agenticdsl/tools/tool_call_executor.h`）也发 ⇒ 同一 session 两份 tool 事件，
   违反 ADR-0091 §二.2.4 的单点发射纪律。该整体接线已被 ADR-0091 §七.2 登记为独立 change。
3. **但「需审批」这件事本身可以先落**：把审批做成执行回路上的**一个缝**（callback），
   默认**拒绝**（安全默认）⇒ 语义闭环，且不引入第二个 tool 事件生产者。

## What Changes

1. **`ToolExposure::kModelOnly`**（枚举末尾追加 ⇒ 既有值语义不变）：工具**进声明集**（含完整 schema，
   模型可见），但执行前必须过审批门。
2. **审批缝**：`tool_call_executor.h` 新增 `ToolApprovalGate`
   （`std::function<bool(const ToolCall&, const ToolMetadata&)>`）+ `execute_tool_calls` 的可选参数：
   - 未注入（nullptr）⇒ **默认拒绝**（`ErrorCode::PermissionDenied` + 可读 message + `tool.execution.end` 照发）
   - 注入 ⇒ 由门决定放行 / 拒绝
   - 拒绝与「未注册」**错误码不同**（`PermissionDenied` vs `ToolNotRegistered`）—— 与 `hidden` 相反：
     `model_only` 是**故意可见**的，用户需要知道「被审批拦了」。
3. **接线**：`HarnessConfig::approval_gate` → harness → `execute_tool_calls`；
   `ChatSession::set_approval_gate()` 供宿主注入。
4. **记账**：声明集结果新增 `model_only` 名单；`harness.turn.start` payload 增 `tools_model_only` 计数。

## Out of Scope

- **把 `ToolCoordinator` 接进 chat 主路径**（校验 + 审计 + 层检查）：ADR-0091 §七.2 的独立 change。
- **审批 UI / 超时策略**：由注入的门自行实现（默认门不存在 ⇒ 直接拒绝，不等待）。
- **`model_only` 的策略文件写法**：支持（`exposure: "model_only"`），但本期**不**修改任何既有工具的档位。

## Acceptance Criteria

- [ ] `model_only` 工具出现在 provider 的 `tools` 数组里（含完整 `input_schema`）。
- [ ] 未注入审批门时调用它 ⇒ `ok=false` + `error_code == PermissionDenied`，
      且 `tool.execution.end` **仍然发出**。
- [ ] 注入放行的门 ⇒ 调用**执行成功**，且门被调用**恰好 1 次**。
- [ ] 注入拒绝的门 ⇒ 调用被拒（`PermissionDenied`）。
- [ ] `harness.turn.start` payload 含 `tools_model_only` 计数且与声明集一致。
- [ ] 既有档位行为零回归（`kDirect` / `kDeferred` / `kHidden` 的既有断言全绿）。
