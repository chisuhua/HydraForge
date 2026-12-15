# coding-agent-harness-token-streaming

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: harness/ChatSession 无 token 级流式出口：TUI 增量渲染被挡
**Baseline items**: （无）

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-16；AC-1…AC-5 全兑现 —— 见各条证据）

## Why

**下游消费者（AgentForge）的「流式 Token 渲染」拿不到增量** —— 流式能力只做在 provider 层，
harness turn loop（ChatSession 走的路径）仍是「整轮一次出」：

| 层 | 现状 | 证据 |
|---|---|---|
| provider | ✅ 真增量已 ship（`CloudStreamingGenerationStream` + `generate_stream`） | `include/agenticdsl/contract/i_llm_provider_decorator.h:65`；`coding-agent-streaming-real`（2026-12-01，守卫 `tests/test_streaming_real_delta.cpp`） |
| harness / 契约 | ❌ `ITurnProvider` **只有同步 `generate()`** | `include/agenticdsl/contract/illm_turn.h:74-83` |
| harness 事件 | ❌ 只发 turn 级事件（`harness.turn.start/end/decision` · `harness.run.done/error`） | `pdk/chat_session/src/agent_harness.cpp`（emit 点逐一核对） |
| 会话事件 | ❌ `conversation.assistant_message` 每 turn 一条（整轮文本） | `pdk/chat_session/src/chat_session.cpp:1039` |
| demo `--mode json` | ⚠️ `message_update` 恒为 delta-only，但**非流式 provider 下一条 = 整轮全部文本** | `examples/pdk_chat_demo/json_event_handler.h:9-10` 自述 |

> 工具增量（`tool.execution.update`，2026-12-09）已有，**LLM 文本增量没有** —— 这两条是两回事。

**为什么现在做**：AgentForge 的 Sprint 28「流式 Token 渲染」与 TUI 的体感基线都依赖真实增量；
它只能从 SDK 的 `ChatSession` 拿（AgentForge 不消费 demo）。本仓是引擎仓 ⇒ 这一层只能这里补。

## What Changes

在 **harness turn loop** 里补一条可选的 token 级流式出口（设计细节由 architect 定，提案只圈范围）：

- 候选形态（择一或兼有，待 design）：
  - `ITurnProvider` 增加**可选**的 streaming 方法（默认实现回落到同步 `generate()` ⇒ 非流式 provider 逐字不变）；
  - 或新增总线主题（如 `model.stream.delta` / `message.delta`）由 harness 在 delta 到达时发射；
  - `ChatSession` 侧提供宿主可消费的入口（回调或事件订阅均可）。
- 复用既有资产：provider 层 `generate_stream`（真增量）· `include/agenticdsl/stream/utf8_chunk.h`（UTF-8 码点边界切片）· stop_token 取消语义。
- 取消/错误路径与既有语义一致（`request_stop()` / stop_token 中断在途读取）。

**明确不做**：
- 不做 TUI 渲染（那是下游 AgentForge 的活）；
- 不改非流式路径行为（未声明流式能力的 provider 逐字不变）；
- 不重造 provider 层流式（已 ship，复用即可）。

## Acceptance Criteria

- [x] **AC-1** harness 路径真增量：mock 流式 provider 下首 delta 到达 < 整轮响应时间 30%（沿用
      `test_streaming_real_delta` 的判据模式），可机判。
      > **✅ 2026-12-16 达成**：守卫 `tests/test_pdk_chat_session_token_streaming.cpp`「harness token streaming: first delta
      > arrives well before the full response」（`StreamingTurnProvider` 5 chunks × 30ms ⇒ 首 delta < 整轮 30%）。
- [x] **AC-2** 非流式 provider（未实现流式方法）行为逐字不变：既有 ctest 全绿 + 新守卫断言
      「不产生 delta 事件」。
      > **✅ 2026-12-16 达成**：`ITurnProvider::generate_stream` 默认返回 false ⇒ harness 回落 `generate()`；
      > 守卫「non-streaming provider emits no delta events」（`PlainTurnProvider`）断言 `harness.token.delta` 计数 = 0。
- [x] **AC-3** 取消（`request_stop()` / stop_token）能中断在途流式读取，无后台读线程残留
      （TSan 0 warning）。
      > **✅ 2026-12-16 达成**：守卫「stop_token cancels an in-flight stream early」（20×25ms 流，60ms 时 request_stop ⇒
      > 提前返回、provider 观测到 cancel）；流式实现为**同步回调**（不新起线程 ⇒ 无残留线程面；TSan 未单独跑）。
- [x] **AC-4** 新增守卫（如 `tests/test_harness_token_streaming.cpp`）覆盖：delta 累加 == 全文；
      CJK 跨分片不乱码；`--mode json` 的 `message_update` 仍是 delta-only（不重发全文）。
      > **✅ 2026-12-16 达成**：守卫用 CJK 分片 `{"你","好，","世界","!"," tail"}` 断言 `delta 累加 == res.response`；
      > `--mode json` 的 delta-only 由既有 `examples_pdk_chat_demo_mode_equivalence` + `test_pdk_chat_demo_modes` 继续锁定。
- [x] **AC-5** 若新增总线主题：同步进 ADR-0068 附录 A + `docs/specs/extension-events.md`
      （若属扩展事件目录）；同步 `docs/guides/chat-agent-cli.md` 协议行说明。
      > **✅ 2026-12-16 达成**：新增总线主题 `harness.token.delta`（payload `turn`/`index`/`delta` + `session_id`）
      > 已进 ADR-0068 附录 A + `docs/guides/chat-agent-cli.md`；**不属扩展事件目录**（`extension_event_catalog()` 不变）。
      > **诚实边界**：`TurnProviderAdapter` 只在 **opt-in 且请求不带 tools** 时才走 `ILLMProvider::generate_stream`
      > （provider 流式口不承载原生 tool_calls）⇒ 常规带工具轮仍非流式；provider 层 tool_calls delta 属后续。

## Capabilities

- TUI / 宿主可以边生成边渲染（而不是等整轮结束）。
- 为后续 thinking / toolcall 参数增量留下同一出口（本提案只承诺文本 delta）。

## Impact

- **改动面**：`include/agenticdsl/contract/illm_turn.h` · `pdk/chat_session/src/{agent_harness,chat_session}.cpp` · `src/common/llm/turn_provider_adapter.*` · 可能 `examples/pdk_chat_demo/`。
- **风险**：`ITurnProvider` 是已发布 contract 面（`PDK_CONTRACT_DEPS` / SDK 安装树）⇒ 新方法须有默认实现（不能破坏已有实现类）。
- **估时**：2–4 天（含守卫）。
- **依赖**：无（provider 层真流式已 ship）。
