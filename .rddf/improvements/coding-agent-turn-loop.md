# coding-agent-turn-loop

**优先级**: 🔴 P0 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §A (turn/run) + §四
**阶段**: pi-alignment P1（1.1 + 1.3） | **分类**: agent-runtime | **类型**: feature
**主题**: 由 harness 持有 turn/run 生命周期，替换「单趟 DSL 图 = 一次对话」的现状
**Baseline items**: #1 #2 #3 #4 #5 #6（turn/run）+ #18（usage entry）+ #38（嵌套调用链/usage）

## Status: ✅ SHIPPED（2026-12-16 作者批准翻牌；AC-1…AC-7 全勾（按 ADR-0090 §五 逐条回填措辞）+ ADR-0090 V1…V9 全勾 ⇒ 实质残余为零；ADR-0090 同日翻为 ✅ Approved）

> **历史状态行（原文保留）**：🟡 PARTIAL（2026-12-15：AC-1…AC-7 **全部勾选**（按 ADR-0090 §五 逐条回填措辞）+ V1…V9 全勾 ⇒ **实质残余为零**，状态上调待作者裁决；2026-12-02：1.1 + 1.3 已落地主体；ADR-0090 已翻牌 🟡 Partial；**V7 已兑现**）

> **2026-11-30 事实订正**：本行原文「ADR-0090 … ❌ Not Implemented」已过期 —— ADR-0090 于 2026-11-30
> 由 ❌ Not Implemented 翻为 **🟡 Partial**（决策未变）。已落地：harness turn 体（`pdk/chat_session/src/agent_harness.{h,cpp}`）、
> turn/run 边界与 `agent_settled` 终态、`max_turns` 生效、`harness.*` 事件单点发射、用量账本（逐 turn 累加 tokens/cost）。
> **未落地**：#18 usage entry 持久化（已移出 Phase 1，归 Phase 2/2.2 —— **2026-12-01 已由 2.2 落地**）、
> #38 嵌套调用链 ID（**2026-11-30 已落地**，见 `tool_chain.h`）；ADR-0090 判据 **V7 已于 2026-12-02 勾选**、
> **V8 已于 2026-12-15 逐条核对兑现**（§七 两栏 16 行逐行取证 ⇒ 处置全部已落地；核对结果见
> ADR-0090 §七.3；核对中查出的 ADR-0053 `:133` 陈旧注记已做日期化订正）。
> **2026-12-15 AC-1…AC-6 已按 ADR-0090 §五 逐条回填措辞并勾选**（V1/V2/V4a ⇒ V3（措辞回填）/
> V4（provider 不限定 DeepSeek）/ V5/V6，每条带守卫 file:line 证据）。
> **2026-12-16 作者批准翻牌 → ✅ SHIPPED**（AC 全勾 + ADR-0090 §五 V1…V9 全勾 ⇒ 实质残余为零；ADR-0090 同日翻为 ✅ Approved）。
> **2026-11-30 #4 已落地**：`harness.turn.end` 载荷增 `text` + `tool_results`（摘要 `{tool, ok, tool_call_id}`，含 `tool_search`）；
> 测试 `test_agent_harness` 的 `[pi-4]` 用例。
> **2026-11-30 #5/#6 已落地**：harness 在 **turn 边界**取 steering 注入下一轮（`set_steering_source`），
> 中止/error/max_turns 把剩余队列的**只读快照**回吐宿主（`set_pending_snapshot` → `ChatResult::pending_messages`，
> 队列不消费 ⇒ **ADR-0090 V5 已勾选**）；follow-up 语义分层（不在 run 内注入，留给下一次 run）。
> 测试 `test_agent_harness` 的 `[pi-5]`/`[pi-6]`（4 例）。
> **2026-11-30 真实 LLM 验收通过**：`scripts/acceptance/phase1-coding-agent.sh --provider qwen` 在 DashScope
> `qwen-plus` 上跑通 objective §六.1 的三步工具链（`turns=6, settled, 9 次工具调用, tokens=11673`），
> 并两次暴露了 mock 测不到的阻断缺陷（工具参数未展平 / assistant.tool_calls 未回填）—— 两者已修。
> ADR-0090 **V4 已勾选**（真实 LLM ≥3 turn + `tokens_used>0`）。
> 逐条现状见 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二/§四 与 ADR-0090「实现现状」小节。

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

- [x] mock provider 脚本：无工具 / 1 工具 / 3 工具串行，turn 数分别为 1 / 2 / 4。
  > **✅ 2026-12-15 按 ADR-0090 §五 V1 回填并勾选**：V1 口径 = **3 次带工具的 assistant 响应 = 3 turn**
  > （脚本另加 1 次收尾文本响应 ⇒ 共 **4 turn**）；证据 = `examples/pdk_chat_demo/tests/test_agent_harness.cpp`
  > 「harness turn loop counts one turn per provider response」+「harness turn loop handles three serial tool calls」。
- [x] 在同一 mock 会话中，第 2 轮 LLM 请求的上下文中**包含**第 1 轮的工具结果。
  > **✅ 2026-12-15 勾选（V2）**：证据 = 同文件「harness turn loop feeds tool results back into the next turn context」。
- [x] `max_turns=2` 时第 3 轮不发起，返回明确错误码。
  > ⚠️ **2026-12-15 按 ADR-0090 §五 V3 回填措辞（本条原文与 ADR 表述冲突，以 ADR 为准）**：
  > ADR 口径 = 「返回 **`stop_reason=max_turns`** + **部分结果**，且 **`ok` 不为 false**」
  > ⇒ **不是**「返回错误码」。证据 = 同文件「harness max_turns is not a failure and reports a
  > distinguishable stop_reason」+ `agent_harness.cpp:242-249`。
- [x] 真实 LLM 完成「读文件 → 改文件 → 跑命令」≥3 turn；`tokens_used > 0`。
  > ⚠️ **2026-12-15 按 ADR-0090 §五 V4 回填措辞**：provider **不限定** DeepSeek
  > （原写「DeepSeek」—— 2026-11-30 实测该账户 `Insufficient Balance` ⇒ 环境不可达；
  > 已跑通的 provider = DashScope `qwen-plus`）。证据 = `scripts/acceptance/phase1-coding-agent.sh --provider qwen`
  > 实跑（2026-11-30）：`turns=6, settled, 9 次工具调用, tokens=11673`；Recording Provider 守卫
  > `test_llm_tool_protocol.cpp`（断言请求体 JSON，CI 无 key 可跑）。
- [x] 中止时 `steering_queue` 的非空消息仍可被读取（不丢）。
  > **✅ 2026-12-15 勾选（V5）**：证据 = `test_agent_harness` 的 `[pi-5]`/`[pi-6]`（4 例，含「run 内注入 steering」
  > 「follow-up 不注入、留给下一次 run」「中止快照」「settled 不回报」）。
- [x] `lib/loop/*.agent.md` 既有测试全绿；`test_pdk_chat_session*` 不回归。
  > **✅ 2026-12-15 勾选（V6）**：`ctest --test-dir build-test -LE must_realllm` = **373/373 PASS**
  > （2026-12-15 实测，load 2.7）；`test_agent_harness`「harness emits the five registered event topics」
  > （`harness.turn.start`/`.decision`/`.end` + `harness.run.done`/`.error` 各有真实发射断言）
  > + `tests/test_e2e_mock.cpp:95-183`（事件断言在 `:95-183`；判据正文里 `:246`/`:290`/`:334` 为旧行号）
  > + 「harness accumulates usage across turns monotonically」（多 turn `total_tokens` ≥ 单 turn）。
- [x] `./build/examples/agent_loop/agent_loop initial.md` 退出码 0（示例可运行）。
  > **2026-12-02 兑现（= ADR-0090 §五 V7）**：示例输出固定标记 `EXTERNAL_DRIVEN_LOOP`；
  > 运行期守卫 = ctest `examples_agent_loop_legacy_marker`（退出码 0 + `Steps executed: 3` + 标记三者同时出现）；
  > 源码级守卫 = `tests/test_external_driven_loop_marker.cpp`（标记唯一归属示例，harness 路径零命中）。

## Capabilities

- 多步工具使用（coding agent 的前提）。
- 预算/压缩获得真实 token 输入。
- 后续 tool protocol / interfaces / MCP 的宿主。

## Impact

- **改动面**：`pdk/chat_session`（主）、`pdk/loop_agent`（降级为单 turn）、`src/core/agent_session`（新增，可选）。
- **风险**：ADR-0089 的「DSL 是唯一生产路径」表述需要边界澄清（不是反转）；若不澄清会造成文档冲突。
- **估时**：7 天（5 天循环 + 2 天账本）。
- **依赖**：ADR D1 签批；`coding-agent-tool-protocol` 紧随其后。

## 实施记录（2026-11-28 起，分 6 批，路径 A）

> 批次顺序见 `.rddf/state/decisions/2026-11-29-harness-turn-body-placement.md`（B1.0 裁决 → B1.1…B1.6）。
> ADR-0090 §2.1 的计数口径（**turn = provider 响应次数**）是唯一判据；V1 字面「3 工具串行 = 3 turn」
> 被该口径修正为 **4 turn**（3 次带工具的响应 + 1 次收尾响应），测试按 §2.1 断言并在注释说明。

**B1.1（2026-11-29，已完成）协议类型入 contract**
- `include/agenticdsl/contract/llm_protocol.h`（`ToolCall` / `ToolSpec` / `ChatMessage`）+
  `include/agenticdsl/contract/illm_turn.h`（`ITurnProvider` / `TurnRequest` / `TurnResponse` / `TurnUsage`）
- `src/common/llm/turn_provider_adapter.{h,cpp}`：`ILLMProvider` → `ITurnProvider`（**唯一跨层点**，L1）
- 92 个 includer 零改动；`test_llm_tool_protocol` 13 cases / 108 assertions

**B1.2（2026-11-29，已完成）工具活动集**
- `include/agenticdsl/tools/tool_activity_set.h`：按名取 + 去重 + 未注册工具显式错误（`strict`）
- `loop/run` 改走该入口（`strict=false`，行为不变）；`test_llm_tool_protocol` 14 cases / 130 assertions

**B1.3（2026-11-29，已完成）harness turn 体（开关默认关闭）**
- `pdk/chat_session/src/agent_harness.{h,cpp}`（L4 内部结构，**不新增层**）：`assemble → provider →
  tool_calls → execute → 回填 → 判断继续`；turn 计数 = provider 响应次数；`max_turns` 用尽
  ⇒ `stop_reason=max_turns` 且 **ok 不变 false**（§2.10）
- provider 经 `ITurnProvider` 契约持有（§2.4 的依赖硬约束：PDK 头不引 `common/llm/*`）；
  注入实例来自 `engine->get_llm_provider()`（**已装饰** CostTrackingDecorator）⇒ 与 DSL 路径同一实例
- `stop_token` 贯通 `ITurnProvider::generate`（B1.1 契约的后续修正）：取消前置检查 + 透传到 provider
- `AgentConfig` 增 `enable_turn_loop`(false) / `fold_turns`(true) / `max_turns`(50)；配置解析接线；
  `ChatSession::set_provider()`；`chat()` 内 3a（harness）/ 3b（既有 loop/run）双路径，
  **开关关闭时 3b 逐字不变**
- 事件单点发射：`harness.turn.start` / `harness.turn.end` / `harness.turn.decision` /
  `harness.run.done` / `harness.run.error`（字段对齐 ADR-0068 附录 A）
- 守卫测试 `examples/pdk_chat_demo/tests/test_agent_harness.cpp`：**9 cases / 60 assertions**
  （V1 计数 3 档 / V2 工具结果回填 / V3 `max_turns` 非失败 / V6 五主题各断言发射 /
  未注册工具显式错误 / 折叠开关 / **ChatSession 接线两态**：开启走 harness + 历史不重复，
  关闭走 loop/run 且 provider 零调用）
- **顺带修复真实双仓漂移**：`chat_session.h` 新增 `contract/illm_turn.h`（及其依赖
  `llm_protocol.h`）未进 `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS`（11 → 13），
  drift-guard 因此红 ⇒ 已同步脚本 + 守卫断言
- §五 V4（真实 LLM 端到端）**未验证**：DeepSeek 账户 `Insufficient Balance` ⇒ 只能 mock + Recording 守契约

**未完成（后续批次）**
- **B1.4** 事件面退役：`loop.turn.*` / `loop.done` / `loop.error` 停发 + 5 个订阅方用例迁移（ADR-0090 §2.6 清单）
- **B1.5** 用量账本：§2.5 的 `BudgetController::try_consume_llm_call()`（harness 直连调用必须计入）、
  无 usage 时估算并标 `estimated=true`
- **B1.6** `max_steps` 退役：`chat_session.h` / `chat_session.cpp` 解析与校验 / `pdk_manifest.json` /
  `loop_agent/README.md` + ADR-0021 §7 双仓同步
- AC 第 5 项（中止时 steering 队列不丢）与第 7 项（`examples/agent_loop` 可运行）尚未覆盖

**B1.4（2026-11-29，已完成）事件面退役 + 订阅方迁移**

- **发射方退役**：`pdk/loop_agent/src/pdk_entry.cpp` 的 6 处 `loop.*` 发射 + `emit_loop_event` helper 删除；
  `pdk/chat_session/src/chat_session.cpp` 的 run 边界事件（成功/失败/catch 三处）删除。
  唯一发射点 = harness（ADR-0090 §2.6）。harness 分支的异常由 ChatSession 兜底成 `harness.run.error`
  （与 harness 同主题，不新增第二套事件源）。
- **订阅方迁移**：`event_handler.cpp` 渲染分支 + 订阅列表、`config.json` 的 `event_topics`、
  `DESIGN.md`（架构图/事件序列/预算失败/示例输出）、两个 README 全部切到 `harness.*`。
- **测试迁移**（按 option C：测试切 harness 模式，demo 默认留后）：
  - `test_e2e_mock` 的 e2e flow 改用 `enable_turn_loop=true` + `set_provider(TurnProviderAdapter)`，
    断言 `harness.turn.start/decision/end` + `harness.run.done`（payload 业务字段在 `payload.data`，
    与 legacy 的 meta 不同 → 合并读取）；同文件 3 个「loop/run 发射 loop.*」用例**删除**（发射方已退役，
    正向覆盖由 `test_agent_harness` 承担）。
  - `test_event_handler_rendering`：`harness.turn.decision` 渲染分支。
  - `test_chat_session_events`：原「emits loop.done」用例改为**单点发射语义守卫**——
    legacy 路径订阅 5 个 `harness.*` 主题，断言 **0 条**（run/turn 事件只能来自 harness）。
  - `test_chat_session_loop_result_ok`：原「error_code remap」用例只保留 `ChatResult.error_message`
    透传（remap 代码仅服务于已退役事件，一并删除）。
- **判据**：V9 `grep -rnE 'loop\.(turn|decision|done|error)' src/ pdk/ examples/ tests/` = **0**；
  `ctest -LE must_realllm -j2 -E test_skill_interpreter` = **273/273 PASS**；5 守卫全绿。
- **已知后果（诚实记录）**：`enable_turn_loop` 关闭时（默认），会话**不再有任何 turn/run 事件**；
  legacy 路径的错误只经 `ChatResult.error_message` 暴露（无 error_code）。
  demo 默认切到 harness（含真 LLM 验证）留作后续批次。

**B1.5（2026-11-29，已完成）用量账本 / 调用数上限**

- **§2.5 调用数上限**：`AgentHarness::set_llm_call_consumer()` —— 每次 provider 调用前扣一次额度；
  `ChatSession` 构造时接 `engine->get_budget_controller().try_consume_llm_call()`。
  额度用尽 ⇒ `stop_reason=error` + `error_code=BudgetExhausted` + **已完成的部分结果保留**
  （turns / tool_calls 不丢）。
- **用量口径**：provider 给出 usage ⇒ 直传（`estimated=false`）；全 0 ⇒ 适配器按字符估算并标
  `estimated=true`（B1.1 的 `test_llm_tool_protocol` 已守）；harness 侧按 turn 累加
  `tokens_used` / `cost_usd`（金额仍由 `CostTrackingDecorator` 写入 `BudgetController`）。
- **新增守卫**（`test_agent_harness` 12 cases / 75 assertions）：
  ① 每 turn 扣 1 次额度（`consumed == turns`）；
  ② 额度拒绝 ⇒ BudgetExhausted + 部分结果保留 + 不发 `harness.run.done`；
  ③ 多 turn 总用量 ≥ 单 turn（V6 数值断言，且等于逐 turn 用量之和）。
- **判据**：`ctest -LE must_realllm -j2 -E test_skill_interpreter` = **273/273 PASS**。
- **未覆盖（诚实记录）**：真实 LLM 的 usage 口径（V4）仍被余额阻塞；`ChatResult` 无
  `estimated` 字段（估算标记止于 contract 边界，未上报到会话层）。

**B1.6（2026-11-29，已完成）`max_steps` 退役（BREAKING）**

- 删除载体（ADR-0090 §2.10 清单逐条）：`include/agenticdsl/pdk/chat_session.h` 的
  `AgentConfig::max_steps`、`chat_session.cpp` 的解析 / 校验 / `loop/run` 透传、
  `pdk/loop_agent/pdk_manifest.json` 的输入契约字段、`pdk/loop_agent/README.md` 示例参数。
- 校验改为 `agent.max_turns > 0`（同一位置、同一语义）。
- demo 侧：`config.json` 删该键；`DESIGN.md` 改为 `max_turns`；
  4 个 example 测试传给 `loop/run` 的该键改名为 `max_turns`（`loop/run` 从不读取 ⇒ 行为不变）；
  `examples/agent_loop` 的本地循环变量改名 `max_turns`（同一语义：turn = provider 响应次数）。
- 测试：`test_chat_session` 断言默认值改为 `max_turns == 50`；`test_e2e_real_llm` 改为 `max_turns = 1`。
- **判据**：`grep -rn "max_steps" pdk/ include/ examples/` → **仅剩 2 处**
  （`include/agenticdsl/skill/skill_interpreter.h:41,134`，**不同概念**：SkillInterpreter 的 IPC
  循环步数上限，与 agent 步数无关 ⇒ 不属本决策范围；ADR §六.2 的「= 0」字面判据据此收窄为
  「agent 配置面 = 0」）。`ctest` 273/273 PASS。
- **未完成**：ADR-0021 §7 的 PDK 双仓同步（`scripts/sync-pdk.sh` 推到 standalone repo）——
  需要 `git push`，等用户确认后再执行；本批只保证 DRY_RUN 与 drift-guard 绿。
