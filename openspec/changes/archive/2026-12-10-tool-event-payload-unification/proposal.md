# Proposal — tool.execution 事件的 payload 键位统一（工作项 ①）

> 来源：[`.rddf/improvements/tool-execution-event-contract-unification.md`](../../../.rddf/improvements/tool-execution-event-contract-unification.md)
> **工作项 ①**（三个独立工作项中的第一个 —— 不得与 ②/③ 合并：owner 与验收面都不同）。
> 父决策：[ADR-0068](../../../docs/adr/adr-0068-event-emission-contract.md) §决策 4（`session_id ∈ meta`）。

## Why

**现状（2026-12-10 实测）**：`session_id` 在 `tool.execution.*` 事件里有**两个位置**：

| 发射方 | `session_id` 位置 | 缺省语义 |
|---|---|---|
| Coordinator（DSL + coordinator 路径） | **meta** | **总是写、可为空串** |
| agent 回路（`tool_call_executor.h`） | **args** | **空则省略键** |

⇒ 两个消费方**各读一侧**，谁都得知道两套规则：

| 消费方 | 读哪一侧 | 证据 |
|---|---|---|
| `otel_exporter` | **args** | `otel_exporter.cpp:88-89` 读 `payload.data["session_id"]` |
| `session_writer` | **meta** | `session_writer.cpp:173-174` 读 `payload.meta["session_id"]` |

且 agent 回路的形态**偏离** ADR-0068 §决策 4（该决策规定 `session_id ∈ meta`）⇒
它在 ADR-0068 附录 A 里被登记为「**归一前的已知偏差**，非被接受的 schema」。

**为什么现在做**：脱敏闸口刚落（`2026-12-10-stream-redaction-gate`），`tool.execution.end` 新增了
`stream{}` 摘要 —— 载荷面正在变动，此刻归一比以后便宜。
且**只归一 `.update` 会造出新的不一致**（订阅方按一套键解析会踩）⇒ 必须**三个事件同时**。

## What Changes

1. **唯一位置 = `meta`**（回到 ADR-0068 §决策 4 的字面口径，不新造第三套）。
2. **唯一缺省语义 = 空则省略键**（键缺席比「空串」更明确：区分「没有 session」与「session 是空串」）。
3. **三个事件同时应用**：`tool.execution.start` / `.end` / `.update`。
4. **决策写进 ADR-0068 附录 A 的 payload 栏**（不是只写在备注），并把「两位置 + 缺省差异」的
   **已知偏差**登记改为「**已归一**」。
5. **消费方同步**：`otel_exporter` 改读 `payload.meta`（**不留 args 回退** —— 回退会掩盖归一失败）。

## Out of Scope

- **工作项 ②**（DSL 无 coordinator / 无 bus 路径是否应发事件）。
- **工作项 ③**（`dsl_call` 实时化）。
- `meta` 的其他字段（`request_id` / `trace_id`）的位置 —— 维持现状（`request_id` 已是 meta）。
- `context.compact.*` 等**其他事件族**的 `session_id` 位置（它们在 args，与本工作项无关）。
- 事件**命名**与 topic 集合。

## Acceptance

- [ ] **AC-1** 三个事件（start / end / update）的 `session_id` **只在 meta**；args 侧**不再出现** `session_id`。
- [ ] **AC-2** 缺省语义统一为「**空则省略键**」：非空 ⇒ meta 里有；空 ⇒ meta 里**没有**该键。
- [ ] **AC-3** `otel_exporter` 从 `payload.meta` 取 `session_id`（且**不保留** args 回退）。
- [ ] **AC-4** ADR-0068 附录 A 的 payload 栏写明「唯一位置 = meta；空则省略键」，
      且「两位置偏差」登记改为「**已归一（2026-12-10）**」。
- [ ] **AC-5** 守卫：三个事件的载荷形状由**机判**钉住（不得只靠人读 ADR）。
- [ ] **AC-6** 零回归：既有订阅方（`otel_exporter` / `session_writer` / TUI `event_handler` /
      `json_event_handler`）行为不变；既有事件测试零断言修改。
