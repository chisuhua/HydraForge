## MODIFIED Requirements

### Requirement: 终止语义 MUST 只承诺代码能兑现的部分

redactor 自己的 carry MUST 由 `on_stream_end` 交出并过闸后发出（或丢弃）。
工具自身的 UTF-8 carry 属生产者、闸口 MUST NOT 声称能控制它 ⇒
**MUST NOT** 承诺「超时一定丢弃尾部」（生产者会无条件 flush）。

**调用义务（2026-12-12，ADR-0072 D5，本 change 落地）**：`on_stream_end` MUST 在下列
**四个**调用点各被调用**恰好一次**（若该点确实调用过 `redact`）：

| 调用点 | 时机 |
|---|---|
| R1 实时 push（`ToolRegistry::call_tool_with_context`） | 工具返回后（含异常）、`tool.execution.end` 前 |
| R2 `dsl_call` 回放（`NodeExecutor`） | 回放循环后、`sink.close` 前 |
| R3 `dsl_call` 真流式（`NodeExecutor`） | 终态机结束（成功 / 失败 / 取消）后、`sink.close` 前 |
| R5 `tool_call` V1 回放（`NodeExecutor`） | 回放循环后、`sink.close` 前 |

**不调**的两种情形 MUST 被显式排除（不是「调用但返回 false」）：
- 无 redactor（`apply_stream_gate` 未安装闸口 / fail-closed 抑制）；
- 无消费者（`stream_chunk` 为空）。
- `dsl_call` 的**编码器尾帧**（`encoder.finish()`）MUST NOT 调 `on_stream_end`（那是编码器 carry，
  不是 redactor carry）。

**tail 处理**：`on_stream_end` 返回 `true` 时，tail MUST 再过一次 `redact`：
通过 ⇒ 作为最后一帧外发且计入 `emitted`；被拒 ⇒ 计入 `rejected` 且 MUST NOT 外发。

#### Scenario: 不承诺无法兑现的行为

- GIVEN 工具超时且它自己的 UTF-8 carry 已 flush 出部分字节
- WHEN 流结束
- THEN 契约 MUST NOT 要求闸口撤回那些字节（只要求 redactor 的 tail 被处理）

#### Scenario: 四个调用点各恰好一次

- GIVEN 一个记录调用的 redactor
- WHEN 分别跑 R1（实时）/ R2（`dsl_call` 回放）/ R3（`dsl_call` 真流式，含取消）/ R5（V1 回放）
- THEN 每个路径的 `on_stream_end` 调用计数 MUST 恰为 1
- AND 无 redactor / 无消费者 / 编码器尾帧三条路径 MUST 为 0
