# loop-subengine-policy-audit-v2-v4-closure — Design

- **change**: `loop-subengine-policy-audit-v2-v4-closure`（ADR-0097 V2/V3/V4 证据缺口 + D8 判别力实验）
- **日期**: 2026-12-25
- **角色**: builder（rdd-builder P1）
- **上游**: `.rddf/improvements/loop-subengine-policy-audit-v2-v4-closure.md`（5 段 + metis 结论）
- **架构依据**: ADR-0097（✅ 2026-12-21）· ADR-0092（审批判据归属）· ADR-0023 v1.1（`meta.error_code`）· ADR-0068（事件族）
- **范围裁决（planner 2026-12-24）**: (a) 测试构造真实父子引擎嵌套链验证父拒绝⇒子拒绝；生产 `loop/*` 不新增父策略通道（(b) 另立 ADR/change，本 change 不做）

## 1. 目标与范围

把 E3 留下的三条证据缺口（V2 错误码端到端 / V3 真实嵌套与并发 / V4 实际 loop 路径审计可断言）与 D8 三项判别力实验补齐，使 ADR-0097 V2/V3/V4 可由机判证据经 architect 复审收口。

本 change 只做 AC-1..AC-4（builder 范围）；AC-5 为 architect 收口项（builder 只登记待办）。
不改 ADR-0097 D1–D5 决策语义；不开放宿主工具转发；不恢复 `auto-approve` / `inherit` / `uncensored`；不改全局 `DSLEngine` 默认 auto-approve（`src/core/engine.cpp:468-474`）。

## 2. 现状（as-built，2026-12-25）

- **错误码折叠两处**：`run_execute_plan`（`pdk/loop_agent/src/pdk_entry.cpp:552-554`）与 `loop/run`（`:1243`）对子引擎失败一律写 `"Unknown"`，不读 `ExecutionResult.error_code`。
  上游链路已通（E3 落地）：`execution_session.cpp:358` 用 `map_denial_to_error_code(ToolCallDeniedError::reason())` 落 `error_code` → `topo_scheduler.cpp:287` 透传 → `engine` `ExecutionResult.error_code`。
  `loop/meta_loop`（`:751-757`）已按 `result.error_code` 透传（不动）。
- **harness 三层已就位（只需被喂到精确码）**：`ToolCoordinator` 经 `extract_error_fields`（`src/core/types/tool_result.h:171`）读工具 JSON 顶层 `error_code` → `ToolResult.meta.error_code` → `tool.execution.end` args.error_code（`tool_coordinator.cpp:556`）与 `tool.audit.completed` args/meta.error_code（`:877-888`）。
  ⇒ AC-1 产品侧只需修 `pdk_entry.cpp` 两处折叠；E2E 断言走现有 harness 事件面。
- **审计 sink 父侧不可读**：`apply_loop_subengine_contract`（`:236-249`）每次调用新建匿名 `std::make_shared<InMemoryAuditSink>()`（`:245`）并丢弃 ⇒ loop 路径的审计记录无人能读；只有 seam 单测（`tests/test_subengine_security_defaults.cpp` 手工 `shared_ptr` 注入）能断言。
- **`LoopScopeBinding`**（`:203-216`）= 每次调用从 `ToolCallContext` 取 `resolver` / `token` / `scope_hit`；无审计 sink 通道。
- **T16/T19 非真实嵌套**：`tests/test_subengine_policy_matrix.cpp:382-412` / `:496-529` 在**单个** `NodeExecutor` 上设 `SubEngineRuntimeContext` 的 origin 标签冒充嵌套（无父子 `DSLEngine`）；T18（`:446-494`）是 4 个独立 executor + `thread::join()`，无 barrier、无超时、无总耗时上限。
- **去重 memo 非并发安全**：`node_executor.cpp:833-846` 先锁内读 `decided` 释放锁，之后在锁外调审批（`:915`）→ 两线程可同时通过检查 ⇒ 并行同 `tool_call_id` 可能询问两次；`audit_tool_call`（`:1024-1044`）同样是 check-then-act。

## 3. 架构决策

### D1 — 错误码透传单点（AC-1）

`pdk/loop_agent/src/pdk_entry.cpp` 增一个 file-static helper：

```cpp
static std::string child_result_error_code(const ::agenticdsl::ExecutionResult& r) {
    if (r.success) return "";                       // 调用方写 nullptr
    if (r.error_code.has_value())
        return ::agenticdsl::detail::error_code_to_string(*r.error_code);
    return "Unknown";                               // 仅 error_code == nullopt 时合法
}
```

- `run_execute_plan`（`:549-560`）与 `loop/run`（`:1240-1244`）把 `"Unknown"` 硬编码改为 `child_result_error_code(result)`；
- **不改**早退路径：provider 未配置（`:509-510`）、参数非法、`catch(e)`（`:562` / `:1278`）保持既有码；
- `loop/meta_loop` 不动；`pdk_entry.cpp` 其余 `Unknown` 不动；
- 迁移清单（开工第一步落盘，写入验收报告）：既有 `Unknown` 断言的 loop/子引擎相关命中
  = `examples/pdk_chat_demo/tests/test_loop_agent_plugin.cpp:357`（execute_plan 无 provider 早退路径，不改 ⇒ 保持）
  + `test_meta_loop_bridge.cpp:588/644`（meta_loop，不改）；其余命中（`tests/test_tool_result.cpp` / `test_simple_orchestrator.cpp`）与 loop 无关。

### D2 — 父侧可读审计 sink 通道（AC-3）

- 在 `ToolCallContext`（`src/common/policy/execution_policy.h`，发布面 `common/policy/execution_policy.h`）追加 **additive** 可选字段：
  `std::shared_ptr<IAuditSink> subengine_audit_sink;`（前置声明 `class IAuditSink;`，不 include 内部头）。
  - **非空** ⇒ loop 工具**必须**把它作为子引擎的 sink（不新建）；**空** ⇒ 按调用新建 `InMemoryAuditSink`（现状语义，仅生命周期延到调用结束）。
  - 所有权：`shared_ptr` 共享；**按 invocation 隔离**由调用方负责（每次调用建一个新 sink）。
  - ABI 判定（如实，不粉饰）：追加成员改变 `sizeof(ToolCallContext)` ⇒ **发布面二进制 ABI breaking**（源码兼容）。按 E3 的 AC-E3-9 做法落 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`（结论写 `breaking`）；`tests/test_sync_pdk_contract.sh` 的 17 头清单不变（无新增发布头）。
- `LoopScopeBinding` 增 `std::shared_ptr<::agenticdsl::IAuditSink> audit_sink;`，`binding_from_tool_context` 从 `ctx.subengine_audit_sink` 取。
- `apply_loop_subengine_contract(child, parent_tool, kind, binding)`：`contract.audit_sink = binding.audit_sink ? binding.audit_sink : std::make_shared<InMemoryAuditSink>()`；三处装配点（`:526` / `:721` / `:1130`）传入 `binding`。
- **审计明细不进模型可见 JSON**：工具返回 JSON 不加任何审计字段。
- `FailingSink` seam = 同一个字段：调用方传一个 `record()` 恒 `false` 的 `IAuditSink` 子类 ⇒ 走 `node_executor.cpp` 既有 fail-closed 分支（`audit_write_failed`，工具不执行）。

### D3 — 真实父子引擎嵌套链（AC-2 前半）

测试用**真** `DSLEngine` 构父子两层（不用单个 `NodeExecutor` + origin 标签）：

- 父引擎：`from_markdown` 的图含一个 `tool_call` 调 `probe/child`（父 registry 注册，`ToolCategory::Execute`，需审批）；
- `probe/child` 的 lambda 里建子引擎（`from_markdown`），子引擎注册 `sub/tool`（需审批，`Execute`），对子引擎 `apply_subengine_contract`：
  `tool_face=isolated`、`approval_mode=inherit_parent_policy`、`policy=<父同款策略共享>`、`transport=<共享回调>`、`audit_sink=<父持有的 shared_ptr<InMemoryAuditSink>>`、`origin={parent_tool:"loop/run", subengine_kind:"nested-child", run_scope_id:"trace-nested"}`；
- 父引擎同样 `apply_subengine_contract`（同一共享 policy / transport / sink），`origin={parent_tool:"loop/probe", subengine_kind:"parent", ...}`；
- 断言：父被拒后子内 `sub/tool` 也被拒（`sub/tool` 调用计数 0）；两条审计 `caller_source` 逐层可辨（`loop/probe:parent` vs `loop/run:nested-child`）；审批询问次数 == 1（同一链共用一次询问）；无死锁。

### D4 — 确定性并发 + 原子去重（AC-2 后半）

现状 memo 是 check-then-act（`node_executor.cpp:833-846` / `:1024-1044`）⇒ 并发同 `tool_call_id` 可询问两次。设计：

- `subengine_memo_` 条目加三态：`in_flight` / `decided`（`decided` 已有）+ 一个 `std::condition_variable subengine_memo_cv_`；
- `dispatch_to_tool` 进入审批前**持锁**判定：`decided` ⇒ 用缓存结论（现状）；`in_flight` ⇒ 等 cv 到 `decided`（`wait_for` 上限 = 审批超时 + 余量），醒来按结论走；无条目 ⇒ 置 `in_flight`，释放锁后照现状调审批，结束时持锁写 `decided` + `notify_all`；
- `audit_tool_call` 的去重同理改为「持锁占位（`audit_in_flight` / `audit_done`）→ 写记录 → 持锁置 `audit_done` + notify」，等待方复用同一 `audit_done` 结论（不得重复写记录）；
- 改的是 `src/modules/executor/node_executor.{h,cpp}`（improvement 的「预计不改」在此处**被 AC-2 的并发询问/审计计数断言迫使放宽**，如实记入验收报告）；
- 测试：两线程用 `std::barrier`（或 `std::latch`）对齐进入同一 `NodeExecutor` 同一 `node_path`（同 `tool_call_id`）；`contract.approval_timeout_ms`（传 `ApprovalHandler` 的 timeout）设 ≤200ms；`steady_clock` 总耗时断言 < 5s；断言 `asks == 1`、`audit == 1`；无 `sleep` 轮询。

### D5 — 测试落点

| AC | 载体 |
|---|---|
| AC-1 | `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp`（**新**，带 `LOOP_AGENT_SO_PATH` 的 `tools/CMakeLists.txt` 条目；`execute_tool_calls` + `InMemoryBus` 读 `tool.execution.end` / `tool.audit.completed`；`outcome.result.meta.error_code` + tool message 文本）；`loop/run` 的自定义 `loop_type` 用临时 `HYDRAFORGE_LOOP_DIR`（既有 `TempLoopDir` 同款） |
| AC-2 | `tests/test_subengine_policy_matrix.cpp` 新增 SECTION（真父子链、barrier 并发）；仍走 core 树 ctest |
| AC-3 | `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp` 或同目录新用例（真实 `loop/run` / `loop/execute_plan` 经 `call_tool_with_context` + `ctx.subengine_audit_sink`），断言 5 字段齐备 / 无 bus 仍审计 / FailingSink fail-closed / JSON 无审计明细 |
| AC-4 | 验收报告 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-verify.md` 的判别力实验节 + `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md` |

## 4. 风险与回滚

- **风险**：① `ToolCallContext` 追加字段 ⇒ 发布面 ABI breaking（如实记录，AC-4 的 `test_sync_pdk_contract.sh` 清单不变）；② 错误码精确化可能打破既有 `Unknown` 断言（迁移清单已列，D1 只改两处）；③ 并发去重改 `node_executor` 若实现不当会死锁（`wait_for` 有上限 + 不在持锁时调审批）；④ 新 E2E 需要加载 `libLoopAgent.so`（examples 树测试，`ctest -LE must_realllm` 覆盖）。
- **回滚**：只退到更严格的一侧（保留 `PermissionDenied` / 保留 fail-closed）；不恢复 auto-approve / inherit / `uncensored`；D2 的 sink 通道为空即旧行为。
