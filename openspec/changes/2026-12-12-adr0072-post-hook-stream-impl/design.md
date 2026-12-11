# Design：ADR-0072 D4.2 / D5 的实现设计

> 依据：`docs/adr/adr-0072-d1-post-hook-stream-contract.md`（✅ Approved 2026-12-12）。
> 本文件只记录**实现层裁决**（ADR 明确把「`start` 次序」与「carry 隔离」归口实现 change）。

## D1 — R1 的 `on_stream_end` 落点：在 `call_tool_with_context`，不改任何公开布局

**做法**：`ToolRegistry::call_tool_with_context`（`src/common/tools/registry.cpp:216-246`）在**工具返回之后**
（含异常路径）调用 `ctx.stream_redactor->on_stream_end(tail, rc)`，tail 再过一次 `redact`：

```cpp
// 采样：ctx.stream_redactor / ctx.stream_chunk / ctx.stream_counters 都是**原始**（未包裹）的，
// 因此 tail 外发不会二次计数/二次 redact。
if (ctx.stream_redactor != nullptr && ctx.stream_chunk) {
    RedactionContext rc{name, sensitivity.sensitive, sensitivity.basis};
    std::string tail;
    if (ctx.stream_redactor->on_stream_end(tail, rc) && !tail.empty()) {
        std::string piece = std::move(tail);
        if (ctx.stream_redactor->redact(piece, rc)) {
            if (ctx.stream_counters) ctx.stream_counters->emitted.fetch_add(1);
            ctx.stream_chunk(std::move(piece));      // 原始回调（未包裹）
        } else if (ctx.stream_counters) {
            ctx.stream_counters->rejected.fetch_add(1);
        }
    }
}
```

**为什么不是「给 `apply_stream_gate` 加结束回调」**：那需要把回调塞进 `ToolCallContext` ⇒
ADR D2/D3 明确禁止新增字段；而 `call_tool_with_context` 本身持有原始 `ctx` 与 gated ctx，**不需要新状态**。

**前置条件**（ADR D5）：`redactor == nullptr`（态 ②/③）或 `stream_chunk` 为空（无消费者）⇒ **不调**。

**异常路径**：工具抛异常时也调（ADR D5 的 R1「正常/失败」）——把调用放在 `try/catch` **之后**。

**时序**：`on_stream_end` 在工具返回后、`tool.execution.end` 前（`end` 由 `ToolCoordinator` 的
`ExecutionEndGuard` 发射；`call_tool_with_context` 返回后才会走到 end）✅ 与 ADR D5 一致。

## D2 — 入口取消：手动发 `start` + `end`（不移动正常路径次序）

**现状**：`ToolCoordinator::execute` 在 `:470-484` 检查 `token.stop_requested()` ⇒ 只发 `audit.denied`，
返回 `PermissionDenied`，**无 `start`/`end`**。

**裁决（ADR D4.2 归口）**：保留该检查**原位**（pre-hooks 之前），但**手动**发射 `start` + `end`：

```cpp
if (token.stop_requested()) {
    const auto request_id = generate_request_id();          // 需要提前生成
    emit_tool_execution_event(bus_, "tool.execution.start", ..., /*ok=*/true, 0);
    if (bus_) { bus_->emit(audit.denied ...); }
    emit_tool_execution_event(bus_, "tool.execution.end", ..., /*ok=*/false, 0, "Cancelled");
    return ToolResult::error(ErrorCode::Cancelled, "cancelled");
}
```

**与 ADR-0069 §5 的冲突及取舍**：ADR-0069 §5 规定「`start` 发射点 = pre_hooks 之后（**含最终生效 args**）」，
而取消发生在 pre-hooks **之前** ⇒ 本路径的 `start` 携带**原始 args**（未经 hook）。
**取舍理由**：取消意味着**不进入处理**，此时跑 pre-hook 既无意义也可能有副作用；把 `start` 前移到
取消点且 args 用原始值，比「为满足次序而在取消时跑一遍 hook」代价更小、语义更直白。
⇒ **同步在 ADR-0069 §5 加订正注记**（「取消路径例外：`start` 在 pre-hooks 之前发射，args 为原始值」），
不改其正常路径决策。

**为什么不把取消检查移到 start 之后**：那会让 pre-hook 在取消时执行（副作用），且 start payload 的
args 仍不是「最终生效值」（pre-hook 可能 ModifyArgs），语义反而更混乱。

## D3 — `node_executor` 三处（R2 / R3 / R5）

| 调用点 | 位置 | 时机 | 备注 |
|---|---|---|---|
| **R2** P3 `dsl_call` 回放 | `node_executor.cpp:190-193` 回放循环后 | `sink.close` 前 | 只在 `stream_redactor_ != nullptr` 时调 |
| **R3** P3 真流式 | 终态机后 | `sink.close` 前 | **成功 / 失败 / 取消**三条路径都要调（ADR D5） |
| **R5** P2 `tool_call` V1 回放 | `:440-444` 循环后 | `sink.close` 前 | 同 R2 |
| **R4** 编码器尾帧 | `:296-301` | — | **不调**（编码器 carry ≠ redactor carry） |

统一 helper（`node_executor` 内部匿名函数）：
```cpp
void flush_redactor_tail(IStreamRedactor* r, const RedactionContext& rc,
                         IStreamHandle* sink, StreamGateCounters* counters,
                         const std::function<void(std::string)>& push);
```
⚠️ **R3 的取消路径**：`LlmStreamOutcome.cancelled` 分支在 `:262-273` 直接 `close(error)` + throw ⇒
tail 的落点必须在**该分支之前**（否则取消会跳过 tail）。裁决：在 R3 的「终态机结束」处统一 flush，
再按终态 close。

## D4 — 守卫设计

**`tests/test_stream_end_call_sites.cpp`**（新 binary）：

| 用例 | 判别点 |
|---|---|
| R1（registry 层） | `RecordingRedactor.on_stream_end_calls == 1`；tail 通过 ⇒ `emitted+1`；tail 被拒 ⇒ `rejected+1` |
| R1 无 redactor（态②） | `on_stream_end_calls == 0` |
| R1 被抑制（态③） | `on_stream_end_calls == 0` |
| R2（P3 回放） | 调用 1 次 |
| R3（P3 真流式，正常） | 调用 1 次 |
| R3（P3 真流式，取消） | 调用 1 次（**不得被取消分支短路**） |
| R4（编码器尾帧） | 不调（`on_stream_end_calls` 计数不因尾帧增加） |
| R5（P2 回放） | 调用 1 次 |

**`tests/test_tool_cancel_semantics.cpp`**（新 binary）：

| 用例 | 判别点 |
|---|---|
| 入口取消 | `error_code == Cancelled`；`start` 1 条 + `end` 1 条（`end.ok=false`，`error_code=="Cancelled"`）；`audit.denied` 1 条 |
| 正常路径 | 取消语义不影响正常 `start`/`end`（各 1 条，`end.ok=true`） |

**突变体**（手工实测，写进 tasks）：
1. R1 漏调 ⇒ 用例 1 红；
2. tail 不过 `redact` ⇒ 用例 1 的 `rejected` 断言红；
3. 入口取消改回 `PermissionDenied` ⇒ 用例 1 红；
4. 入口取消不发 `end` ⇒ `end` 计数断言红；
5. R3 取消分支跳过 tail ⇒ 取消用例红。

## D5 — carry 的 per-call 隔离（ADR D5 归口）

**本 change 不实现 carry 隔离机制**：接口（`redact` / `on_stream_end`）没有 per-call 状态键，
最小实现无 carry ⇒ `on_stream_end` 恒返回 `false`（无 tail），本 change 的守卫用
`RecordingRedactor`（测试内实现，按调用持有 carry）验证「调用点与 tail 处理」。
**真正的跨块 carry（带状态）** 需接口评审（ADR D5 已注明），**另开 change**。

## 回滚路径

1. revert `registry.cpp` / `tool_coordinator.cpp` / `node_executor.cpp` 三处改动；
2. revert 两个新测试文件与 CMake 注册；
3. revert ADR-0069 §5 的订正注记与 spec delta；
4. **不可回滚**：ADR-0072（✅ Approved）的 D4.2/D5 决策文字 —— 回滚实现不撤销契约，ADR 状态回到 🟡 Partial 的事实不变。

## 风险

- **R3 取消路径**：若 tail flush 放在取消分支之后，取消会静默跳过 tail（已用突变体钉住）。
- **双重计数**：tail 若误走 `gated.stream_chunk` 会二次 `redact` + 误加 `offered`（本设计走原始回调规避）。
- **入口取消的 start args**：与 ADR-0069 §5 字面不一致，已用订正注记显式记录。
