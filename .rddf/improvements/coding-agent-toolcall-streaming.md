# coding-agent-toolcall-streaming

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: provider 层 tool_calls delta 缺失：工具轮无法真流式（TurnProviderAdapter 仅无 tools 时流式）
**Baseline items**: （无）

<!-- ledger-required -->

## Status: 🔴 OPEN

## Why

`coding-agent-harness-token-streaming`（A1，2026-12-16 已 SHIPPED）把 **token 级流式**打通到
harness（`harness.token.delta`），但**工具轮仍是「整轮一次出」**：

- provider 的流式口 `ILLMProvider::generate_stream()` **只产文本 delta** ——
  `CloudStreamingGenerationStream` 的 `parse_delta()` 只取 `choices[0].delta.content`
  （`src/common/llm/cloud_adapter.cpp:299-320`），**不解析 `delta.tool_calls`**。
- 因此 `TurnProviderAdapter::generate_stream()` 只能安全地在**请求不带 tools** 时启用
  （带 tools 时原生 `tool_calls` 会丢 ⇒ 已在 adapter 内显式回落，见
  `src/common/llm/turn_provider_adapter.cpp`）。
- 结果：**AgentForge 的真实编码场景（每轮都带工具）拿不到增量**，TUI 仍要等整轮结束。

**为什么现在做**：A1 已把「流式出口」建好（事件面 / 契约 / 守卫齐备），缺的只是**provider 侧把
`tool_calls` 的增量解析出来** —— 属于既有能力的补齐，不是新架构。

## What Changes

- **provider 层**：解析 OpenAI 兼容 SSE 的 `choices[0].delta.tool_calls`（`index` / `id` /
  `function.name` / `function.arguments` 分片）⇒ 聚合成完整 `ToolCall`；
  `CloudStreamingGenerationStream` 的 `next()` 需能返回「文本块」与「tool_call 片段」两类事件。
  ⚠️ **协议面决策**：`IGenerationStream::next()` 现在只返回 `optional<string>` ⇒ 需扩展一个
  **结构化 chunk**（文本 + tool_call 片段）或新增并行通道 —— 二选一由 architect 定。
- **契约层**：`ITurnProvider::generate_stream()` 的回调从「文本 delta」扩到「文本 + tool_call 片段」
  （或新增第二个回调）—— 默认实现保持 false ⇒ 既有实现零改动。
- **harness**：tool_call 片段到达时**不立即执行工具**（工具调用要等完整参数）⇒ 聚合完成后再执行；
  文本增量照旧发 `harness.token.delta`。
- **不变**：`TurnProviderAdapter` 的「带 tools ⇒ 回落」保护在 provider 支持 tool_call 增量后**才解除**。

**明确不做**：
- 不改非流式路径（`generate()` 行为逐字不变）；
- 不做「流式执行工具」（工具参数未完整前执行 = 语义错误）；
- 不动 ADR-0091 的协议语义（原生 tool calling 仍是默认路径）。

## Acceptance Criteria

- [ ] **AC-1** provider 层能解析 `delta.tool_calls` 分片并聚合成完整 `ToolCall`
      （id / name / arguments 完整）；守卫：SSE 分片样例 → 聚合结果逐字相等。
- [ ] **AC-2** `TurnProviderAdapter` 在**带 tools** 的请求下也能走流式（回落条件解除），
      且工具调用仍按完整参数执行一次（不重复执行、不半参数执行）。
- [ ] **AC-3** harness 侧：工具轮中**文本**增量照旧逐块发 `harness.token.delta`；
      tool_call 聚合完成前不发工具事件（事件时序不变）。
- [ ] **AC-4** 非流式 provider 与未实现新能力的 provider 行为**逐字不变**（既有 ctest 全绿 +
      「不产生 delta 事件」守卫仍成立）。
- [ ] **AC-5** 取消语义不变（stop_token 中断在途读取，无后台线程残留）。
- [ ] **AC-6** 契约扩展的 ABI 影响已评估（`ITurnProvider` 是 PDK 发布面 ⇒ 若改虚函数表，
      随下一次 **minor bump** 发布，并在 ADR/CHANGELOG 记 ABI 变化）。

## Capabilities

- 工具轮也能真流式 ⇒ TUI 能在模型「还在输出参数」时就显示进度（AgentForge Sprint 28 的前置）。

## Impact

- **改动面**：`src/common/llm/cloud_adapter.{h,cpp}`（SSE 解析）· `include/agenticdsl/contract/i_llm_provider_decorator.h`
  或 `illm_turn.h`（chunk 结构 / 回调签名）· `src/common/llm/turn_provider_adapter.{h,cpp}` ·
  `pdk/chat_session/src/agent_harness.cpp` · `include/agenticdsl/contract/llm_protocol.h`（ToolCall 聚合）。
- **风险**：契约面（`PDK_CONTRACT_DEPS`）改动 ⇒ 需 sync 独立仓 + 版本 bump（见
  `docs/guides/three-repo-release-checklist.md`）。
- **估时**：2–3 天（含协议形态决策 + 守卫）。
- **依赖**：A1（已 SHIPPED）—— 本提案在其之上补 provider 侧能力。
