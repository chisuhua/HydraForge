# stream-redaction-gate Specification

## Purpose

给**工具流式输出**加一道脱敏闸口：chunk 在写出到 bus / `stream_sink` 之前 MUST 过闸，
被拒的块 MUST NOT 出现在任何外发面；敏感工具在**未注入**闸口时 MUST 不产流（fail-closed）。

**四条不可省略的边界**（读错任何一条都会得到虚假的安全感）：
1. **落点 = 1 个汇聚点 + 2 处回放** —— 全部增量路径经 `ToolCallContext::stream_chunk`
   （汇聚点包一次即覆盖）；**V1 回放**（`tool_call` 回退 / `dsl_call`）绕过它 ⇒ 单独接。
2. **回放只在「工具从未提供过增量」且「未被抑制」时允许** —— 否则「全部被拒」或「被抑制」
   会把**终态原文**重新送出（闸口自己制造泄漏）。
3. **这是 best-effort 减险，不是「敏感工具不泄密」的保证** —— 跨块不保证、已流出不可撤回、
   终态仍进模型回填 / 截断落盘 / 会话 JSONL、规则集只覆盖 `credential::scan` 能识别的形态。
4. **拒绝 ≠ 空串** —— 被拒的块**不出现**（下游会误以为空串仍在推进流）。

> 决策来源：change `2026-12-10-stream-redaction-gate`（归档 2026-12-10）；
> 父决策 ADR-0072 v1.1 amendment（✅ Approved 2026-12-10）§D4 + 选项 H。

## Requirements

### Requirement: 全部 chunk 外发路径 MUST 过闸（含不经 coordinator 的直接调用与两处回放）

闸口 MUST 在 `ToolRegistry::call_tool_with_context`（所有调用链的汇聚点）对非空
`ToolCallContext::stream_chunk` 做**一次**包裹；并 MUST 单独覆盖**两处**绕过它的回放路径：
`tool_call` 回退与 **`dsl_call` 回放**。

MUST NOT 只在 `ToolCoordinator` / `ToolCallExecutor` 包裹 —— `NodeExecutor` 在不经 coordinator 时
**直接**调用注册表，那两条路径不会经过它们。
MUST NOT 对同一块重复脱敏（汇聚点只包一次）。

#### Scenario: 六条路径各自被覆盖

- GIVEN 一个敏感工具，其输出含标记串 `LEAK-<uuid>`
- WHEN 分别经以下六条路径外发：① Coordinator→bus ② Coordinator→sink ③ agent→bus
  ④ `NodeExecutor` 直接→sink（无 coordinator）④′ `tool_call` 回退 ④″ `dsl_call` 回放
- THEN 六条路径 MUST NOT 出现该标记串
- AND 每条路径 MUST 有**独立**断言（不得只测一条就宣称全覆盖）

#### Scenario: 只包调用方必须被判红

- GIVEN 实现只在 Coordinator / ToolCallExecutor 包裹，而 `NodeExecutor` 的直接调用未接闸口
- WHEN 运行守卫
- THEN 「④ 无 coordinator 直接路径」断言 MUST 失败

### Requirement: 回放 MUST 仅在「工具从未提供过增量」时发生

每次调用 MUST 独立记录 `offered`（工具调用回调的次数）/ `emitted`（实际写出块数）/
`rejected`（被拒块数）/ `suppressed`（是否因无 redactor + 敏感而整体抑制）。
回放 MUST 仅在 `offered == 0 && !suppressed` 时发生。

`offered > 0 && emitted == 0`（全部块被拒）MUST NOT 触发回放 —— 否则终态原文会被重新送出。

#### Scenario: 全部块被拒不得回放终态

- GIVEN 一个敏感工具的每一块都被 redactor 拒绝（`offered > 0, emitted == 0`）
- WHEN 流结束
- THEN MUST NOT 发生任何回放，sink MUST NOT 收到该工具的终态内容

#### Scenario: 策略抑制不得回放终态

- GIVEN 敏感工具 + 无 redactor（`suppressed == true`）
- WHEN 该工具被 `stream: true` 节点调用
- THEN 真实增量与**两类回放** MUST 都不发生

### Requirement: 拒绝语义 MUST 是「该块不出现」而不是「发空串」

`IStreamRedactor::redact` 返回 `false` 时，该 chunk MUST NOT 出现在任何外发面；
MUST NOT 以「改写为空串后照常发出」充当拒绝。

#### Scenario: 拒绝生效

- GIVEN redactor 对某块返回 `false`
- WHEN 该块本应外发
- THEN bus payload 与 sink 内容 MUST 都不含该块，且 MUST 不是空串占位

### Requirement: 有 redactor 时所有工具的流 MUST 都过基础凭证扫描

存在 redactor 时，闸口 MUST 对**所有**工具的流施加基础凭证扫描，MUST NOT 只对「敏感」工具施加。
`sensitive_output` 的语义仅限于「无 redactor 时敏感工具不产流」。

#### Scenario: 显式标为非敏感不能绕过扫描

- GIVEN 一个被显式声明 `sensitive_output = false` 的工具，输出含凭证形态字符串
- WHEN 在**有** redactor 的环境下流式输出
- THEN 该凭证形态 MUST 被脱敏 —— 「标 false」只影响无 redactor 时是否允许产流，不豁免扫描

### Requirement: 流状态 MUST 与工具终态分开表达

`tool.execution.end` 的 `ok` / `error_code` MUST 继续只表达**工具结果**，MUST NOT 为流语义篡改。
流状态 MUST 以可选摘要表达（`emitted` / `rejected` / `suppressed` / 规则集标识），
且在下游无脱敏活动时可省略以保持既有载荷不变。

#### Scenario: 四种流结局可区分

- GIVEN 四个场景：自然空流 / 全部块被拒 / 策略抑制 / 异常截断
- WHEN 观察 `tool.execution.end` 的流状态摘要
- THEN 四者 MUST 可区分
- AND `ok` / `error_code` MUST 仍只反映工具结果（不得因拒绝或抑制而改变）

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

### Requirement: 闸口的性能开销 MUST 有实测门槛

1k × 64B chunk 的「过闸 vs 不过闸」耗时比 MUST ≤ 1.5×（同一次运行内）；
闸口**自身**开销 MUST ≤ 50 µs / 1k 块（不含 bus/sink 下游，防止被下游成本稀释）。
另 MUST 覆盖长块（4KB）、近匹配最坏路径、并行调用（≥4 线程）。

#### Scenario: 门槛可判且不可放宽

- GIVEN 一次运行内的过闸 / 不过闸两组测量
- WHEN 计算比值与自身开销
- THEN MUST 满足两个门槛；超门槛 MUST 先优化实现，MUST NOT 放宽门槛

### Requirement: 契约 MUST NOT 声称「敏感工具不泄密」

契约 MUST 写明本能力是 **best-effort 减险**：它消除了 post-hook 之前的**实时侧信道**，
但**不**保证敏感内容不外泄（终态仍进模型回填 / 截断落盘 / 会话 JSONL；跨块不保证；规则集不完备）。
若将来目标升级为「敏感工具不得泄密」，正确手段是「敏感工具默认不产流」，
MUST NOT 以「redactor 是否存在」作为安全等价物。

#### Scenario: 文档不夸大安全等级

- GIVEN 阅读 `docs/specs/dsl.md` 的脱敏段
- WHEN 查找本能力的保证范围
- THEN MUST 能读到「best-effort」「不保证不外泄」「跨块不保证」三条限定语
