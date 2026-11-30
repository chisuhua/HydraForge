# Tasks — 工具暴露度分层（1.4a）

> TDD 5 步：RED（写失败测试）→ GREEN（最小实现）→ REFACTOR → 回归 → 收口。

## P0 — 元数据（零破坏）

- [x] **T0.1** 基线快照：`git diff -U0` 证明既有 `ToolMetadata{` 初始化点零改动；`grep -rn "req.tools ="` 命中集固定。
- [x] **T0.2** `src/common/policy/execution_policy.h`：结构体**末尾**追加
      `enum class ToolExposure { kDirect, kDeferred, kHidden };`（放 struct 前）+ 字段
      `ToolExposure exposure = ToolExposure::kDirect;`。
- [x] **T0.3** 验证零破坏：全量构建 exit 0，且 T0.1 的两个基线值与改动后**完全一致**。

## P1 — 声明集唯一入口（RED → GREEN）

- [x] **T1.1** 新建 `tests/test_tool_exposure_tiering.cpp`，先写 8 个失败用例（见 design.md §测试策略）。
- [x] **T1.2** 新建 `include/agenticdsl/tools/tool_declarations.h`：
      `ToolIndexEntry` / `ToolDeclarationResult` / `build_tool_declarations(...)`。
      `kDirect` → declared（复用 `build_tool_specs` 的 `to_spec` 语义，含 degraded 回报）；
      `kDeferred` → index（name + description，**无 schema**）；`kHidden` → hidden（不外泄）。
- [x] **T1.3** `tests/CMakeLists.txt` 注册新测试 binary（GLOB 已覆盖则确认）。

## P2 — 两条路径接线

- [x] **T2.1** `pdk/chat_session/src/agent_harness.cpp`：改用 `build_tool_declarations(..., strict=true)`；
      `req.tools = result.declared`；`missing` 非空 ⇒ 既有可读错误路径不变。
- [x] **T2.2** `pdk/loop_agent/src/pdk_entry.cpp`：改用同一入口（`strict=false`），WARN 语义不变。
- [x] **T2.3** 守卫测试：`declared` 名字序列在「全 direct」时与基线逐项相等。

## P3 — hidden 双闸口

- [x] **T3.1** `include/agenticdsl/tools/tool_call_executor.h`：执行前查 `ToolMetadata::exposure`，
      `kHidden` ⇒ `ok=false` + `ToolNotRegistered` + `tool.execution.end` 照发。
- [x] **T3.2** `src/modules/executor/node_executor.cpp`（`has_tool` 检查之后）：同判定同错误码，
      不引入未捕获异常（走既有 `handle_tool_errors`）。
- [x] **T3.3** 测试：hidden 按名调用两路径各自拒绝；`tool.execution.end` 带 `error_code`。

## P4 — 可见性计数

- [x] **T4.1** `agent_harness.cpp`：`harness.turn.start` payload 追加
      `tools_declared` / `tools_deferred` / `tools_hidden`。
- [x] **T4.2** 测试：三计数与同一轮声明集一致；**不新增事件主题**（断言无新主题名出现在总线）。

## P5 — 回归与收口（T5.4/T5.5 随提交完成）

- [x] **T5.1** `cmake --build build-test -j6` exit 0 / 0 error。
- [x] **T5.2** `ctest -LE must_realllm -j2 -E test_skill_interpreter` 全绿（273 + 新增）。
- [x] **T5.3** 5 个守卫脚本全绿（known-defects / improvement-index `--check` / adr_lint /
      docs_drift_audit / httplib 宏）。
- [x] **T5.4** 回填 `.rddf/improvements/coding-agent-tool-discovery-tiering.md` 的实施记录
      （含 Metis/Oracle 结论、AC 重写、Out of Scope）。
- [x] **T5.5** 独立 commit（`[Reverse Indicator]` 5 字段）。
