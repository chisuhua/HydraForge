# Tasks：ADR-0072 D4.2 / D5 实现（TDD 5 步）

## 1. RED：先写会失败的守卫

- [ ] 1.1 新建 `tests/test_stream_end_call_sites.cpp`：
  - `RecordingRedactor`（记录 `on_stream_end` 调用次数 + 可配置 tail 返回 + 记录 `redact` 调用）;
  - 用例：**R1 正常 / R1 无 redactor(态②) / R1 被抑制(态③) / R2 / R3 正常 / R3 取消 / R4 不调 / R5**，
    每点独立断言（不是「总数 == 4」）。
- [ ] 1.2 新建 `tests/test_tool_cancel_semantics.cpp`：
  - 入口取消 ⇒ `error_code == Cancelled`、`start` 1 条 + `end` 1 条（`ok=false` / `error_code=="Cancelled"`）、
    `audit.denied` 1 条；
  - 正常路径 ⇒ `start`/`end` 各 1 条且 `end.ok=true`（取消改动零回归）。
- [ ] 1.3 跑新用例确认**全红**（并记录红的原因：`on_stream_end` 计数 0 / 取消返回 `PermissionDenied`）。

## 2. GREEN：实现

- [ ] 2.1 `src/common/tools/registry.cpp::call_tool_with_context`：工具返回后（**含 catch 之后**）
      按 design D1 调 `on_stream_end`；前置条件 = `stream_redactor != nullptr && stream_chunk`。
- [ ] 2.2 `src/modules/executor/node_executor.cpp`：
  - R2（`:190-193` 回放后）、R5（`:440-444` 回放后）、R3（终态机后，**取消分支之前**）各调用一次；
  - 抽 helper `flush_redactor_tail(...)` 避免三处重复；
  - **R4 不调**。
- [ ] 2.3 `src/common/tools/tool_coordinator.cpp`：入口取消（`:470-484`）改为
      手动发 `tool.execution.start` + `tool.execution.end(ok=false, "Cancelled")`，
      返回 `ToolResult::error(ErrorCode::Cancelled, "cancelled")`；保留 `tool.audit.denied`。
- [ ] 2.4 跑新用例确认**全绿**。

## 3. 突变体（守卫必须有判别力）

- [ ] 3.1 R1 漏调 `on_stream_end` ⇒ `test_stream_end_call_sites` 红（记录断言行）。
- [ ] 3.2 tail 不过 `redact` ⇒ tail 被拒用例红。
- [ ] 3.3 入口取消改回 `PermissionDenied` ⇒ `test_tool_cancel_semantics` 红。
- [ ] 3.4 入口取消不发 `end` ⇒ `end` 计数断言红。
- [ ] 3.5 R3 取消分支跳过 tail ⇒ 取消用例红。
- [ ] 3.6 每次突变后**还原并重跑绿**（记录在 commit message）。

## 4. 文档同步（追加订正，不改历史）

- [ ] 4.1 `docs/adr/adr-0069-tool-coordinator-hooks.md` §5：加订正注记
      「取消路径例外：`start` 在 pre-hooks 之前发射，args 为**原始值**（未生效）——因为取消意味着不进入处理」。
- [ ] 4.2 `docs/adr/adr-0068-event-emission-contract.md` 附录 A：`tool.execution.end` 的
      `error_code` 取值补 `"Cancelled"`（入口取消路径），注明发射顺序。
- [ ] 4.3 `docs/specs/dsl.md` REQ-W4-001-B：补「`on_stream_end` 四调用点」与「tail 计入 emitted/rejected」。
- [ ] 4.4 `docs/adr/adr-0072-d1-post-hook-stream-contract.md` 的 Verification 勾选已实现项；
      **ADR-0072 状态**：D4.2/D5 落地后评估是否可 `🟡 Partial` → `✅ Approved`（作者签批）。

## 5. 门禁与归档

- [ ] 5.1 `openspec validate 2026-12-12-adr0072-post-hook-stream-impl --strict` valid。
- [ ] 5.2 root `ctest -LE must_realllm` 全绿（排除既有 flaky 须写明：`test_skill_interpreter` /
      `test_temporal_agent_signal_callback` 并行 hang；两者单跑 PASS）。
- [ ] 5.3 `adr_lint` / `docs_drift_audit` / `check_adr_status_parity` / 索引 / 状态守卫全绿。
- [ ] 5.4 归档：`openspec archive`（spec delta 与归档**同 commit**）；improvement
      `adr-0072-d1-post-hook-stream-contract` → `✅ SHIPPED`；`docs/active-status.md` 计数同步。
