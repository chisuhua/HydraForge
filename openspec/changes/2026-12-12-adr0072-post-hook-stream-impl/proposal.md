# 提案：落地 ADR-0072 D4.2 / D5（入口取消规范化 + `on_stream_end` 逐调用点义务）

## Why

ADR-0072 的补充决策（`docs/adr/adr-0072-d1-post-hook-stream-contract.md`，2026-12-12 签批 ✅）把 §D7 的两件事
各给了定论，但其中两项是**目标契约、当前未实现**：

| # | 缺口 | as-built 证据 |
|---|---|---|
| 1 | **入口取消**返回 `PermissionDenied`（不是 `Cancelled`），且**不发** `tool.execution.start` / `end` | `src/common/tools/tool_coordinator.cpp:470-484` |
| 2 | **`on_stream_end` 全仓零生产调用点**，最小实现直接返回 `false`；而生效 spec 已要求「redactor 自己的 carry MUST 由 `on_stream_end` 交出并过闸后发出（或丢弃）」 | `include/agenticdsl/contract/i_stream_redactor.h:56-66`；`src/common/utils/stream_redactor.cpp:33-35`；`openspec/specs/stream-redaction-gate/spec.md:103` |

第 2 项的后果：跨块敏感词（被切成两半的 token）在流结束时**没有任何一处**被交出去过闸 ⇒
「流终止语义」在实现上仍是 vacuous，ADR-0072 只能停在 🟡 Partial。

## What Changes

1. **`on_stream_end` 的四个 MUST 调用点**（ADR D5 矩阵）：
   - **R1**（P1 实时 push，`ToolRegistry::call_tool_with_context`）：工具返回后、`tool.execution.end` 前；
   - **R2**（P3 `dsl_call` 回放）、**R3**（P3 真流式）、**R5**（P2 V1 回放）：各自在 `sink.close` 前；
   - **R4**（P3 编码器尾帧）**不调**（那是编码器 carry，不是 redactor carry）；
   - 统一前置条件：**仅当该点确实调用过 `redact`**；
   - tail 处理：返回 `true` ⇒ 再过一次 `redact`，通过则作为最后一帧外发（`emitted+1`），被拒则 `rejected+1` 丢弃。
2. **入口取消规范化**：`ToolCoordinator::execute` 的入口取消
   - 返回 `ToolResult{ok=false, error_code=Cancelled}`（不再 `PermissionDenied`）；
   - `tool.execution.start` / `end` **成对发射**（`end.ok=false`, `error_code="Cancelled"`），保留 `tool.audit.denied`。
3. **守卫**：上述两条各有测试；`on_stream_end` 按矩阵每点恰好一次（含 tail 计数一致性）。

## Out of Scope（明确不做）

- **执行中取消**：`call_tool_with_context` 无 `token` ⇒ 需 PDK 契约变更，另开 ADR。
- **P2 回放的流审计盲区**（回放不计 `offered`、`end` 不反映回放）：ADR D4.1 已登记为已知缺口，不在本 change。
- **`ToolResult` / `ToolCallContext` 布局变更**：ADR D2/D3 明确禁止。
- **`suppressed` 路径调 `on_stream_end`**：无 redactor 可调，明确禁止。

## Acceptance Criteria

- [ ] **入口取消**：`error_code == Cancelled` 且 `start`/`end` 各 1 条（`end.error_code == "Cancelled"`），
      `tool.audit.denied` 仍发射；有一个会**变红**的突变体（改回 `PermissionDenied` / 不发 `end`）。
- [ ] **`on_stream_end` 四个 MUST 点各调一次**：P1 正常、P2 回放、P3 回放、P3 真流式（正常）；
      R4 与 `suppressed` 路径**不调**；每个点有独立断言（不是「总数 == 4」）。
- [ ] **tail 语义**：`on_stream_end` 返回 `true` 时，tail 过 `redact` 后作为最后一帧外发且 `emitted+1`；
      被拒则 `rejected+1` 且不外发。有正/负两个用例。
- [ ] **空 counters / 无 redactor** 时不得误调 `on_stream_end`（ADR D2 五态中的 ②/③）。
- [ ] 门禁零回归：root `ctest -LE must_realllm` 全绿（排除既有 flaky 时须在记录中写明）；
      `adr_lint` / `docs_drift_audit` / `check_adr_status_parity` / 索引 / 状态守卫全绿。
- [ ] `openspec validate --strict` valid；spec delta 为 **MODIFIED** 且逐字保留既有 Scenario 名。
- [ ] ADR-0069 §5（`start` 发射点语义）与 ADR-0068 附录 A（`end.error_code`）各加一行**订正注记**（不改历史）。
