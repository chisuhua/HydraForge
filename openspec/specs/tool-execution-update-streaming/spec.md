# tool-execution-update-streaming Specification

## Purpose
TBD - created by archiving change 2026-12-09-tool-execution-update-streaming. Update Purpose after archive.

## Requirements

### Requirement: 工具执行中的部分输出 MUST 能到达调用方

工具实现 MUST 能通过 `ToolCallContext::stream_chunk` 把**已产生的部分输出**推给调用方；
该回调为空时工具 MUST NOT 为汇报而改变行为（默认路径零行为变化）。
工具 MUST 以 UTF-8 码点边界切分（不得在多字节字符中间切断）。

⚠️ **2026-12-10 限定（stream-redaction-gate）**：当脱敏闸口生效时，「到达调用方」的语义是
**经闸口放行的块**到达调用方 —— 被 `IStreamRedactor::redact` 拒绝的块 MUST NOT 到达；
敏感工具在未注入 redactor 时 MUST NOT 产生任何块（见 `stream-redaction-gate` 的需求）。
闸口 MUST NOT 让工具为汇报而改变自身行为（回调仍可为空）。

#### Scenario: 提供回调时逐块到达

- GIVEN 调用方在 `ToolCallContext` 里给了 `stream_chunk`
- WHEN 一个会分多段产出输出的工具（如 `shell/exec`）执行
- THEN 回调 MUST 在工具返回**之前**被调用至少一次
- AND 若闸口拒绝某块，该块 MUST NOT 到达调用方（「被调用」不等于「每块都放行」）

#### Scenario: 未提供回调时行为不变

- GIVEN `ToolCallContext::stream_chunk` 为空
- WHEN 同一工具执行
- THEN 结果 MUST 与引入本能力之前一致（输出完整、退出码/超时字段不变）

### Requirement: 注册与调用入口 MUST 非破坏

`IToolRegistry` 的新入口（注册 contextual handler / 带上下文调用）MUST 提供默认实现，
使既有实现类与测试 mock 无需改动即可编译；未 override 时 MUST 退化为旧行为（工具照常执行）。

#### Scenario: 未 override 的注册表仍可调用工具

- GIVEN 一个只实现了旧接口的 `IToolRegistry` 实现
- WHEN 通过带上下文入口调用已注册工具
- THEN 工具 MUST 被执行，且结果与旧入口一致

### Requirement: `tool.execution.update` MUST 由执行侧单点发射

工具执行中的**经闸口放行的**每个增量 MUST 以 `tool.execution.update` 事件发射，
payload MUST 含 `tool` / `chunk` / `seq`；`tool_call_id` 可用时 MUST 携带（与同次调用的 start/end 同值）。
注入执行后端时 MUST 由后端发射，执行回路 MUST NOT 重复发射。

⚠️ **2026-12-10 限定（stream-redaction-gate）**：「每个增量」指**被闸口放行的**增量 ——
被拒绝的块 MUST NOT 发射事件（否则事件面会成为绕过闸口的侧信道）。
`seq` 只在**接受后**分配 ⇒ 拒绝会造成序号不连续，这是**预期**的；流完整性由
`tool.execution.end` 的流状态摘要表达，MUST NOT 用 `seq` 空洞反推。

#### Scenario: payload 字段

- GIVEN 一次产生 ≥1 块增量且全部被闸口放行的工具调用
- WHEN 订阅 `tool.execution.update`
- THEN 每条事件 MUST 含 `tool`、`chunk`、`seq`
- AND `seq` MUST 在单次调用内从 0 单调递增

#### Scenario: 被拒绝的块不产生事件

- GIVEN 闸口拒绝了某次调用中的部分块
- WHEN 订阅 `tool.execution.update`
- THEN 事件数 MUST 等于**放行**的块数（拒绝的块 MUST NOT 产生事件）
- AND 这不改变 `end.ok` / `end.error_code`（它们只表达工具结果）

#### Scenario: 并行调用按 tool_call_id 配对

- GIVEN 同一批次并行执行 2 个工具调用
- WHEN 两者都产生增量
- THEN 每条 update 的 `tool_call_id` MUST 等于其所属调用的 start/end 的该字段值

### Requirement: `tool.execution.update` MUST NOT 进入会话投影

该主题 MUST NOT 出现在 `SessionWriter::whitelisted_topics()`，且 `SessionWriter::topic_to_type`
对其 MUST 返回空串；ADR-0068 附录 A 的登记行 MUST 写明该投影决策。

#### Scenario: 会话 jsonl 不因 update 增长

- GIVEN 一次带 update 的会话
- WHEN 投影写入
- THEN 产生的 entry MUST 与不带 update 的会话相同

### Requirement: DSL `stream: true` MUST 有生产接线且默认关闭

`DSLEngine` MUST 提供可选的流式出口（默认未注入）。注入后，`stream: true` 的**函数工具**节点
MUST NOT 再输出「no sink registered」告警；生产者不产出增量时 MUST 回退既有的「完成后切片回放」语义。

⚠️ **2026-12-10 限定（stream-redaction-gate）**：原句「sink MUST 收到至少一个 chunk」不再无条件成立 ——
以下三种情况 sink 可以收到 **0 块**，且都 MUST NOT 被视为故障：
① 敏感工具 + 未注入 redactor（整体抑制）；
② 所有块都被闸口拒绝；
③ 回放被门控禁止（`offered > 0` 时不得回放，见 `stream-redaction-gate`）。
本限定 **MUST** 与 `docs/specs/dsl.md` 的现状描述一致。

#### Scenario: 注入 sink 后不再告警

- GIVEN 引擎注入了 `IStreamHandle`，且（对敏感工具）同时注入了 redactor
- WHEN 运行含 `stream: true` 工具节点的 DSL
- THEN stderr MUST NOT 出现 `stream:true ignored: no sink registered`
- AND sink MUST 收到 ≥1 chunk

#### Scenario: 闸口导致 0 chunk 不是故障

- GIVEN 敏感工具 + 未注入 redactor
- WHEN 运行 `stream: true` 的工具节点
- THEN sink 收到 0 chunk，且 MUST NOT 出现「未注册 sink」类告警（两者是不同的原因）
- AND MUST NOT 触发 V1 回放（否则终态原文会经回放泄漏）

#### Scenario: 未注入 sink 时保持旧行为

- GIVEN 引擎未注入 sink
- WHEN 运行同一 DSL
- THEN MUST 出现上述告警，且节点 MUST 照常同步执行

### Requirement: 超时与失败路径 MUST NOT 因增量而退化

命令超时时，已捕获的部分输出 MUST 仍出现在最终结果里，`tool.execution.end` MUST 仍发射，
后续 MUST NOT 再有该调用的 update。

#### Scenario: 超时后仍拿到部分输出

- GIVEN `shell/exec` 的 `timeout_ms` 小于命令实际耗时，且命令先输出一段再睡眠
- WHEN 执行该调用
- THEN 结果 MUST 含先输出的那段文本
- AND `timed_out` MUST 为真
- AND `tool.execution.end` MUST 在 update 之后发射
