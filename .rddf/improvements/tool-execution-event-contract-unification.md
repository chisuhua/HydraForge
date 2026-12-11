# tool-execution-event-contract-unification

**优先级**: 🟠 P1 | **来源**: [ADR-0072 v1.1 amendment — D1 scope 收敛](../../docs/adr/adr-0072-amendment-d1-scope.md) §D3（签批前置**已满足**：amendment ✅ Approved 2026-12-10）
**阶段**: ADR-0072 D1 收尾 | **分类**: agent-runtime / event-contract | **类型**: refactor
**主题**: 工具事件的**契约统一** —— `session_id` 键位两位置 + 缺省语义差异、DSL 无事件路径、`dsl_call` 仅回放，三件事收进同一份「事件契约」
**Baseline items**: #35（工具生命周期 start/update/end —— 事件面与命名**不变**，只统一承载与覆盖面）

## Status: ✅ SHIPPED（2026-12-11；工作项 ①②③ 全部完成）

> **工作项 ③ 已 ship（2026-12-11，change `2026-12-11-dsl-call-realtime-streaming`）**：
> `dsl_call` 的流式从「完成后切片回放」改为「**边生成边推**」的真流式 —— 走**既有 provider 侧通路**
> （`ProviderLLMTool` 实现**独立**的 `ILLMToolStreaming` ⇒ provider 的 `generate_stream` delta），
> **不是**把工具侧拉成 pull（amendment D1/D2 的落点）。
> ⚠️ **真流式**依赖 LLM 工具**提供**流式能力：不能提供时退化为「一次性交出」（≡ 回放）⇒
> 契约与实现都**不**宣称「一定实时」，调用方靠逐次返回的 `delivery_mode`（`kLiveDelta`/`kOneShot`）判断。
> Q3①：sink 仍收 **JSON 字符串编码**（首块起始引号 + 末块结束引号）⇒ 与回放**逐字节一致**；
> Q4①：同一 sink 同时只允许一个活动流（并行流式节点串行化）；Q5：前导纯空白暂存 / 整份空白零外发 + 错误关闭 /
> 失败保留已发部分 + `close(error)` / 取消 `close(Cancelled)`。
> 守卫：`tests/test_dsl_call_realtime_streaming.cpp` 4 cases / 10 assertions + **突变体实测变红**
> （改回「先拿全文再切片」⇒ 首块早于终态的断言红）。
>
> **工作项 ② 已 ship（2026-12-11，change `2026-12-11-dsl-no-event-path-decision` 已归档）**：
> 「DSL + 无 coordinator / 无 bus / `dsl_call` 三条路径**不补发** `tool.execution.*` 事件」——
> **裁决为设计决定（非缺陷）**，理由：① **单点发射**是 ADR-0068 的核心契约（`NodeExecutor` 再发就成了两个
> 发射点）；② 事件的价值在**跨会话 / 跨进程**观察（审计 / 多订阅方 / TUI），DSL 单进程内的实时输出由
> `stream_sink` 提供；③ 「无事件」≠「无观察」（仍有 sink + 工具结果 + trace）。
> ⇒ D3 矩阵加「该路径应发事件吗」列 + 决策段；ADR-0068 附录 A 注明发射前提 `bus != nullptr`；
> 守卫判据 ⑫（矩阵三行的「非缺陷」标注 + 理由 + 两份文档同步；**实测 10/10 突变体变红** + 对照绿）。
> ⚠️ **零代码改动** —— 本工作项是**决策登记**，不是补发射。
>
> **工作项 ① 已 ship（2026-12-10，change `2026-12-10-tool-event-payload-unification` 已归档）**：
> `tool.execution.{start,end,update}` 的 `session_id` **唯一位置 = `meta`**（回到 ADR-0068 §决策 4），
> 缺省语义统一为「**空则省略键**」；ADR-0068 附录 A 与 §决策 4 的「两位置」偏差登记均改为「已归一」。
> 守卫：`scripts/check-tool-event-payload.sh`（2/2 突变体变红）+ `tests/test_tool_event_payload_shape.cpp`
> （3 cases / 23 assertions，覆盖 agent 回路与 Coordinator 两条路径）。
> ⚠️ **其他事件族不在归一范围**（`llm.response` / `context.compact.*` 等仍在 args）⇒ 消费方按族分流。

> ✅ **签批前置已满足**（2026-12-10）：曾作为 amendment 的 B5 前置，现已落盘并进索引，amendment 已 **✅ Approved**。
> ⇒ 本提案现在是**独立技术债**，不再阻塞任何东西；三个工作项均**未开始**。

## Why

ADR-0072 v1.1 amendment 的 D3 要求「如实登记」三处现状，但**登记不是修复** —— 三处现状合起来
说明**工具事件面没有单一契约**：

| # | 现状（2026-12-09 实测） | 证据 |
|---|---|---|
| 1 | `session_id` 有**两个位置 + 缺省语义差异**：agent 回路放 `args.session_id` 且**空则省略键**；Coordinator 放 `meta.session_id` 且**总是写（可为空串）** | `tool_call_executor.h:108`、`:373`；`tool_coordinator.cpp:108-110`、`:759-760`（`start`/`end` 同样） |
| 2 | **DSL 无事件路径**：`tool.execution.update` 需 `bus != nullptr`，且 DSL 侧需**同时**注入 coordinator ⇒ 无 coordinator / 无 bus 时**无事件**，只有 sink | `node_executor.cpp:586-590`；`tool_coordinator.cpp:742`（`if (bus_)`） |
| 3 | **DSL `dsl_call` 仅回放**：其流式分支是同步 `call_llm_tool` 后切片，**不经 coordinator** ⇒ 无事件、且**非实时** | `node_executor.cpp:138-176` |

⇒ 订阅方（事件面）必须按**两套键位语义**解析；「哪些路径能看到工具增量」只能靠读代码；
「`dsl_call` 有没有流式」与文档表述不一致。

## What Changes

**三个独立工作项（不得合并成一件 —— owner 与验收面都不同）**：

1. **工作项 ①：payload 键位统一**
   - 决定 `session_id` 的**唯一位置**（`args` 或 `meta`）并统一**缺省语义**（省略 vs 空串）；
   - 对 `tool.execution.start` / `.end` / `.update` **三个事件**同时应用
     ⚠️ 只统一 `.update` 会造出**新的**不一致（订阅方按一套键解析会踩）；
   - 决策须写进 ADR-0068 附录 A 的 **payload 栏**（不是只写在备注）；
   - ⚠️ `meta` 的其他字段（`request_id`）与**既有订阅方**的解析路径必须一并核对（回归面）。
2. **工作项 ②：DSL 无事件路径的覆盖面**
   - 明确「DSL + 无 coordinator / 无 bus」是否**应当**有事件；若**应当** ⇒ 补发射
     （含 seq 归属、与 sink 是否双发、是否与 `.start`/`.end` 同源）；
   - 若**不应当** ⇒ 在契约里显式写明「该路径只有 sink」，并给出理由（避免被读成缺陷或被读成设计）。
3. **工作项 ③：`dsl_call` 实时化**
   - 当前 `dsl_call` 的流式分支是**回放**（非实时）⇒ 决定是否实时化；
   - 若实时化 ⇒ 走**既有 provider 侧通路**（`YIELD` 已在用 `generate_stream`），
     **不是**把工具侧拉成 pull（amendment D1/D2 的落点）；
   - 若不实时化 ⇒ 契约里显式标注「`dsl_call` = 回放语义」。

## Out of Scope

- ❌ 改 `ToolResult` 的可拷贝性或引入流句柄（amendment D1 已裁决「不采用」）。
- ❌ 流式脱敏（归 `adr-0072-d1-stream-redaction`）。
- ❌ 改 `tool.execution.update` 的**事件名**（ADR-0068 附录 A v2.2 已登记，命名不变）。
- ❌ 改 `ToolCallContext::stream_chunk` 签名。

## Acceptance

- [ ] 工作项 ①：`session_id` 键位与缺省语义**唯一**，且 `start`/`end`/`update` 三事件一致；
      ADR-0068 payload 栏更新；既有订阅方（TUI / 事件日志）零回归（用例会红）。
- [ ] 工作项 ②：DSL 无 coordinator / 无 bus 路径的事件覆盖面**有明确契约**（补发射或显式声明）；
      若补发射 ⇒ seq 归属与「是否双发」被写死并有守卫。
- [ ] 工作项 ③：`dsl_call` 的流式语义（实时 or 回放）被写死并与实现一致。
- [ ] 覆盖矩阵（amendment D3）在实现后**重算并更新**，不再是 as-built 缺口。
- [ ] 守卫：覆盖矩阵中的每一格都有**可执行断言**（不是文本断言）——
      有/无 bus × 有/无 coordinator × `tool_call` 真增量 × `dsl_call` 回放 × 无 sink 默认路径。
- [ ] 全量门禁零回归；`openspec validate --strict` 通过。

## Capabilities

不新增 Pi baseline 条目。间接影响：#35（工具生命周期事件面）—— **事件名与语义不变**，
只是承载方式与覆盖面被统一。

## Impact

- **改动面**：2 个事件发射器（`tool_call_executor.h` / `tool_coordinator.cpp`）+ 可能新增 1 处 DSL 发射
  + ADR-0068 附录 A + `docs/specs/dsl.md` 覆盖矩阵 + 订阅方回归用例。
- **风险**：① 键位统一会动**既有订阅方**的解析（⇒ 必须逐个核对）；② 补发射会让事件量增加
  （高频工具 ⇒ 事件风暴）；③ `seq` 是 per-call 计数器，并发流的 seq 不可全局排序（订阅方需按 key 配对）。
- **成本**：估 **1–2 天**（三个工作项分别估：① 0.5 天 / ② 0.5 天 / ③ 0.5–1 天）。

## 关联

- `docs/adr/adr-0072-amendment-d1-scope.md` —— §D3（覆盖矩阵 + payload 两位置）与 §附 已知残留 1–3、5
- `docs/adr/adr-0068-event-emission-contract.md` 附录 A —— 事件登记（payload 栏）
- `docs/specs/dsl.md` REQ-W4-001-B —— 覆盖矩阵与 payload 差异
- `.rddf/improvements/adr-0072-d1-stream-redaction.md` —— 姊妹提案（流式脱敏）
- `.rddf/improvements/tool-execution-update-streaming.md` —— `tool.execution.update` 的来源 change
