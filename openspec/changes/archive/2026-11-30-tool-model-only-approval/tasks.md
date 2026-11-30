# Tasks — `model_only` 档与审批门控（1.4b3）

- [x] **T1** `ToolExposure::kModelOnly`（枚举末尾追加，既有值不变）。
- [x] **T2** `tool_call_executor.h`：`ToolApprovalGate` + `execute_tool_calls` 可选门参数
      （未注入 ⇒ 默认拒绝；拒绝 ⇒ `PermissionDenied` + end 事件照发）。
- [x] **T3** `build_tool_declarations`：`kModelOnly` 进声明集 + `model_only` 名单。
- [x] **T4a** `contract/tool_approval.h`：`ToolApprovalGate` 定义（PDK 公开头只依赖 contract 头）
      + `PDK_CONTRACT_DEPS` 14 → 15 + drift-guard 断言同步。
- [x] **T4** 接线：`HarnessConfig::approval_gate` → harness；`ChatSession::set_approval_gate()`；
      `harness.turn.start` 增 `tools_model_only` 计数。
- [x] **T5** 测试：harness 层 3 例（声明可见含 schema / 默认拒绝 / 门放行且真执行 / 门拒绝）+
      执行回路层 4 例（`tests/test_tool_exposure_tiering.cpp`：默认拒绝码 = `PermissionDenied` +
      end 事件照发 / 放行时门计 1 次 / direct 工具不问门 / hidden 仍按「未注册」且不问门）；
      回归 275/275 PASS（连续 2 次）；5 守卫全绿；`openspec validate --strict` valid。
- [x] **T6** 性能：元数据扫描提到「每批次一次」（`list_metadata()` 返回整表副本，逐次调用会
      把热路径变成 O(N·K) 深拷贝）。
