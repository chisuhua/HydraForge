# Design — tool.execution 事件的 payload 键位统一

## D0. 事实基线（2026-12-10 实测，可复跑）

```bash
# agent 回路：session_id 在 args
sed -n '360,380p' include/agenticdsl/tools/tool_call_executor.h
# Coordinator：session_id 在 meta（update 事件）
sed -n '740,770p' src/common/tools/tool_coordinator.cpp
# 两个消费方各读一侧
sed -n '86,92p' src/common/observability/otel_exporter.cpp    # 读 args
sed -n '171,178p' src/core/session_writer.cpp                   # 读 meta
```

**事件族边界**：`context.compact.*` / `session.*` / `llm.*` 等**其他事件族**的 `session_id` 仍在 args
（`context_compactor.cpp:82` 等）⇒ **本工作项只管 `tool.execution.{start,end,update}` 三个事件**，
不动其他族（动了就超出工作项 ① 的范围）。

## D1. 唯一位置 = **meta**

| 方案 | 结论 | 理由 |
|---|---|---|
| **A. 归一到 `meta`** | ✅ **采纳** | ① 回到 **ADR-0068 §决策 4 的字面口径**（`session_id ∈ meta`）—— 不是新造第三套；② `meta` 的既有语义就是「trace_id / session_id / debug 上下文」（`event_builder.h:3`）；③ 改动集中在 **agent 回路**（coordinator 三处本来就是 meta）；④ 只有一个消费方要改（`otel_exporter`） |
| B. 归一到 `args` | ❌ 否决 | 与已签批的 §决策 4 **正面冲突**（该决策明文 `session_id ∈ meta`）⇒ 要改就得走 ADR 取代流程；且要改两个消费方（`session_writer` + `otel_exporter`） |
| C. 两位置并存但统一缺省语义 | ❌ 否决 | 提案明写「只统一 `.update` 会造出**新的**不一致」；留两位置则消费方仍要认两套规则 —— **这正是本次要消除的成本** |

## D2. 唯一缺省语义 = **空则省略键**

- 「总是写、可为空串」与「空则省略键」在**消费方**语义上等价
  （`session_writer` 用 `value("session_id", std::string{})` ⇒ 缺席与空串都得到空串）⇒ 选哪个都不破坏既有订阅方。
- 选「**空则省略键**」：键缺席明确表达「**没有** session」，空串表达「session 是空串」—— 二者语义不同，
  不该用同一个值。agent 回路本来就是这个语义 ⇒ 归一时**少改一处**。
- ⚠️ 因此 Coordinator 侧的「总是写、可为空串」要改成「空则省略」。

## D3. 改动点（4 处）

| # | 文件 | 改什么 |
|---|---|---|
| 1 | `include/agenticdsl/tools/tool_call_executor.h` 的 `detail::emit_tool_event` | `session_id` 从 **args** 移到 **meta**（给 helper 加 meta 参数）；start / end / update **三个调用点自动统一** |
| 2 | `src/common/tools/tool_coordinator.cpp` 的 `emit_tool_execution_event` | meta 里 `session_id` **空则省略键**（start / end / update 共用此 helper ⇒ 三处统一） |
| 3 | `src/common/observability/otel_exporter.cpp` | **按事件族分流**（⚠️ 实测修正，原设计写「全局改读 meta」是错的）：<br>· `tool.execution.*` ⇒ **只**读 `payload.meta["session_id"]`，**不留 args 回退**（回退会掩盖归一失败）<br>· 其他族（`llm.*` / `session.*` / `context.compact.*` …）⇒ 仍读 args（不在本工作项范围） |
| 4 | `docs/adr/adr-0068-event-emission-contract.md` 附录 A | payload 栏写明「唯一位置 = meta；空则省略键」；「两位置偏差」登记改为「**已归一**」 |

## D4. 回归面核对（提案要求「既有订阅方的解析路径必须一并核对」）

| 订阅方 | 读什么 | 受影响？ |
|---|---|---|
| `otel_exporter` | `payload.data["session_id"]`（args）；**但它消费多个族** —— `llm.response` 等的 `session_id` 也在 args | ⚠️ **要改**（改动点 3：按族分流；`tool.execution.*` 改读 meta，其他族留 args ⇒ **既有 `llm.response` 用例零改动**） |
| `session_writer` | `payload.meta["session_id"]`（meta） | ✅ 不受影响（已是 meta；缺席与空串等价） |
| TUI `event_handler.cpp` | update 的 `tool` / `chunk` / `seq` | ✅ 不读 session_id |
| `json_event_handler` | start / end 的载荷 | ✅ 不读 session_id |
| `docs/specs/dsl.md` 的矩阵 | 「两位置」描述 | ⚠️ 文字要同步 |

## D5. 守卫（载荷形状必须可机判）

`scripts/check-tool-event-payload.sh`：
① `tool.execution.{start,end,update}` 的**发射点**里，`session_id` **不得**出现在 args；
② meta 里 `session_id` 的构造 MUST 带「空则省略」语义；
③ `otel_exporter` **不得**再读 `payload.data["session_id"]`（防 args 回退复活）。
**突变体自检**：把 agent 回路的 session_id 放回 args ⇒ ① 红。

## D5.1 守卫的「不留回退」如何表达

「不留 args 回退」**只对 `tool.execution.*` 成立** ⇒ 守卫的判据 ③ MUST 按族限定：
`otel_exporter` **不得**对 `tool.execution.*` 读 `payload.data["session_id"]`；
其他族读 args 是**正确**的，不得被守卫误判。

## D6. 边界（不做）

- 不改其他事件族的 `session_id` 位置（D0）。
- 不改 `request_id` / `trace_id`。
- 不改事件命名。
