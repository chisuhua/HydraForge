# ADR-0090: turn/run 循环由 C++ Harness 持有，DSL 降级为单 turn 推理与编排

**日期**: 2026-11-28
**状态**: ✅ Approved（2026-12-16 作者批准翻牌 —— 决策未变；§五 Verification V1…V9 全勾；V8 于 2026-12-15 逐条核对兑现（§七.3）；翻牌依据见文末「2026-12-16 翻牌记录」；审稿：oracle 1 轮 REJECT（4 项文档一致性必改，已全闭）+ critic 1 轮 **APPROVE_WITH_CONDITIONS / 0 BLOCKER**（mergeable: yes），记录见 `.rddf/reviews/adr-0090.md` §八）
⏳ tracking: pending（change 目录名不含 0090 ⇒ ADR-TRACKING-01 占位；归档后改 shipped）
**作者**: HydraForge Solo Dev（AI agent 代拟；审稿记录见 `.rddf/reviews/adr-0090.md`）
**父决策**: [adr-0089-v1-4-amendment-soft-deprecate-cpp-agent-loops.md](adr-0089-v1-4-amendment-soft-deprecate-cpp-agent-loops.md)、[adr-0021-pdk-design.md](adr-0021-pdk-design.md) §3.2（Agent Loop 模板）
**法律关系**: 本 ADR **修订** ADR-0089 v1.4 的 canonical surface 结论（`:35`）与 must_realllm 镜像前置（`:100` / `:199` / `:290`），**其余条款（含 D6/D7 的 class 停用）不变**；载体 = 本 ADR 签批 commit 内同批改写 ADR-0089 v1.4 相应行，并在 ADR-0089 加「修订 by ADR-0090」指针（走 ADR-0089 v1.5 amendment 是等价替代，二选一，但 §七.1 统一按「签批时同批修订」执行）。
**关联 change**: `coding-agent-turn-loop`（`.rddf/improvements/coding-agent-turn-loop.md`（✅ SHIPPED，2026-12-16 翻牌））
**AC 映射**: `coding-agent-turn-loop` 的 AC-1…AC-7 ↔ 本 ADR §五 Verification 的 V1…V9（V8/V9 为本 ADR 追加的契约同步判据，无对应 AC）
**前置依赖**: [ADR-0091](adr-0091-native-tool-calling-protocol.md)（工具协议）—— **两 ADR 须同批评审、同批签批**

---

## 状态

✅ Approved（2026-12-16 作者批准翻牌 —— 决策未变；§五 Verification V1…V9 全勾；翻牌依据见文末「2026-12-16 翻牌记录」段；审稿：oracle 1 轮 REJECT（4 必改全闭）+ critic 1 轮 APPROVE_WITH_CONDITIONS / 0 BLOCKER）

> **翻牌依据**（2026-11-30，作者批准）：§二.1（turn 三态与计数口径）、§二.4（harness turn 体落点）、
> §二.6（事件面单点发射，`loop.*` 事件族已退役）、§二.10（`max_turns` / `max_steps` 退役）均已落地并有行为测试；
> **本次翻牌的决策内容一字未改**，仅事实登记与勾选兑现（§二.6 的裁决变更见下「修订记录 2026-11-30」）。
> 逐条复评见下方「实现现状（2026-11-30 复评）」；审稿留痕见 `.rddf/reviews/adr-0090.md`。
>
> ⚠️ **同批处理说明**：本次翻牌原只针对 ADR-0091（登记为 C7）；ADR-0090 存在**同款过期**
> （1.1 turn 体已落地却仍标「代码未实现」），按同一取证与同一作者批准一并翻牌，避免状态板自相矛盾。

> **修订记录 2026-11-30（本 ADR 唯一一次实质决策变更）**：§二.6 的 `harness.turn.*` / `harness.run.*` transcript 落盘
> 由「**另行裁决**」改为「**裁决为否**」（白名单保持 13 项、零代码、零行为变更；理由见 §二.6）。
> 作者显式批准（指令「现在做 C 裁决为否，只改 ADR 措辞」）并**显式覆盖 24h cooling-off**；oracle 审稿见 `.rddf/reviews/adr-0090.md` §七。
> 上方 `## 状态` 与「翻牌依据」里的「决策未变 / 一字未改」**仅指 2026-11-30 的状态翻牌**，不含本条。

**签批依据**（2026-11-28）：oracle 1 轮 + critic 3 轮（记录见 `.rddf/reviews/adr-0090.md`）。critic 终评 **APPROVE_WITH_CONDITIONS**（mergeable: yes），第 2 轮唯一 BLOCKER（ADR-0068 §决策 5 双发过渡）已闭合，6 项 SHOULD_FIX（S-A…S-F）与 2 项 NITS 已全部处置。

**签批同批已完成**（§七.1 全部 9 项）：ADR-0089 v1.4（canonical surface 并列 + 镜像目标改 harness + 「修订 by ADR-0090」指针）、3 处 `[[deprecated]]` 消息、ADR-0021 §3.2（单趟）、`DESIGN.md:337`/`:540`（不变量取代）、ADR-0068 附录 A + §决策 1/5、事件订阅方清单。（2026-11-29 更正段号与计数，无决策变更）

**实现前置**（§六）：D1/D2 修复、工具装载路径、ADR-0091 签批 —— **全部已完成**（2026-11-28 ~ 2026-11-30）。

### 实现现状（2026-11-30 复评）

**已兑现的判据**（勾选见 §五；每条都有行为测试）：

| 判据 | 证据 |
|------|------|
| V1 | `examples/pdk_chat_demo/tests/test_agent_harness.cpp`（「counts one turn per provider response」+「handles three serial tool calls」）+ `agent_harness.cpp:296-297` |
| V2 | 同文件「feeds tool results back into the next turn context」 |
| V3 | 同文件「max_turns is not a failure and reports a distinguishable stop_reason」+ `agent_harness.cpp:242-249` |
| V4a | 同文件「handles three serial tool calls」（mock 注册表 + 3 次带工具响应 + 1 次收尾 ⇒ 4 turn） |
| **V4**（真实 LLM） | **2026-11-30 实跑 `scripts/acceptance/phase1-coding-agent.sh`（DashScope qwen-plus）**：`turns=6, stop=settled, tokens=11673`，模型自主完成「读 AGENTS.md → 读/列文件 → 改 `src/calc.cpp` → 跑 ctest」并写出 `DONE.txt`；验收侧独立 ctest 通过（7/7 判据） |
| V6 | **core 树** ctest 全绿（275/275；全树口径见 `docs/active-status.md` 的 279）+ `test_agent_harness`「emits the five registered event topics」（`harness.turn.start` / `harness.turn.decision` / `harness.turn.end` / `harness.run.done` / `harness.run.error` 各有真实发射断言）+「accumulates usage across turns monotonically」+ `tests/test_e2e_mock.cpp:95-183`（事件断言在 :95-183，判据正文里 :246/:290/:334 为旧行号） |
| V9 | `grep -rn "loop\.turn\|loop\.decision\|loop\.done\|loop\.error" src/ pdk/ examples/` = **0 命中**（2026-11-30 实测） |
| V5 | **2026-11-30 落地**：harness 在每个 turn 结束后取一条 steering 消息注入下一轮（`agent_harness.cpp::set_steering_source` + `chat_session.cpp` 的队列接线）；中止 / error / max_turns 时把剩余队列**只读快照**写入 `HarnessRunResult::pending_messages`（`set_pending_snapshot`，**不消费**队列 ⇒ 「不丢」）。用例：`test_agent_harness` 的 `[pi-5]`/`[pi-6]`（4 例，含「run 内注入 steering」「follow-up 不注入、留给下一次 run」「中止快照」「settled 不回报」） |
| **V7** | **2026-12-02 落地**：`examples/agent_loop/agent_loop.cpp` 输出固定标记 `EXTERNAL_DRIVEN_LOOP`；运行期守卫 = ctest `examples_agent_loop_legacy_marker`（`scripts/acceptance/check-legacy-loop-marker.cmake`，断言退出码 0 + `Steps executed: 3` + 标记三者同时出现）；源码级守卫 = `tests/test_external_driven_loop_marker.cpp`（扫 `src/ include/ pdk/ examples/`，标记唯一归属 `examples/agent_loop/agent_loop.cpp`；harness 路径 4 文件零命中） |
| **V8** | **2026-12-15 落地（逐条核对）**：§七 **两栏 16 行**（7.1 的 9 行 + 7.2 的 7 行）**逐行取证** ⇒ **处置全部已落地**；核对同时查出 3 类陈旧引用（行号漂移 / 路径漂移 / 1 处契约未同步）⇒ **实测位置与订正清单见 §七.3**（§七 两栏原文保留作历史记录）。⚠️ 其中 ADR-0053 `:133` 的「validator 提前 return」注记**未同步**（缺陷已于 2026-12-02 E-A 修复）⇒ 已做**日期化订正**（只改实现现状描述，**不动不变量本身**） |

**未兑现的判据**：**已无** —— V8 于 2026-12-15 兑现（见上表末行）后，§五 Verification **V1…V9 全部勾选**。
⚠️ **2026-12-16 已翻牌**：作者批准由 🟡 Partial 翻为 **✅ Approved**（作者口语「Accepted」= 本仓状态词 `✅ Approved`）——
翻牌依据见文末 §八「2026-12-16 翻牌记录」；oracle + critic 审稿见 `.rddf/reviews/adr-0090.md`「2026-12-16 翻牌审稿」段。
（上一版此处「待裁决 / 本轮不代做」为 2026-12-15 的状态，已过时。）

> **注意**：§二.9 的「DSL 内不得复活双循环」不变量**未**因 1.1 落地而改变 —— DSL 仍是单趟编排器。

---

## 一、背景与问题

### 1.1 现象

一次 `ChatSession::chat()` 只调用一次 `loop/run`；`lib/loop/react.agent.md` 的 `observe` 节点直接 `next: [/main/end]`，整张图**单趟**结束。后果：

- 模型不能「调用工具 → 看结果 → 再决定」，只能一次性输出一个动作；
- `max_steps` 被传入但 `loop/run` 从不读取（`pdk/chat_session/src/chat_session.cpp:492-493` 传入，`pdk/loop_agent/src/pdk_entry.cpp:700-859` 的 `str_arg` 列表中无此项）⇒ `max_steps` 今天是**死参数**；
- `tokens_used` / `cost_usd` 不是真实账本：真实路径硬编码 0（`pdk_entry.cpp:851-852`），mock 路径写死 `42` / `0.001`（`pdk_entry.cpp:751-752`）；
- steering / follow-up 队列的消费者是「下一条输入」（`chat_session.cpp:880-922`），不是「当前 turn 结束后注入」。

### 1.2 为什么不能把循环放进 DSL（运行时证据）

| 尝试 | 实测结果 | 证据 |
|---|---|---|
| DSL 回边（`a → b → a`） | `Execution stopped: Unmet dependencies or cycles. Unexecuted nodes: ["/main/a","/main/b"]` | `topo_scheduler.cpp:205` 的 `executed_` 单趟拦截 + `build_dag`（`:71-135`）只统计 in_degree、无环检测 |
| 同一 `run()` 内多次执行节点 | 不可能（`executed_` 拦截重复入队，`:205`/`:266`） | 同上 |
| 跨 `run()` 迭代 | 可行，但**循环在调用方** | `examples/agent_loop/agent_loop.cpp:128-132`（外驱 `for` 循环） |
| DSL 内递归调用 `loop/run` | 不可行（子引擎只注册 4 个工具，`loop/run` 不在其中） | `pdk_entry.cpp:130-212` |

结论：**DAG 无环是本项目的硬约束，循环无法在 DSL 内表达**。这不是实现缺陷，是表达力边界。

### 1.3 本 ADR 的决策范围（收窄后可判定）

本 ADR 只决定 **turn/run 循环的归属**。以下三项**必须在同批评齐**，否则 Phase 1 不得开工：**事件面归属**（§二.6）、**上下文/历史归属**（§二.7）、**层级归属**（§二.4）。

---

## 二、决策

**turn/run 循环由 C++ Harness 持有；DSL 降级为「单 turn 推理 + 结构化编排」。**

### 2.1 三态定义与计数口径

- **step**：一次工具调用。
- **turn**：**一次 provider 响应** + 其派生的全部工具调用与结果（Pi 定义）。
- **run**：从用户输入到 `agent_settled`（无待办、无待执行工具、模型不再请求工具）为止的全部 turn。
- **计数口径（唯一定义）**：**turn 数 = provider 响应次数**；**一次响应内的 N 个并行 tool call 仍计 1 turn**。`max_turns`、V1 的轮次、V6 的 `total_tokens` 对比全部以此为准。
- **循环体**（Harness 持有）：`prompt → assemble → provider → tool calls → 执行 → 观察 → 判断继续`。
- **强制要求：harness turn loop 必须提供运行时开关**（可关闭并回落到「一次 chat 一次 DSL 执行」）——§四 回滚路径第 1 步依赖它；该开关与 §二.7 的「消息折叠」开关是**两个不同开关**。

### 2.2 DSL 是单趟编排器

DSL 图负责「这一轮要做什么」（多步推理、工具编排、结构化子图），**不负责「要不要再来一轮」**。`lib/loop/*.agent.md` 保持单趟拓扑不变。

### 2.3 与 ADR-0089 v1.4 的关系

ADR-0089 v1.4 停用的是 **class 形态**（`ReactLoop` / `PlanExecuteLoop` / `DEFINE_AGENT`）；本 ADR 新增的是 **layer 形态**（harness turn loop）。因此：

- **不复活** `ReactLoop` / `PlanExecuteLoop` / `DEFINE_AGENT`（仍软停用）；
- **显式承认存在第二个未被废弃的 loop 实现**：ADR-0089 v1.3 沉淀的共享 phase helper（`include/agenticdsl/pdk/agent_loops/loop_phases.h` 的 `run_plan_phase:39` / `run_execute_phase:82` / `run_verify_phase:107`，经 `loop/run_plan` / `loop/run_verify` 工具暴露）——它**不是** turn 循环持有者（单趟内的一个 phase，无跨轮次状态），故不违反 §二.9 不变量 3；
- **与 ADR-0089 的 class 停用决策（D6/D7）不冲突**；但其 **canonical surface 结论**（`:35`「公开 API canonical surface 收敛到 `lib/loop/*.agent.md` + `loop/run` 工具」）与 **must_realllm 镜像前置**（`:100` / `:199` / `:290`「镜像到 DSL 路径」）**按 §七 修订为「镜像到 harness 路径」**。

### 2.4 层级归属与物理落点

- **Harness = L4 内部结构**（`docs/specs/architecture.md` §2.2 的 L4 示例里已有 Loop Agent）⇒ **不新增 L3.5**，不动五层模型，不触发 §2.4 R1–R5 的层间依赖硬约束修订。objective 文档「新增 L3.5（**或视为 L4 内部结构**）」的两种读法定案为后者。
- **物理落点**：优先 `pdk/chat_session`（会话/预算/事件面齐全）；若抽出 `src/core/agent_session`，其位置按 L0/L4 判定，**不得**造成 L4 反向依赖 L2。
- **头文件依赖判定**：ADR-0021 §3.5「PDK 头文件仅依赖 `agenticdsl/contract/*.h`」——`ILLMProvider` 实际定义在 `src/common/llm/llm_types.h:84`（不在 contract/ 下）⇒ **harness 若落在 `pdk/chat_session` 内，必须经 contract 间接持有 provider，不得在 PDK 公开头里直接 include `common/llm/*`**；该约束不因本 ADR 放宽。

### 2.5 用量与预算口径

- 用量账本**复用既有机制**：`CostTracker::tokens_consumed` / `get_total_cost_usd()`（`src/modules/budget/budget_controller.h:56`）——**不必把 usage 穿过 `loop/run` 工具边界**。
- **前提**：harness 注入的 provider 仍经 `CostTrackingDecorator` 链（`src/common/llm/cost_tracking_decorator.cpp:40-42` 是唯一写入点）⇒ harness 不得绕过装饰器直连裸 provider。
- 口径 = **harness 直连 provider 的调用 + DSL 内部调用（`llm_call` / `generate_subgraph`）**。只取 harness 侧会让 `tokens_used>0` 变成假绿。
- harness 直连 provider 的调用**不进** DSL 的 `max_llm_calls`（`src/core/types/budget.h:31,83`）⇒ 必须复用 `BudgetController::try_consume_llm_call()`（`budget_controller.h:63`）。
- provider 不给 usage 时估算并标 `estimated=true`，不得写死常量。

### 2.6 事件面归属（单点发射 + 命名规范）

- **turn 事件由 harness 单点发射**，命名沿用本仓**点分**风格且满足 ADR-0068 §决策 5 的 `<domain>.<entity>.<verb>` 三段式：**`harness.turn.start` / `harness.turn.end`**。
- **`loop.decision`**（今天由 `pdk_entry.cpp:741`/`:810` 与 turn 事件同源同组件）→ **退役并登记为新名 `harness.turn.decision`**（三段式），与 turn 事件同点发射。
- **run 边界事件**：新增 **`harness.run.done` / `harness.run.error`**，取代今天由 ChatSession 发射的 `loop.done`（`chat_session.cpp:543`）/ `loop.error`（`:594` 主路径 / `:628` catch 路径，两处）。
- **`loop.turn.*` / `loop.done` / `loop.error` 状态 = 退役**（不是改派发射方）——避免同一 session 出现两套 turn 事件源。
  - **ADR-0068 §决策 5（`:115`「破坏性变更需新主题名 + 双发过渡期，旧主题标 `deprecated` 至少 1 个 Sprint」）的处置：本类变更豁免双发过渡**。理由：turn/run 事件整体搬迁到 harness，双发本身即「两套 turn 事件源」（同一 session 出现两份 `turn=1`），与单点发射纪律直接冲突；旧主题在此不是「订阅方待迁移」，而是「发射方消失」。该豁免随签批同批记入 ADR-0068 §决策 5（§七.1）。
  - **退役必须同批更新订阅方**（清单已按 critic 实测补全）：`examples/pdk_chat_demo/event_handler.cpp:52-115`（`:52`/`:68`/`:78`/`:81` 渲染分支；`:104-105` = `loop.turn.start`/`end`，`:108` = `loop.decision`，`:111-112` = `loop.done`/`loop.error`）；`examples/pdk_chat_demo/tests/test_e2e_mock.cpp:94-165` 与 `:246`/`:290`/`:334`；`examples/pdk_chat_demo/tests/test_event_handler_rendering.cpp:54`/`:86`；`examples/pdk_chat_demo/tests/test_chat_session_events.cpp:172`/`:186`；`examples/pdk_chat_demo/tests/test_chat_session_loop_result_ok.cpp:141` —— 否则「退役」与 V6「零回归」之间没有义务闭环（V6 已列）。
- 新增/退役/改派的事件**必须修订 ADR-0068 附录 A**（`:91` 发射方列 + `:185-190` 主题表；`:82` 明文要求「新增/修改主题必须 PR 修订本附录」）。
  - **不要动 `session_writer` 白名单**：`src/core/session_writer.cpp:31-48`（ADR-0079 v1.1 D6 的 13 主题表）**不含任何 `loop.*`**（`:42-43` 是 `tool.execution.*`）⇒ 退役 `loop.*` 无需改它。
    **`harness.turn.*` / `harness.run.*` 是否落盘 transcript —— 裁决（2026-11-30，作者批准）：不记录。**
    白名单保持 **13 项**，`kWhitelistedTopicCount` 不变。理由：
    1. transcript 是**持久化格式**：加主题 = 改文件内容，且旧二进制读新文件的前向兼容须作长期承诺
       （ADR-0079 明文要求「文件名含 `.v1.`，格式变更时递增版本号 / 加载时按版本号选择解析器」`adr-0079-unified-session-4scope.md:120-121`）；
    2. **能力上**已有两条替代观测路径 —— **机器侧** EventLog（`src/core/event_log.cpp:160` 以 `subscribe("*")` 全量订阅；`adr-0080:454`「全量 bus 事件 vs 会话结构事件」）
       与 **`fold_turns=false` 的会话树**（逐 turn 消息）。⚠️ 两条 sink 今天**均为 opt-in 且无生产调用方**（`src/core/engine.cpp:197` / `:228`）⇒ 这是「能力上已有」，不是「今天可观测」；
    3. `harness.turn.end` 的 payload 恒为 `turn` / `decision` / `text` / `tool_results[{tool,ok,tool_call_id}]`（`pdk/chat_session/src/agent_harness.cpp:332-336` / `:448-452`；`adr-0068:186`），
       **不含 token / cost / 耗时与 `llm.*` 关联键**；`harness.run.done` 同样只有 `session_id` / `stop_reason`（`adr-0068:188`）⇒ 落盘也无法替代成本与时序溯源。
    **守卫**：该不变量由 `src/core/types/session_writer_config.h:25`（`kWhitelistedTopicCount = 13`）与 `tests/test_session_writer.cpp:92`/`:207-210`（`REQUIRE(topics.size() == 13)`）锁死。
    本裁决**只回答「落不落 transcript」**；「chat 路径是否启用 `SessionWriter`」是另一件事
    （见 `.rddf/improvements/coding-agent-harness-transcript-topics.md` 的 **D 条**，由其 OpenSpec change 承载），**不改变本裁决**，启用后**无需复审**。

### 2.7 上下文/历史归属

- 一次 `chat()` 若产生 N 个 turn，会 push N 条 assistant 消息（今天 `chat_session.cpp:531-540` 每次调用追加一条）⇒ `SessionManager` / compaction 的「user/assistant 成对」假设被打破。
- **harness 拥有消息序列**：一次 chat 内的多 turn 折叠为「一条 assistant 消息 + 工具结果」；DSL 只读写 working context。
- **兼容开关（chat 级语义）**：开关打开时，**一次 chat 内的全部 turn 折叠为一条 assistant 消息**（= 今天的语义）；关闭时保留逐 turn 消息。默认 = **打开**（保持今天语义，避免破坏既有会话格式）。**工具结果在折叠模式下的落点 = 只进 working context 与 assistant 消息载荷，不单独落 `role:"tool"` 消息**（与 §四「仅开关关闭时产生逐 turn 历史」一致）。

### 2.8 与 demo 级不变量的关系

`examples/pdk_chat_demo/DESIGN.md:337` 与 `:540` 两处写着「不存在绕过 DSL 的 direct-LLM 路径」。harness turn 体（assemble → provider）**就是** direct-LLM 路径 ⇒ 本 ADR **取代该不变量**，且必须在签批时同步改写这两处（不得留空）。

### 2.9 不变量（防止实现期从 turn 层复活「双循环」）

1. **meta-loop 只能在单 turn 内发生**：`generate_subgraph` 产生的动态图其轮次**不计入 turn 计数**，且**每 turn 复位**。⚠️ 该复位在当前代码下**不成立**（D1/D2 跨 turn 污染未修）⇒ 列为**实施前置**（§六）：D1/D2 修复先于 harness 多 turn 验收。
2. **YIELD / `resume_yield` 不作为 turn 边界**：续跑点只在 turn 内部，harness **不感知** `resume_yield`（`topo_scheduler.cpp:250-263`、`:884-906`）。注意 `paused_at` 在生产路径**已被关闭**（`execution_session.cpp:248-253`「Autonomous 模式跳过 paused_at」，而 `loop/run` 正以 `ExecutionFlag::Autonomous` 运行，`pdk_entry.cpp:815`）——ADR 不得依赖 `paused_at`。
3. **DSL 内不得出现「决定是否再来一轮」的表达**（回边/自环/静态展开 N 段均禁止）。
4. **共存期最多一个循环持有者**：选项 F 形态存在期间，`loop/run` 内的 `while` 与 harness turn loop **不得同时持有一轮决策权**（见 §三 F 行与 §四 回滚顺序）。

### 2.10 `max_turns` 与 `max_steps`

- `max_turns`（harness 轮次上限）用尽**不是失败**：返回可区分的 `stop_reason=max_turns` + 已完成的部分结果，**不置 `ok=false`**（今天 ChatSession 的错误路径不追加 assistant 消息（`chat_session.cpp:582-600`）⇒ 用户看不到已完成的工作）。
- **`max_steps` 废弃**：今天**无语义消费者**（`loop/run` 从不读取），但**仍被解析、校验并透传**——载体：`include/agenticdsl/pdk/chat_session.h:125`（`int max_steps = 50`，公开 API）、`pdk/loop_agent/pdk_manifest.json:22`（工具输入契约）、`pdk/chat_session/src/chat_session.cpp:132` / `:200-201`（`<=0` 抛异常）/ `:493`（透传）。其语义**并入 `max_turns`**；上述载体与 `pdk/loop_agent/README.md:47` 同批删除，并按 ADR-0021 §7 同步 PDK 双仓。DSL 内的「单趟步数」若需要，由 DSL 自身的节点结构表达，不复用该名。

### 2.11 `manifest.entry_tool` 契约

若 harness 成为 agent 入口，「agent = 一个 entry_tool」的描述符语义（`include/agenticdsl/pdk/manifest.h:38` + `manifest_validator.cpp:227-236`；demo 侧 `DESIGN.md:423-430` 的 `desc.entry_tool = "loop/run"`）需要修订。
  > **2026-11-30 事实订正（T2，无决策变更）**：该契约的决策源是 **ADR-0052**（§决策 1 示例 `:61` + §决策 2 必填字段表 `:87`）与 **ADR-0053**（`AgentDescriptor::entry_tool` `:82` / 必填判据 `:101` / 不变量 `:131`），
  > **不是 ADR-0082**；ADR-0082 已于 2026-08-21 **✅ Approved**（不是「搁置」，该措辞源出 `:20` 的 2026-08-12 v1.1 历史注记），且其正文 **0 次**提及 `entry_tool`。
  > **2026-12-02 收敛（作者裁定 E-A）**：`entry_tool` 重定义为**描述性**「主入口能力」
  > （跨 Agent 调用的默认目标 + 展示/检索用途），**不是**「宿主必须从它启动该 Agent」的规定 ——
  > 已写入 ADR-0052 与 ADR-0053 的「修订记录 2026-12-02」；7 份 manifest 零改动。
  > 顺带登记的实现缺陷（`manifest_validator.cpp:227-238` 校验失败后提前 return 吞掉后续可选字段校验）
  > **另立实施项**，不属本决策。归属见 §七.2 对应行。

---

## 三、选项对比表

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. C++ Harness 持有循环（选中）** | ✅ 采纳 | turn/run 边界、事件面、用量账本、steering 注入时机四处有唯一归属；turn 边界能**跨越一次 DSL run**（chat 语义）；不动 `topo_scheduler` 单趟语义，回归面小 |
| B. DSL 图持有循环（回边 / 自环 / 静态展开） | ❌ 否决 | 三种表达方式运行时全部失败（§1.2）；要支持就得把调度器改成图灵机，破坏「拓扑调度 + 预算 + 快照」整套设计 |
| C. 两者并存（DSL 可选开环 + harness 也开环） | ❌ 否决 | 双循环语义重叠，`max_turns` 与 `max_steps` 谁说了算不可判定；ADR-0089 v1.4 刚把 loop 语义收敛到一处，立刻引入第二处是倒退 |
| D. 纯外驱循环（保持今天形态） | 🟡 采纳为 fallback | 成本最低（`examples/agent_loop` 已是该形态，Phase 0.7 已修好可运行）；但生产 chat 路径拿不到 turn 边界、用量账本与 steering 注入时机 |
| E. 引入外部 agent 框架做循环 | ❌ 否决 | 两套会话模型 + 新运行时依赖，与现有 `ChatSession`/`SessionManager`/事件面重复造轮子 |
| **F. turn 循环放进现有 `loop/run` 工具内部** | 🟡 采纳为**harness 落地前的临时形态**（不作主线） | **不等价**：turn 形状被 `react.agent.md` 的 decide/act/observe 绑死；循环生命周期被包在一次 DSL 执行内，**无法承载跨 run 的 chat 语义与 steering 注入**；且把 agent core 放进 loop plugin ⇒ 层次倒挂（ADR-0021 §3.5）。**时序**：Phase 0 可先落 F（拿到最小可用的多轮），Phase 1 harness 落地时**移除 F**（`loop/run` 恢复单 turn、不持循环），退出期间不得与 harness 并存（§二.9 不变量 4） |
| G. ChatSession 内循环（不新增层） | ❌ 否决（成本最低但定位冲突） | ChatSession 会同时是 agent core + session 前端 + CLI 输入源三者合一，与其「会话层」定位冲突；作为 F 的同族备选记录在案 |

---

## 四、后果 / 代价

### 正面

- turn/run 边界、`max_turns` 强制、steering 注入时机、用量账本四件事有唯一归属；
- `topo_scheduler` 单趟语义不变 ⇒ Phase 1 不触碰最敏感的调度内核；
- DSL 保留全部编排能力（多步推理、子图、fork/join），不丢既有资产；
- 与 ADR-0089 的 **class 停用决策（D6/D7）不冲突**；其 canonical surface 结论按 §七 修订。

### 负面 / 代价

- 新增 Harness 结构（落在 L4 内部），`ChatSession::chat()` 语义从「一次 DSL 执行」变「一次会话轮次」⇒ **公开行为变化**，需迁移说明；
- 一次 chat 可能 push N 条 assistant 消息（§二.7）⇒ 历史结构变化，影响 `SessionManager` / compaction / 回放；
- ADR-0089 v1.4 的 canonical surface 结论 + `DESIGN.md:337`/`:540` 不变量需要**同步修订**（§七）；
- `lib/loop/*.agent.md` 的 `agent_loop:` 字段是惰性元数据（parser/engine 零引用）⇒ 必须删除或标注「仅标签」；
- 用量语义变化：`tokens_used` 从常量变成真实值 ⇒ 依赖旧行为的预算/压缩逻辑需复核。

### 风险

| 风险 | 缓解 |
|---|---|
| 事件面双发（harness 与 `loop/run` 各发一份 turn 事件） | §二.6：turn 事件单点发射；`loop.decision` 退役并登记为 `harness.turn.decision`；`loop.turn.*`/`loop.done`/`loop.error` **退役**；ADR-0068 附录 A 修订（**白名单不含 `loop.*`，无需改动**；`harness.*` **不落 transcript** —— 2026-11-30 裁决为否，见 §二.6） |
| 违反 demo 级「无 direct-LLM 旁路」不变量 | §二.8：本 ADR 显式取代该不变量并同步 `DESIGN.md:337`/`:540`（不留空） |
| 历史结构被多 turn 破坏（成对假设） | §二.7：harness 拥有消息序列 + chat 级兼容开关默认打开 |
| Harness 循环放大 token 消耗 | §二.5 用量真实化 + `max_turns` 强制 + `try_consume_llm_call()` 计入 harness 侧调用 |
| 与 ADR-0091 的协议切换耦合 | 两 ADR 同批评审、同批签批；ADR-0091 未签批前不写协议相关代码 |
| meta-loop 残留跨 turn 污染 | §二.9 不变量 1 + **实施前置**：D1/D2 修复先于多 turn 验收 |
| YIELD/续跑点被当成 turn 边界 | §二.9 不变量 2（`paused_at` 生产路径已关闭，不可依赖） |
| 「双循环」从 turn 层复活 | §二.9 不变量 3/4 + §三 选项 C/F 的裁决写进实现评审清单 |
| 选项 F 与 harness 并存导致两套 turn 事件源 | §二.9 不变量 4 + F 的退出路径（Phase 1 移除 F） |

### 回滚路径

**触发条件**（任一）：Phase 1 多 turn 验收连续 2 轮不过；用量账本无法闭合（harness 侧与 DSL 侧对不上）；事件面无法在单点收敛（同一 session 仍见两套 turn 事件源）。

**回滚粒度与顺序**（从后往前，先停新机制再还原旧机制）：
1. 关闭 harness turn loop（配置开关）⇒ 回到「一次 chat 一次 DSL 执行」；
2. `loop/run` 恢复发射 `loop.turn.start/end` + `loop.decision`（撤销 `harness.turn.decision`）；`loop.done`/`loop.error` 回到 ChatSession；
3. ADR-0068 附录 A 还原（移除 `harness.*` 登记，恢复 `loop.*` 发射方）；
4. ADR-0089 canonical surface + 3 处 `[[deprecated]]` 消息还原（§七「签批时同批修订」栏）；
5. `examples/pdk_chat_demo/DESIGN.md:337`/`:540` 还原；
6. 选项 F 的关闭已在第 1 步完成（`先关 F、再关 harness`，见 §二.9 不变量 4）；本步无额外动作。

**不可回滚项**：**默认路径下无持久化差异**（§二.7 兼容开关默认打开 ⇒ 一次 chat 折叠为一条 assistant 消息，与今天一致）；仅当开关被关闭时产生的逐 turn 历史**不可回折**为一条。provider 协议层已切换的 `GenerationRequest` / `GenerationResult` 新字段为 **additive**，不回滚 ABI 即可关停。

**回滚后状态** = §二.7 兼容开关默认语义（一次 chat = 一条 assistant 消息）⇒ 天然可逆。

---

## 五、Verification（可勾选验收判据）

> 前瞻判据（签批后由实施 change 逐条兑现）。**已勾选者的实测证据见下方「实现现状（2026-11-30 复评）」**；
> 未勾选者表示「决策已定、实现未做或环境不可达」—— 不是「判据不存在」。

- [x] **V1**（AC-1）：mock provider 脚本「无工具 / 1 工具 / 3 工具串行」⇒ 按 §2.1 计数口径（turn = provider 响应次数），**3 次带工具的 assistant 响应 = 3 turn**（脚本另加 1 次收尾文本响应 ⇒ 共 **4 turn**）；断言结构性性质——工具结果进入下一轮上下文、轮次计数单调递增、`agent_settled` 正确触发。
  > **2026-11-30 事实订正（判据措辞，无决策变更）**：签批时写的「3 工具串行 = 3 次 assistant 响应 = 3 turn」把「3 次工具调用」与「3 次响应」混为一谈；实现侧的口径是 **turn = provider 响应次数**（§2.1 唯一定义未变），实测 `turns == 4`（3 次带工具 + 1 次收尾）。
- [x] **V2**（AC-2）：同一 mock 会话中，第 2 轮 LLM 请求的上下文**包含**第 1 轮的工具结果。
- [x] **V3**（AC-3）：`max_turns=2` 时第 3 轮不发起，返回 `stop_reason=max_turns` + 部分结果，且 **`ok` 不为 false**。⚠️ 与提案 `coding-agent-turn-loop.md` 的 AC-1（固定 turn 数 1/2/4）/ AC-3（「返回明确错误码」）**表述不同** ⇒ 立项时按本 ADR 回填提案。
- [x] **V4a**（新增，mock 判据，不依赖工具装载路径）：mock 工具注册表 + 3 次带工具的响应（+1 次收尾 ⇒ **4 turn**）⇒ 上下文累积 + 退出码 0。
- [x] **V4**（AC-4）：真实 LLM 完成「读文件 → 改文件 → 跑命令」≥3 turn 且 `tokens_used > 0`。⚠️ **2026-11-30 事实订正（无决策变更）**：签批时记的阻塞「工具装载路径尚不存在（`agent_cfg.tools` 透传后被丢弃）」**已不成立** —— 声明集通路已落地（`tool_declarations.h` + `agent_harness.cpp:288`），当前唯一阻塞是**环境**：DeepSeek 账户 `Insufficient Balance`。Recording Provider 守卫已就位（`test_llm_tool_protocol.cpp` 断言请求体 JSON，CI 无 key 可跑）。⚠️ **2026-12-16 订正**：上句「当前唯一阻塞」已过时 —— V4 已由 DashScope `qwen-plus` 实跑通过（turns=6 · settled · tokens=11673，见「实现现状」段 `:47`）⇒ 与 `docs/README.md:106`「V4 真实 LLM 已跑通」一致；判据 `[x]` 的语义未变。
- [x] **V5**（AC-5）：中止时 `steering_queue` 的非空消息仍可被读取（不丢）。
  > **2026-11-30 落地（无决策变更）**：harness 新增两条宿主接缝 —— `set_steering_source`（turn 边界取消息）
  > 与 `set_pending_snapshot`（未 settled 终止时**只读**快照剩队列）。`pending_messages` 走 `HarnessRunResult` /
  > `ChatResult` 回吐给宿主，队列本身不被消费 ⇒「不丢」既有机制 + 专门用例均已就位。
- [x] **V6**（AC-6）：`lib/loop/*.agent.md` 既有测试全绿；`test_pdk_chat_session*` 零回归；`tests/test_dsl_semantics.cpp`（30 cases）全绿；**5 个事件断言用例**（`tests/test_e2e_mock.cpp:95-183`、`test_event_handler_rendering.cpp:54`/`:86`；⚠️ 签批时写的 `:246`/`:290`/`:334` 为旧行号，该文件仅 262 行）与退役**同批**更新；**且每个新主题（`harness.turn.start` / `harness.turn.end` / `harness.turn.decision` / `harness.run.done` / `harness.run.error`）各配一个断言真实发射的测试**（ADR-0068 §决策 6 的测试契约）。**加数值断言**：多 turn 下 `total_tokens` ≥ 单 turn 的 `total_tokens`。
- [x] **V7**（AC-7）：迁移期 fallback 形态 `examples/agent_loop` 退出码 0 且输出含固定标记 **`EXTERNAL_DRIVEN_LOOP`**；该标记**不得**出现在 harness 路径输出中。可直接挂在既有 `examples_agent_loop_smoke`（`tests/CMakeLists.txt`）。
  > **2026-12-02 落地（事实登记，无决策变更）**：`examples/agent_loop/agent_loop.cpp` 输出该标记；
  > 运行期判据 = `examples_agent_loop_legacy_marker`（ctest，`scripts/acceptance/check-legacy-loop-marker.cmake`
  > 用 `execute_process` 抓真实 stdout，断言**退出码 0 + `Steps executed: 3` + 标记三者同时出现**）。
  > ⚠️ **不能**把两个标记拼进同一个 `PASS_REGULAR_EXPRESSION` —— 该属性是**列表**（多项之间是 OR 而非 AND），
  > 拼成 `"A;B"` 会退化成「任一命中即过」（实测踩过：删掉 B 仍然 PASS）⇒ 改用脚本断言 AND 语义。
  > 「标记不得出现在 harness 路径输出中」由 `tests/test_external_driven_loop_marker.cpp` 以**源码级**断言承担
  > （扫 `src/ include/ pdk/ examples/`，标记的唯一归属是 `examples/agent_loop/agent_loop.cpp`；
  > harness 路径 4 个文件零命中）—— 比运行期更强（连「先打印再删」都堵死）且零外部依赖。
- [x] **V8**（契约同步，随签批 commit 落地）：ADR-0089 v1.4 `:35`/`:100`/`:199`/`:290`、3 处 `[[deprecated]]` 消息、`ADR-0021 §3.2`、`DESIGN.md:337`/`:540`、`pdk/loop_agent/README.md:35`/`:47`、`docs/specs/architecture.md:84-85`/`:153-161`/`:461`、objective `:53`/`:57`/`:64`、ADR-0068 附录 A —— 逐条核对 §七 两栏。**`session_writer` 白名单不在本判据内**（2026-11-30 **裁决为否**：`harness.*` 不落 transcript，§二.6 / §七.2）。
  > **✅ 2026-12-15 逐条核对完成**：§七 **两栏 16 行**（7.1 的 9 行 + 7.2 的 7 行）**逐行取证** ⇒
  > **处置全部已落地**；核对同时查出 **3 类陈旧引用**（行号漂移 / 路径漂移 / 1 处契约未同步）
  > ⇒ **实测位置与订正清单见 §七.3**（§七 两栏原文保留作历史记录）。
  > ⚠️ 其中 ADR-0053 `:133` 的「validator 提前 return」注记**未同步**（缺陷已于 2026-12-02 E-A 修复）
  > ⇒ 已做**日期化订正**（只改实现现状描述，**不动不变量本身**）。
- [x] **V9**（事件单点，可机判，**Phase 1 验收时生效**；选项 F 存续期不适用——F 期间 `loop/run` 仍发 `loop.turn.*`）：`grep -rn "loop\.turn\|loop\.decision\|loop\.done\|loop\.error" src/ pdk/ examples/` 的命中数必须为 **0**；`tests/` 内仅允许标注 `[retired-topic]` 的守护用例；`docs/` 不计。harness 路径下同一 session 只出现 `harness.turn.*` / `harness.run.*`。

---

## 六、关联、前置与后续

- **实施前置**（未完成则多 turn 验收不成立）：
  1. `generate_subgraph` 的 D1/D2 修复（`dsl-generator-loop-hardening`）——「每 turn 复位」不变量的前提；
  2. **工具装载路径**（`agent_cfg.tools` 不再被丢弃）——V4 的前提；
  3. ADR-0091 签批（协议语义）——V1 的 turn 计数依赖它。
- 本 ADR 只决策**归属**；接口形状、事件面细节、预算接入属 `coding-agent-turn-loop` 的 change 范围（`max_steps` 的废弃已在 §二.10 定案，不留给 change）。
- 与 [ADR-0091](adr-0091-native-tool-calling-protocol.md) 互为前置、同批签批。
- `generate_subgraph` 元循环与本决策正交（模型写程序 ≠ 模型选动作），但共享轮次/预算/终止判据 ⇒ 不变量见 §二.9。

---

## 七、被本 ADR 触及的既有契约

### 7.1 签批时同批修订（随翻牌 commit）

| 契约 | 位置 | 处置 |
|---|---|---|
| ADR-0089 v1.4 canonical surface | `adr-0089-v1-4-...md:35` | 修订：harness 路径并列，不再是唯一 |
| ADR-0089 v1.4 must_realllm 镜像前置 | 同上 `:100` / `:199` / `:290`（D9 相关） | 修订：镜像目标改为 harness 路径 |
| 已 ship 的 `[[deprecated]]` 引导消息 | `include/agenticdsl/pdk/agent_loops/react_loop.h:47-49`、`plan_execute_loop.h:69`、`include/agenticdsl/pdk/agent_macros.h:145-147` | 修订：与新 canonical surface 一致（否则编译器仍引导用户去用被降级的 `loop/run`） |
| ADR-0021 §3.2 Agent Loop 模板 | `docs/adr/adr-0021-pdk-design.md:212-228`（`:220` 仍写 `React, // 思考 → 行动 → 观察 → 重复`） | 修订：改为「单趟」 |
| demo 级「无 direct-LLM 旁路」不变量 | `examples/pdk_chat_demo/DESIGN.md:337`、`:540` | **取代**并改写 |
| ADR-0068 事件契约附录 A | `docs/adr/adr-0068-event-emission-contract.md:91`（发射方列）、`:185-190`（主题表） | 修订：退役 `loop.turn.*`/`loop.done`/`loop.error`，登记 `harness.turn.*`/`harness.run.*`，`loop.decision` 退役并登记为新名 `harness.turn.decision` |
| ADR-0068 §决策 5（双发过渡） | 同上 `:115-116` | **修订：turn/run 事件整体搬迁豁免双发过渡**（双发即两套 turn 源） |
| ADR-0068 §决策 1（管辖域列表）+ §决策 5（命名规范） | 同上 `:65` / `:117`（§决策 5「主题命名」条） | 修订：域列表以 **`harness.*`** 取代已整族退役的 `loop.*`（保持 §决策 5「7 个 domain」计数成立）；命名仍遵 `<domain>.<entity>.<verb>`（5 个新主题名见 §二.6） |
| 事件订阅方（demo + 测试） | `examples/pdk_chat_demo/event_handler.cpp:102-115`；`examples/pdk_chat_demo/tests/test_e2e_mock.cpp:246`/`:290`/`:334`；`tests/test_event_handler_rendering.cpp:54`/`:86` | 同批改为新主题（否则「退役」与 V6「零回归」之间无义务闭环） |

### 7.2 实施期同步（V8 核验）

| 契约 | 位置 | 处置 |
|---|---|---|
| 「`loop/run` 是顶层循环执行器」 | `pdk/loop_agent/README.md:35` | 改为「单 turn 执行器」 |
| 事件时序说明 | `pdk/loop_agent/README.md:221-222`（`loop.turn.start → loop.decision → loop.turn.end`） | 改为 `harness.*` 时序 |
| 输入契约（`max_steps`） | `pdk/loop_agent/README.md:47` | 删除 `max_steps`（语义并入 `max_turns`） |
| 架构层级图与 ReAct 措辞 | `docs/specs/architecture.md:84-85`、`:153-161`、`:461` | 不新增层；`:461` 的「循环」改为「单趟 ReAct 步骤」 |
| objective 的层级读法 | `docs/architecture/2026-11-27-coding-agent-objective.md:53`、`:57`、`:64` | 改为「L4 内部结构」（不再写「新增一层 L3.5」） |
| session transcript topic 白名单 | `src/core/session_writer.cpp:31-48`（`:42-43` = `tool.execution.*`，白名单**无** `harness.*` / `loop.*`） | **裁决为否（2026-11-30，作者批准）**：`harness.*` **不**进入 transcript，白名单保持 13 项（见 §二.6 三条理由）。「chat 路径启用 `SessionWriter`」见 `.rddf/improvements/coding-agent-harness-transcript-topics.md` 的 **D 条**，不改变本裁决 |
| 描述符 entry_tool 语义 | `include/agenticdsl/pdk/manifest.h:38`、`src/modules/pdk/manifest_validator.cpp:227-238` | **已收敛（2026-12-02，E-A）**：语义重定义写入 ADR-0052/0053 修订记录；决策源 = **ADR-0052 §决策 1 示例 `:61` / §决策 2 必填字段 `:87` / ADR-0053 `:82`/`:101`/`:131`**（不是 ADR-0082；后者 2026-08-21 ✅ Approved 且 0 次提及 `entry_tool`）。⚠️ validator「提前 return 吞后续校验」缺陷另立实施项 |

### 7.3 V8 逐条核对结果（2026-12-15 实测）

> **核对范围**：§7.1 的 **9 行** + §7.2 的 **7 行** = **16 行**，逐行取证（读当前文件内容 + grep）。
> **结论**：**16 行的「处置」全部已落地**（substantive done）⇒ V8 判据成立。
> ⚠️ 但核对同时发现 **3 类陈旧引用**（位置列的行号漂移 / 路径漂移 / 1 处契约未同步）——
> 上两栏的「位置」列**原文保留**（历史记录），**实测位置**以本表为准。

| §七 行 | 原引用位置 | 实测位置（2026-12-15） | 处置落地 | 订正 |
|---|---|---|---|---|
| 7.1-1 | ADR-0089 v1.4 `:35` | `:37`（`+ new_up` 行） | ✅ 含「[修订 by ADR-0090: 改为「DSL 单 turn 路径 + harness turn loop 并列」]」 | 行号 +2 |
| 7.1-2 | ADR-0089 `:100`/`:199`/`:290` | `:100-102` / `:199` / `:296` | ✅ 三处均含「[修订 by ADR-0090: … harness 路径]」 | 第 3 处 `:290`→`:296` |
| 7.1-3 | `react_loop.h:47-49`、`plan_execute_loop.h:69`、`agent_macros.h:145-147` | **行号全对** | ✅ 三处 `[[deprecated]]` 消息均含「or the **harness turn loop** (ADR-0090)」 | 无 |
| 7.1-4 | ADR-0021 `:212-228`（`:220`） | `:212-231`（`:220`） | ✅ `:220` = 「**单趟**；多轮由 harness turn loop 持有, per ADR-0090」 | 无 |
| 7.1-5 | demo `DESIGN.md:337`、`:540` | `:337`（取代块）/ `:542` | ✅ 两处均含 ADR-0090 取代说明 | `:540`→`:542` |
| 7.1-6 | ADR-0068 `:91`（发射方列）、`:185-190`（主题表） | `:90-91` / `:187-228` | ✅ 5 个 `harness.*` 主题 ✅ 登记 + `loop.*` ⛔ 退役行（含「豁免双发过渡」） | 附录 A 起点 `:185`→`:187` |
| 7.1-7 | ADR-0068 `:115-116`（双发过渡） | `:126` | ✅ 「**豁免**（2026-11-28，ADR-0090 签批）…豁免双发过渡」 | `:115-116`→`:126` |
| 7.1-8 | ADR-0068 `:65` / `:117` | `:65`（+ `:69` 注）/ `:127` | ✅ 域列表以 `harness.*` 取代（**不与 `loop.*` 并列**）；命名仍 `<domain>.<entity>.<verb>` | `:117`→`:127` |
| 7.1-9 | `event_handler.cpp:102-115`；`test_e2e_mock.cpp:246`/`:290`/`:334`；`tests/test_event_handler_rendering.cpp:54`/`:86` | `event_handler.cpp:131-145`（订阅表）；`test_e2e_mock.cpp:95`/`:115`/`:173-186`；**`examples/pdk_chat_demo/tests/test_event_handler_rendering.cpp:54`/`:86`** | ✅ 三处订阅/断言全部用 `harness.*`（`loop.*` 零命中） | 行号漂移 + **路径漂移**（两个测试文件已移入 `examples/pdk_chat_demo/tests/`） |
| 7.2-1 | `loop_agent/README.md:35` | `:35`（+ `:37-39` 修订块） | ✅ 标题即「`loop/run`（**单 turn 执行器**）」 | 无 |
| 7.2-2 | `loop_agent/README.md:221-222` | `:222-228` | ✅ 「本插件不再发射任何 turn/run 事件」+ harness.* 5 主题 + 「`loop.*` 整族退役」 | `:221-222`→`:222-228` |
| 7.2-3 | `loop_agent/README.md:47` | `:43-55`（输入契约全段） | ✅ `max_steps` 在该 README 内 **0 命中**（已删）；步数上限语义在会话层 `agent.max_turns`（单 turn 工具本不需要） | 行号语义改述（原引用指向已不存在的键） |
| 7.2-4 | `architecture.md:84-85`、`:153-161`、`:461` | `:84-85` / `:153-161` / `:461` | ✅ `:85` 与 `:461` = 「**单趟 ReAct 步骤**」；`:153-161` 层级表无新增层 | 无 |
| 7.2-5 | objective `:53`、`:57`、`:64` | `:53` / `:57` / `:64` | ✅ 「Harness 是 **L4 的内部结构**」「**不新增 L3.5 层**」 | 无 |
| 7.2-6 | `session_writer.cpp:31-48`（`:42-43`） | `:31-48`（`:42-43`） | ✅ 13 项白名单，`tool.execution.*` 在 `:42-43`，**无** `harness.*` / `loop.*` | 无 |
| 7.2-7 | `manifest.h:38`、`manifest_validator.cpp:227-238` | `:38` / `:227-240` | ✅ `entry_tool` 字段在案；validator **不再提前 return**（`:237-239` 注释明写「记错误后**继续**校验后续可选字段」）；守卫 `tests/test_pdk_manifest_validator.cpp:364`「entry_tool error does not mask later optional-field errors」断言两条错**同时**出现 | ADR-0053 两处行号（`:101`→`:103`、`:131`→`:133`）+ ⚠️ **1 处契约未同步已订正**（见下） |

> **⚠️ 核对中发现的唯一「契约未同步」**：ADR-0053 `:133` 的不变量表注记仍写
> 「**⚠️ 实现缺陷**：`manifest_validator.cpp:227-238` 校验失败后**提前 return**，吞掉后续可选字段校验」
> ⇒ **该缺陷已于 2026-12-02（E-A）修复**（`:237-239` + 回归用例），但 ADR-0053 的注记**未同步**。
> ⇒ **已做日期化订正**（2026-12-15，原文保留，见 ADR-0053「修订记录 2026-12-15」）。
> ⚠️ 该订正**只改「实现现状的描述」**，**不改动不变量本身**（`entry_tool ∈ provided_tools` 仍成立，
> 验证时机不变）⇒ **属描述性措辞订正，不是决策变更**。

---

## 八、2026-12-16 翻牌记录（🟡 Partial → ✅ Approved）

- **作者批准**：2026-12-16（用户指令原文：「3 项状态上调仍未动：coding-agent-turn-loop → SHIPPED、coding-agent-extension-surface → SHIPPED、ADR-0090 → Accepted」；作者口语「Accepted」对应本仓状态词 `✅ Approved`）。
- **无需 24h cooling-off**：本次是**状态翻牌、不是新决策**（沿用 ADR-0072 同款翻牌记载口径）。
- **翻牌性质**：**状态翻牌，决策一字未改**（§二 决策、§三 选项表、§四 后果/代价、§五 Verification 文本均未改）。
- **判据**：§五 Verification V1…V9 全部 `[x]`（V8 的逐条核对结果见 §七.3，2026-12-15）。
- **审稿**：oracle 1 轮 REJECT（仅文档一致性返工：4 必改全闭）+ critic 1 轮 APPROVE_WITH_CONDITIONS / 0 BLOCKER（mergeable: yes）；记录见 `.rddf/reviews/adr-0090.md`「2026-12-16 翻牌审稿」段。
- **关联 change**：`coding-agent-turn-loop` 同日翻为 ✅ SHIPPED。
- **历史状态行（原文保留，仅作留痕）**：

> **状态**: 🟡 Partial（2026-11-30 翻牌 —— **翻牌本身**决策未变（§二.6 的 transcript 裁决另见「修订记录 2026-11-30」）；harness turn 体、事件单点发射、`max_turns`、steering 注入与中止回吐已落地；V7 于 2026-12-02 兑现；**V8 已于 2026-12-15 逐条核对兑现** —— §七 两栏 16 行逐行取证，处置全部已落地，核对结果见 §七.3；⚠️ **本 ADR 的 §五 Verification（V1…V9）现已全部勾选** ⇒ 翻牌为 ✅ Accepted **属作者裁决范围，本轮不代做**）

