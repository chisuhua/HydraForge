# Design — `model_only` 档与审批门控（1.4b3）

## D0 — 门控签名的落点：`contract/tool_approval.h`

`ChatSession::set_approval_gate` 是 PDK 公开 API ⇒ 参数类型必须对 PDK 可见。故把
`ToolApprovalGate` 定义在新 contract 头 `contract/tool_approval.h`（依赖
`contract/llm_protocol.h` 的 `ToolCall` + `common/policy/execution_policy.h` 的 `ToolMetadata`，
与 `contract/tool_exposure_policy.h` 同一形态），而不是让 PDK 公开头去 include
`agenticdsl/tools/tool_call_executor.h`（后者不会被 sync 到独立 PDK 仓库 ⇒ standalone 构建断）。
`PDK_CONTRACT_DEPS` 14 → 15。

## D1 — 审批做成「缝」，不接 ToolCoordinator

`execute_tool_calls` 增一个可选 callback 参数。理由：`ToolCoordinator` 会发自己的 tool 事件
（双发违 ADR-0091 §二.2.4）；审批**本身**只需要一个布尔判定 ⇒ 用窄 callback 表达，
把「校验 + 审计 + 层检查」的完整接线留给 ADR-0091 §七.2 的独立 change。

## D2 — 默认拒绝（安全默认）

未注入门 ⇒ `model_only` 工具**不可执行**。理由：审批是**授权**动作，缺审批人时放行等于绕过治理
（与 AGENTS.md 模式 #5「默认值 fail-safe」一致：默认关，显式开启）。

## D3 — 拒绝的错误码与「未注册」不同

`model_only` 的拒绝 ⇒ `PermissionDenied`；`hidden` / 未注册 ⇒ `ToolNotRegistered`。
理由：`model_only` 是**故意对模型可见**的，模型需要知道「被审批拦下」才能改用别的路径；
而 `hidden` 必须与「未注册」同码（不可枚举，防探测）。

## D4 — 门控发生在「已注册」判断之后

判定顺序：`hidden` → `未注册` → `审批`。因此 hidden 工具不会暴露「它需要审批」这一信息。

## D5 — 计数与审计

`ToolDeclarationResult::model_only` 名单 + `harness.turn.start` 的 `tools_model_only` 计数
（payload 扩展，ADR-0068 §决策 2 允许；不新增事件主题）。

## D6 — 枚举追加位置

`ToolExposure::kModelOnly` 追加在**枚举末尾** ⇒ 既有值（kDirect/kDeferred/kHidden）的数值不变
（持久化/序列化兼容）。结构体 `ToolMetadata` 不新增字段 ⇒ PDK ABI 不受影响。

## 回滚

`kModelOnly` 枚举值保留（无害），回滚 = `execute_tool_calls` 的门控参数与 `model_only` 分类逻辑删除；
工具的 `exposure` 回到三档即可。
