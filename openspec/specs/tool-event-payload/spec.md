# tool-event-payload Specification

## Purpose

把 `tool.execution.{start,end,update}` 三个事件的 `session_id` 归一到**唯一位置 + 唯一缺省语义**，
消除「两个位置 + 两套缺省规则」给订阅方带来的负担。

**三条不可省略的边界**：
1. **唯一位置 = `meta`** —— 回到 ADR-0068 §决策 4 的字面口径（不是新造第三套）；三个事件**同时**归一
   （只改一个会造出**新的**不一致）。
2. **唯一缺省语义 = 空则省略键** —— 键缺席（没有 session）≠ 空串（session 是空串）。
3. **只覆盖 `tool.execution.*`** —— 其他事件族（`llm.response` / `context.compact.*` …）的
   `session_id` 仍在 args；消费方 MUST 按**族**分流，不得一刀切，也不得对 `tool.execution.*`
   保留 args 回退（回退会掩盖归一失败）。

> 决策来源：change `2026-12-10-tool-event-payload-unification`（归档 2026-12-10）；
> 父决策 ADR-0068 §决策 4；来源提案
> `.rddf/improvements/tool-execution-event-contract-unification.md` 工作项 ①（② / ③ 未开始）。

## Requirements

### Requirement: `tool.execution` 三个事件的 `session_id` MUST 只在 `meta`

`tool.execution.start` / `tool.execution.end` / `tool.execution.update` 三个事件的 `session_id`
MUST 只出现在 **meta**（`payload.meta`），MUST NOT 出现在 **args**（`payload.data`）。
三个事件 MUST 同时满足（只改一个会造出新的不一致）。

缺省语义 MUST 为「**空则省略键**」：session id 为空时 meta 里 MUST NOT 有该键。

#### Scenario: args 侧不再有 session_id

- GIVEN 一次工具调用（agent 回路发射 start / update / end）
- WHEN 订阅三个事件
- THEN 三个事件的 `payload.data` MUST NOT 含 `session_id`
- AND `payload.meta` MUST 含 `session_id`（当 session id 非空）

#### Scenario: 空 session id 时键缺席

- GIVEN session id 为空的调用
- WHEN 订阅 `tool.execution.end`
- THEN `payload.meta` MUST NOT 含 `session_id` 键（**不是**空串）

### Requirement: 消费方 MUST 按**事件族**读取，且 `tool.execution.*` MUST NOT 保留 args 回退

读 `session_id` 的消费方 MUST 按事件族分流：
`tool.execution.*` ⇒ 从 `payload.meta` 读取，MUST NOT 保留「meta 没有就退回 args」的兼容分支
（回退会**掩盖归一失败**）；**其他事件族**（`llm.*` / `session.*` / `context.compact.*` …）⇒ 仍在 args，
MUST NOT 被一并改动（它们不在本工作项范围）。

#### Scenario: 归一后仍能取到 session id

- GIVEN 一个带 session id 的 `tool.execution.*` 事件
- WHEN OTel exporter 抽取 span 属性
- THEN `span.session_id` MUST 等于该 session id
- AND exporter MUST NOT 再从 `payload.data` 读该字段（`tool.execution.*` 族内）
- AND 其他族（如 `llm.response`）的 `session_id` 抽取行为 MUST 保持不变

### Requirement: 载荷形状 MUST 由机判守卫钉住

「`session_id` 只在 meta」MUST 有**机判**守卫（发射点扫描 + 消费方扫描），MUST NOT 只靠人读 ADR。

#### Scenario: 形态被改回 args 必须被判红

- GIVEN 有人把 agent 回路的 `session_id` 放回 args
- WHEN 运行守卫
- THEN MUST 非零退出并点名该发射点
- AND 空变异对照（不改动源码）MUST 保持通过

### Requirement: ADR-0068 附录 A MUST 登记归一后的形态

ADR-0068 附录 A 的 `tool.execution.*` payload 栏 MUST 写明「唯一位置 = meta；空则省略键」，
且原「两位置 + 缺省语义差异」的**已知偏差**登记 MUST 改为「**已归一**」（带日期）。

#### Scenario: 文档与实现一致

- GIVEN 阅读 ADR-0068 附录 A
- WHEN 查找 `session_id` 的位置说明
- THEN MUST 只看到「meta」一种位置，且偏差登记显示已归一
