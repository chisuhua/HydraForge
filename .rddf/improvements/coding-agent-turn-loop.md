# coding-agent-turn-loop

**优先级**: 🔴 P0 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §A (turn/run) + §四
**阶段**: pi-alignment P1（1.1 + 1.3） | **分类**: agent-runtime | **类型**: feature
**主题**: 由 harness 持有 turn/run 生命周期，替换「单趟 DSL 图 = 一次对话」的现状
**Baseline items**: #1 #2 #3 #4 #5 #6（turn/run）+ #18（usage entry）+ #38（嵌套调用链/usage）

## Status: 🔴 OPEN（ADR-0090 已签批 2026-11-28，❌ Not Implemented；可立项）

> **决策载体**: `docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md`（D1 turn 循环归属）。
> **实施期裁决请求（2026-11-29，builder）**: `.rddf/state/decisions/2026-11-29-harness-turn-body-placement.md`（Q1–Q6：harness 落点 / 与 DSL 分工 / provider 获取 / 开关形态 / 事件名 / AC 回填）。**未裁决前不进入实施**；本文件的 AC 表述与 ADR-0090 V1/V3 的冲突点已在该文件登记（**由 planner 按 ADR 回填**）。
> **前置依赖**: `docs/adr/adr-0091-native-tool-calling-protocol.md`（D2 工具协议）—— 两 ADR 同批签批。
> ⚠️ ADR-0090 §五 V1 的 turn 数（1/2/4）依赖 ADR-0091 的协议语义，**签批后才定稿**；
> ⚠️ ADR-0090 §七 列出 7 处必须同步的既有契约（ADR-0089 v1.4 canonical surface、DESIGN.md:337 不变量等）——
> 签批前这些同步尚未执行，实施 change 的 AC 必须包含它们。

## Why

今天一次 `ChatSession::chat()` 只调用一次 `loop/run`，而 `lib/loop/react.agent.md` 的 `observe` 直接 `next: [/main/end]`（`:36-41`）——没有回边、没有下一轮。后果：

1. 模型不能「调用工具 → 看结果 → 再决定」，只能一次性输出一个动作。
2. `max_steps` 被传入但 `loop/run` 从不读取（`pdk/chat_session/src/chat_session.cpp:493` vs `pdk/loop_agent/src/pdk_entry.cpp:700-803` 零命中）。
3. `tokens_used` / `cost_usd` 不是真实账本：真实路径硬编码 0（`pdk_entry.cpp:851-852`），mock fallback 反而写死 `42` / `0.001`（`:751-752`）——预算与压缩拿到的是假数据。
4. steering / follow-up 队列存在，但消费点是「下一条输入」（`chat_session.cpp:884-895`），不是当前 turn 结束后注入。
5. **DSL 无法内建表达这个循环**（已用运行时实验证实，见 `docs/research/2026-11-27-dsl-agent-loop-feasibility.md`）：
   - 回边 DSL → `Execution stopped: Unmet dependencies or cycles. Unexecuted nodes: ["/main/a","/main/b"]`；
   - 同一 `run()` 内每节点最多一次（`topo_scheduler.cpp:205` 的 `executed_` 拦截）；
   - 跨 `run()` 可重跑（每次新建 scheduler），但循环在调用方——`examples/agent_loop/agent_loop.cpp:85-118` 就是这么做的，而该示例当前还因 mock 解包失效跑不起来；
   - 子引擎只注册 4 个工具，`loop/run` 不在其中，DSL 内无法递归成环。

Pi 的定义是：turn = 一次 assistant 响应 + 其派生工具；有工具结果或排队消息就再开一个 turn。这是 coding agent 的最小闭环。

## What Changes

1. 新增 harness 循环（`pdk/chat_session` 或 `src/core/agent_session`）：
   - `prompt → assemble → provider → tool calls → tools → results → 判断继续`
   - turn 边界 / run 边界 / `agent_settled` 三态
2. `max_turns` / `max_steps` 真正强制；超限产生可诊断错误而不是静默结束。
3. steering 在「当前 turn 的 assistant 响应与工具执行完成后」注入；follow-up 在「run 全部待办结束」后注入；中止时队列回吐。
4. `turn_start` / `turn_end` 事件带 message + tool results；`turn_end` 可请求继续。
5. 用量账本：`tokens_used` / `cost_usd` 取真实 provider usage；无 usage 时估算并标 `estimated=true`。
6. DSL 降为「单 turn 推理」：默认路径不要求 DSL；`plan_execute` / 自定义 `.agent.md` 仍可用。
7. 清理误导性载体：
   - `lib/loop/*.agent.md` 的 `agent_loop:` 字段是惰性元数据（parser/engine 零引用）——删除，或在文档中明确标注"仅标签"；
   - 修 `examples/agent_loop` 的 mock 解包（`ILLMProviderDecorator::inner()`），让它成为可运行的"外驱循环"正例。

## Acceptance Criteria

- [ ] mock provider 脚本：无工具 / 1 工具 / 3 工具串行，turn 数分别为 1 / 2 / 4。
- [ ] 在同一 mock 会话中，第 2 轮 LLM 请求的上下文中**包含**第 1 轮的工具结果。
- [ ] `max_turns=2` 时第 3 轮不发起，返回明确错误码。
- [ ] 真实 LLM（DeepSeek）完成「读文件 → 改文件 → 跑命令」≥3 turn；`tokens_used > 0`。
- [ ] 中止时 `steering_queue` 的非空消息仍可被读取（不丢）。
- [ ] `lib/loop/*.agent.md` 既有测试全绿；`test_pdk_chat_session*` 不回归。
- [ ] `./build/examples/agent_loop/agent_loop initial.md` 退出码 0（示例可运行）。

## Capabilities

- 多步工具使用（coding agent 的前提）。
- 预算/压缩获得真实 token 输入。
- 后续 tool protocol / interfaces / MCP 的宿主。

## Impact

- **改动面**：`pdk/chat_session`（主）、`pdk/loop_agent`（降级为单 turn）、`src/core/agent_session`（新增，可选）。
- **风险**：ADR-0089 的「DSL 是唯一生产路径」表述需要边界澄清（不是反转）；若不澄清会造成文档冲突。
- **估时**：7 天（5 天循环 + 2 天账本）。
- **依赖**：ADR D1 签批；`coding-agent-tool-protocol` 紧随其后。
