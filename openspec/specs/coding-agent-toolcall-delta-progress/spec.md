# coding-agent-toolcall-delta-progress Specification

## Purpose
TBD - created by archiving change coding-agent-toolcall-delta-progress. Update Purpose after archive.

## Requirements

### Requirement: 工具轮参数生成期 MUST 发 `harness.tool_call.delta` 总线事件

provider 流式解析产出 `delta.tool_calls` 片段时，harness MUST 发总线事件 `harness.tool_call.delta`
（登记 ADR-0068 附录 A；不属扩展事件目录）。
payload MUST 含必填字段 `turn`（int）· `index`（int，tool_call 槽位索引）· `arguments_delta`（string，原始片段，不聚合）
及 harness 惯例注入的 `session_id`；MAY 含可选 `tool_call_id` / `name`（空则省略键）。
payload MUST NOT 含 `seq` / `tokens` / `usage` / `timestamp` / 累计全文。

#### Scenario: 纯工具轮参数生成期可观测

- GIVEN 一个带 tools 的请求，provider 走流式且 SSE 分批到达 `delta.tool_calls`
- WHEN 首片到达
- THEN MUST 产生 `harness.tool_call.delta` 事件，payload 的 `index` 与 `arguments_delta` 为原始片段值
- AND 事件 MUST 早于 `harness.turn.decision`

#### Scenario: 空片段默认不发，首片 name/id 例外

- GIVEN 一个 `arguments_delta`、`name`、`tool_call_id` 全空的片段
- WHEN 解析产出该片段
- THEN MUST NOT 发 `harness.tool_call.delta`
- AND 仅带 `name`/`tool_call_id` 而 `arguments_delta` 为空串的首片 MAY 发（文档要求消费方忽略空 `arguments_delta`）

### Requirement: 进度事件 MUST 实时（不得流结束后回放）

进度事件 MUST 在片段到达时即发；MUST NOT 等聚合/流结束后统一回放。
首个进度事件 MUST 满足绝对裕量口径（例：`total_ms - first_ms > 3 × chunk 间隔`）。

#### Scenario: 首事件远早于整轮完成

- GIVEN 一个每片间 sleep 50ms、≥6 片 SSE 的工具轮
- WHEN 走流式调用
- THEN 首个 `harness.tool_call.delta` 时间戳 MUST 早于整轮完成的 30% 或满足绝对裕量口径（事后回放实现判红）

### Requirement: 进度事件 MUST NOT 改变工具执行语义与聚合结果

进度事件为只读看板信号；工具执行时机、次数与参数 MUST 不变：
聚合完成前工具不执行；`out.tool_calls` MUST 与同一请求非流式 `generate()` 输出逐字段相等；
既有的聚合协议完整性失败（`ok=false`）路径 MUST 不变。

#### Scenario: 进度事件到达时工具尚未执行

- GIVEN 总线订阅到 `harness.tool_call.delta`
- WHEN 回调触发时
- THEN 工具执行计数 MUST 仍为 0（直到 `harness.turn.decision` 之后才可能执行）
- AND 事件全部结束后工具执行次数 MUST 为 1（正常工具轮）

#### Scenario: 聚合失败 / 取消 / 流中 error 有可判终态且无完整半参数

- GIVEN 进度事件已发出，随后发生聚合失败 / 取消 / 流中 error
- WHEN 本轮终止
- THEN MUST 走既有终态事件（`harness.run.error` / `harness.turn.end` / `ok=false`）
- AND 半参数 MUST NOT 以完整 `tool_calls` 出现

### Requirement: 零事件路径 MUST 不产生进度事件

以下路径 MUST 产生 0 条 `harness.tool_call.delta`：`enable_streaming=false` 默认构造 · 无 tools 轮 ·
纯文本轮 · 非流式 `generate()` 路径 · provider 未宣告 `ToolUseStreaming` 的请求前回落 ·
取流后链内探测断链回落 · free-text 工具解析路径。

#### Scenario: 未开启流式的工具轮无进度事件

- GIVEN `TurnProviderAdapter(provider, /*enable_streaming=*/false)` 且请求带 tools
- WHEN 走一轮
- THEN `harness.tool_call.delta` 计数 MUST 为 0

### Requirement: 载体与发布面 MUST 保持兼容（无 L3 发布面变更）

事件载体 MUST 为总线主题（登记 ADR-0068 附录 A）；MUST NOT 改 `illm_turn.h`、`llm_types.h`
等 `PDK_CONTRACT_DEPS` / `PDK_HEADER_DEPS` 内头 ⇒ 无 minor bump、无三仓同步；
新增 L3 可选接口头 MUST 不进 `PDK_CONTRACT_DEPS`；MUST NOT 往 `IToolCallChunkStream` 加方法。

#### Scenario: 新增可选接口不改既有签名

- GIVEN 既有 `ITurnProvider` / `IGenerationStream` / `IToolCallChunkStream` 接口
- WHEN 增加 tool_call 进度回调能力
- THEN MUST 为独立可选接口（dynamic_cast 探测，未实现者零行为变化）
- AND `git diff` MUST NOT 包含 `PDK_CONTRACT_DEPS` 内头

### Requirement: 多 tool_call 按槽归属与文档同步

多 `tool_call` / `index` 交错 / `has_index=false` / `id`·`name` 仅首片 下，进度事件 MUST 按 `index` 槽归属
（同槽拼接、不串不重复计）。
ADR-0068 附录 A MUST 新增 `harness.tool_call.delta` 行（含必填 payload 字段与「不支持扩展事件目录」口径）；
`docs/guides/chat-agent-cli.md` MUST 补协议行。

#### Scenario: 交错 index 事件序列与期望一致

- GIVEN `index` 0,1,0,1 交错的 SSE tool_call 片段
- WHEN 走流式
- THEN 事件 `(index, arguments_delta)` 序列 MUST 与期望逐项一致（按槽归属、不重复）
