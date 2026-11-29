# B1.0 架构裁决请求 —— harness turn 体的落点 / 与 DSL 的分工 / provider 获取 / 开关形态

- **日期**：2026-11-29
- **产出角色**：builder（**本文件是裁决请求，不是 ADR**；ADR-0090/0091 属 architect 产出，builder 不单方面改已签批 ADR 的决策内容）
- **触发**：Phase 1 的 1.1（Turn/Run 循环）开工前，ADR-0090 已给出**归属**但未给出**实现期必须先定的 6 个选择**；其中 3 个选错会导致后续全部代码重写。
- **关联**：`docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md`（§二.1 循环体 / §二.4 物理落点 / §二.5 用量口径 / §二.7 消息归属 / §二.9 不变量 / §五 V1–V9）、`docs/adr/adr-0091-native-tool-calling-protocol.md`（§二 协议语义）、`docs/specs/architecture.md`（§2.1 五层 / §2.2 职责对比）
- **状态**：待裁决（Q1–Q6）。裁决前**不进入 B1.1**。

---

## 一、为什么必须先裁决

ADR-0090 §二.1 把循环体逐字定义为 `prompt → assemble → provider → tool calls → 执行 → 观察 → 判断继续`，§2.8 明说「harness turn 体（assemble → provider）**就是** direct-LLM 路径」。但**没有**回答：

1. 这个 turn 体**物理落在哪个目录**（`pdk/` 下？`src/core/` 下？）；
2. 它与 `lib/loop/*.agent.md` / `loop/run` 的**职责边界**（DSL 是被 harness 逐 turn 调用，还是 DSL 只保留为「另一种编排形态」）；
3. provider 从**哪里来**（今天靠 `loop/set_parent_provider` 指针字符串注入**插件**；harness 自持 turn 体后这条链断了）；
4. 运行时开关与消息折叠开关的**具体形态**（ADR §2.1 只说「必须有」，没说是什么）。

这 4 项互相耦合：Q1 决定 Q3 的合法形态（PDK 头文件只能依赖 `contract/*.h` ⇒ provider 要不要过 contract），Q2 决定 Q1（harness 若调 DSL，工具注册表继承问题立刻出现）。

---

## 二、证据基线（可复核）

| # | 事实 | 证据 |
|---|---|---|
| E1 | 工具装载路径**不存在**：`agent_cfg.tools` 只传名字 | `pdk/chat_session/src/chat_session.cpp:492` → `pdk/loop_agent/src/pdk_entry.cpp:816`（只用于组声明集） |
| E2 | child engine 的 registry **只有** `loop/*` 工具 ⇒ 模型点名的宿主工具在执行侧必然 "Tool not registered" | `pdk/loop_agent/src/pdk_entry.cpp:142` `register_react_support_tools_for_child`；`src/core/engine.cpp:94` `tool_registry_(create_tool_registry())`（**无注入点**） |
| E3 | `loop/run` 的 lambda 捕获的 `registry` **就是宿主 registry**（转发器方案可行） | `pdk/loop_agent/src/pdk_entry.cpp:712` `[&registry]` |
| E4 | 没有 turn 循环：`react.agent.md` 是单趟拓扑 | `lib/loop/react.agent.md`：`start→think→decide→act→observe→end`（`termination_mode: hard`） |
| E5 | `ChatSession::chat()` 只调一次 `loop/run` | `pdk/chat_session/src/chat_session.cpp:502` |
| E6 | `max_steps` 是**死参数**：解析、校验、透传，但 `loop/run` 从不读取 | `include/agenticdsl/pdk/chat_session.h:125`（默认 50）→ `chat_session.cpp:132`/`:200-201`/`:493` → `pdk_entry.cpp` 零命中；另见 `pdk/loop_agent/pdk_manifest.json:22`、`pdk/loop_agent/README.md:47` |
| E7 | 用量是**假值**：真实路径写死 0，mock 路径写死常量 | `pdk/loop_agent/src/pdk_entry.cpp:927-928`（`tokens_used=0` / `cost_usd=0.0`）、`:763-764`（`42` / `0.001`） |
| E8 | `steps` 口径 ≠ turn 数（是 trace 条数） | `pdk/loop_agent/src/pdk_entry.cpp:926` `steps = child->get_last_traces().size()`；ADR-0090 §2.1 要求 turn 数 = provider 响应次数 |
| E9 | 事件面**双源**：turn 事件在插件，run 事件在 ChatSession | `pdk_entry.cpp:751/753/770`（mock 路径）、`:882/886/894`（真实路径）发 `loop.turn.start`/`loop.decision`/`loop.turn.end`；`chat_session.cpp:543` 发 `loop.done`；`:594`/`:628` 发 `loop.error` |
| E10 | V9 的 grep 命中 **72** 处（`src/` 0、`pdk/` 18、`examples/` 54、`tests/` 0；`docs/` 81 不计） | `grep -rnE "loop\.(turn\|decision\|done\|error)" src/ pdk/ examples/ tests/` |
| E11 | `examples/pdk_chat_demo/DESIGN.md` 单文件 **17** 处命中（V9 的 grep 覆盖 `examples/` ⇒ 文档必须同批改） | 同上 |
| E12 | ReAct 决策解析器**不可复用**：定义在匿名 namespace 内 | `pdk/loop_agent/src/pdk_entry.cpp:41`–`:516` 匿名 namespace；`parse_react_decision` 声明 `:122` / 定义 `:232`，返回 `final` / `action_tool` / `action_args` / `response` |
| E13 | `include/agenticdsl/pdk/chat_session.h` 是 **L3 契约头**（只 include `contract/*.h`） | `include/agenticdsl/pdk/chat_session.h:101-104`；`docs/specs/architecture.md` §2.1「L3 位置: `include/agenticdsl/{contract,pdk,policy,plugin}/`」 |
| E14 | PDK **实现**（.cpp）可以 include `common/llm/*`（有先例） | `pdk/provider_agent/src/provider_switch.cpp:9`；`pdk/chat_session/CMakeLists.txt` 的 `target_include_directories` 含 `${PROJECT_SOURCE_DIR}/src` |
| E15 | L4 的分层规则：**L4 只能通过 L3 访问 L2/L1** | `docs/specs/architecture.md` §2.1（L4 依赖行）、§2.2（L4 = 编排 L2 工具、暴露外部 API）、`:157`（Loop Agent 已列为 L4 示例） |
| E16 | `src/core/` 是 **L0/L1 大本营**（DSLEngine / session_manager / session_writer），不是 L4 容器 | `docs/specs/architecture.md` §2.1（L0 列表：DSLEngine、NodeExecutor、…；L1 列表：ToolRegistry、IInteractionBus、ILLMProvider+Factory、TopoScheduler…） |
| E17 | 协议类型（`ChatMessage` / `ToolCall` / `ToolSpec`）现住在 `src/common/llm/llm_types.h`（L1），**不在 contract/** | `src/common/llm/llm_types.h:76` / `:92` / `:99`；`ILLMProvider` 在 `:128` |
| E18 | demo 今天的 provider 注入路径：构造 provider → `loop/set_parent_provider`（指针字符串）→ **插件** | `examples/pdk_chat_demo/main.cpp:305`/`:339`/`:358-360`；`pdk/loop_agent/src/pdk_entry.cpp:536-561` |
| E19 | `list_metadata()` 已是**纯虚**（ADR-0091 的「禁止静默空声明集」教训） | `include/agenticdsl/contract/itool_registry.h:122` |
| E20 | 提案 AC 与 ADR-0090 判据**表述冲突**（ADR 已注明需回填） | `.rddf/improvements/coding-agent-turn-loop.md:49`（turn 数 1/2/**4**）vs ADR-0090 V1（3 工具串行 = **3** turn）；`:51`（「返回明确错误码」）vs V3（`stop_reason=max_turns` + **ok 不为 false**） |
| E21 | **事件名冲突（签批时引入）**：ADR-0090 用 `harness.turn.decision`（三段式），ADR-0068 附录 A 登记的是 `harness.decision`（两段式） | `docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md:96` / `:205` vs `docs/adr/adr-0068-event-emission-contract.md:91`（发射方列）/ `:187`（主题表）；命名规则见 ADR-0068 `:117`（`<domain>.<entity>.<verb>` **三段式**）⇒ 两段式 `harness.decision` **违反**该规则。**已于 2026-11-29 修正**（commit `6789ac7`） |

---

## 三、裁决项

### Q1 — harness turn 体的物理落点

**问题**：turn 体（编排 provider + 工具 + 预算 + 事件）属于哪一层、哪个目录？

| 候选 | 说明 | 代价 | 判定 |
|---|---|---|---|
| **A-1 `pdk/chat_session/src/agent_harness.{h,cpp}`** | L4 实现（`pdk/` = L4 形态目录），与会话/预算/事件面同处；provider 走新 contract 窄接口 | 需新增 1 个 contract 头（协议类型 + `ITurnProvider`）+ 1 个适配器；约 1 天 | **推荐** |
| A-2 新 `pdk/agent_harness/`（独立 PDK） | 边界最干净，独立 manifest/.so | +1.5 天（manifest + CMake + 插件加载 + **ADR-0021 §7 双仓同步**） | Phase 1 之后再抽 |
| A-3 `src/core/agent_session/` | ADR-0090 §2.4 提到的第二选项 | `src/core/` 是 **L0/L1 大本营**（E16）⇒ 把 L4 编排体放进去 = **层级倒置**；且 ADR-0090 §2.4 说「按 L0/L4 判定」——按语义应判 **L4** | **建议否决** |

> ⚠️ **修正**：我在上一轮口头建议中提过「`src/core/agent_session`」，读到 `docs/specs/architecture.md` §2.1/§2.2 后判定该建议**不成立**（E15/E16），改为 A-1。

**A-1 的具体形态**（供裁决时直接评估）：

- `include/agenticdsl/contract/llm_protocol.h`（新，L3）：把 `ChatMessage` / `ToolCall` / `ToolSpec` 三个协议结构**搬入**；`src/common/llm/llm_types.h` 反向 `#include` 它 ⇒ **现有 300+ 处 include 零改动**（纯搬家）。
- `include/agenticdsl/contract/illm_turn.h`（新，L3）：`ITurnProvider`（`generate(TurnRequest) → TurnResponse`）+ `TurnRequest`/`TurnResponse`。**自带 `ok` / `error_message`，不依赖 `LLMError`** ⇒ contract 头不反向依赖 L1。
- `src/common/llm/turn_provider_adapter.{h,cpp}`（L1）：`ILLMProvider` → `ITurnProvider` 适配器（**唯一**跨层点）。
- `pdk/chat_session/src/agent_harness.{h,cpp}`（L4）：turn 体实现。

### Q2 — harness 与 DSL 的分工

| 候选 | 说明 | 代价 | 判定 |
|---|---|---|---|
| **B-乙 harness 自持 turn 体** | harness 直接 `assemble → provider → tool_calls → execute_tool_calls → 回填 → 判断继续`；`lib/loop/*.agent.md` 保留为「DSL 编排型 agent」入口（默认路径不要求 DSL） | ReAct 文本决策解析要搬到 C++ 侧 ⇒ **E12 的 `parse_react_decision` 必须抽成共享头**（单源，删插件副本）；工具在宿主 registry 执行 ⇒ **绕开 E2 的 registry 继承问题** | **推荐**（与 ADR-0090 §2.1 循环体逐字一致） |
| B-甲 harness 逐 turn 调 `loop/run` | DSL 承担 turn 体，harness 只判断「要不要再来一轮」 | 需给 child registry 加**转发器**（每个宿主工具名注册一个转发到宿主 registry 的薄壳，E3 使其可行）+ 扩展 `loop/run` 返回契约（`decision`/`tool_results`）；且 §2.9 不变量 4（共存期最多一个循环持有者）需要额外论证 | 次选 |

**B-乙 附带结论**：提案 `coding-agent-turn-loop.md:41` 第 6 条「DSL 降为『单 turn 推理』：默认路径不要求 DSL」与 B-乙 一致 ⇒ **B-乙 不需要新决策，是提案既有方向**。

### Q3 — provider 的获取路径与 usage 口径

**问题**：harness 自持 turn 体后，provider 从哪来？usage 怎么记？

- 现状（E18）：demo 构造 provider → 指针字符串注入**插件**。harness 在 ChatSession 内 ⇒ 这条链**断了**。
- **C-1（推荐）**：新增 contract 窄接口，`ChatSession` 公开 `set_provider(std::shared_ptr<ITurnProvider>)`；`src/common/llm/turn_provider_adapter` 把 `ILLMProvider` 适配成 `ITurnProvider`。
  - **usage 口径（ADR-0090 §2.5）**：注入的 provider **必须**经 `CostTrackingDecorator` 装饰（`src/common/llm/cost_tracking_decorator.cpp:42` 是唯一写入点）⇒ 装饰责任在**注入方**（demo）或适配器内，**二选一必须明确**，否则 V6 的「`tokens_used > 0`」不可达。
  - **双注入风险**：B-乙 下 DSL 路径（`loop/run`）仍要用 provider ⇒ **ChatSession 与插件各持一份**。必须**同一实例**，否则 usage 双计、mock 脚本分裂（mock 的 `call_history()` 断言会看到两段）。
- C-2（不推荐）：ChatSession 用 `LLMProviderFactory` 自建 provider ⇒ demo 现有 provider 实例（`main.cpp:305` 的 `MockLLMProvider`、DeepSeek client）被绕过 ⇒ 与 demo 现状冲突，且 mock 脚本化响应失效。

### Q4 — 运行时开关形态

ADR-0090 §2.1 硬要求「harness turn loop **必须**提供运行时开关（可关闭并回落到『一次 chat 一次 DSL 执行』）」；§2.7 的**消息折叠开关是另一个开关**。

| 开关 | 建议 | 默认 | 语义 |
|---|---|---|---|
| `AgentConfig::enable_turn_loop` | ✅ 加 | **false** | 关 ⇒ 保持今天「一次 chat 一次 DSL 执行」；开 ⇒ 走 harness 原生 turn 体 |
| `AgentConfig::fold_turns` | ✅ 加 | **true** | §2.7：一次 chat 内多 turn 折叠为一条 assistant 消息（保持今天会话格式） |
| env `HYDRAFORGE_TURN_LOOP=1` | ❌ **不做** | — | `AgentConfig` 已满足「运行时开关」；多一个开关面 = 多一份状态组合要测（§2.1 与 §2.7 的开关必须可分辨） |

### Q5 — 事件面切换范围（V9 落地清单）

- 退役：`loop.turn.start` / `loop.turn.end` / `loop.decision` / `loop.done` / `loop.error`（**豁免 ADR-0068 §决策 5 双发过渡**，理由见 ADR-0090 §2.6）。
- 新增：`harness.turn.start` / `harness.turn.end` / `harness.turn.decision` / `harness.run.done` / `harness.run.error`，由 **harness 单点发射**。
- ✅ **Q5b（事件名冲突，E21）—— 已闭合（2026-11-29，commit `6789ac7`，architect 轮次）**：ADR-0068 附录 A 在签批 commit 里把决策点主题登记成 **`harness.decision`**（两段式），而 ADR-0090 §2.6/:205 写的是 **`harness.turn.decision`**（三段式）。
  - ADR-0068 `:115` 的命名规则要求 `<domain>.<entity>.<verb>` **三段式** ⇒ `harness.decision` 不合规，**ADR-0090 的名字正确，ADR-0068 附录 A 的是签批时的登记笔误**。
  - 处置建议：以 `harness.turn.decision` 为准，**由 architect 修订 ADR-0068 附录 A `:89`/`:185`**（builder 不单方面改已签批 ADR 正文）。
  - 影响面小但必须在 B1.4 之前定：5 个新主题名一旦被 5 个订阅方用例写死，事后改名 = 又一轮 72 处同批改。
- **命中 72 处必须同批改**（E10）：`pdk/` 18（含 `pdk_entry.cpp` 9 处 + `chat_session.cpp` 3 处 + `pdk/loop_agent/README.md` 2 处）、`examples/` 54（含 `DESIGN.md` **17** 处 + `event_handler.cpp` 渲染分支 + 4 个测试文件）。
- 每个新主题**各配 1 个「真实发射」断言用例**（ADR-0068 §决策 6 的测试契约，V6 明列）。
- ADR-0068 附录 A 需修订：`:88` 发射方列 + `:182-186` 主题表 + `:65` 域列表（增 `harness.*`）。`:113` §决策 5 的豁免已在签批 commit 落地。
- `session_writer` 白名单（`src/core/session_writer.cpp:31-48`）**不含** `loop.*` ⇒ 无需改；但 `harness.*` 是否落盘 transcript **另行裁决**（ADR-0090 未要求，本期按「不落盘」处理，除非裁决另有要求）。

### Q6 — 提案 AC 回填（E20）

`coding-agent-turn-loop.md` 的 AC 与 ADR-0090 判据表述冲突，**立项时按 ADR 回填**（ADR-0090 V3 已明写）。属 planner/architect 职责，**builder 不代改**。本文件只登记冲突点：

- `:49`「turn 数分别为 1 / 2 / **4**」→ ADR V1「3 工具串行 = **3** 次 assistant 响应 = **3** turn」。
- `:51`「返回明确错误码」→ ADR V3「返回 `stop_reason=max_turns` + 已完成的部分结果，**且 `ok` 不为 false**」。

---

> **实施期前置项（N1–N10）**：Q5b 的 architect 审查产出（oracle 3 轮 + critic 2 轮）的全部登记项，
> 权威载体 = `.rddf/reviews/adr-0068-harness-decision-topic.md`（含 4 轮判定行 + finding 逐条处置 + N1–N10）；
> 实施 change（B1.1–B1.6）立项时须写入其 tasks.md 前置清单。

## 四、推荐组合与落地顺序（若采纳推荐）

**推荐答案**：Q1=A-1 ｜ Q2=B-乙 ｜ Q3=C-1（装饰责任在**注入方**，demo 与 ChatSession 持**同一** provider 实例）｜ Q4=`enable_turn_loop`(false) + `fold_turns`(true)，不做 env ｜ Q5=按 E10 清单同批切换，**Q5b 事件名以 `harness.turn.decision` 为准（architect 修订 ADR-0068 附录 A）** ｜ Q6=登记并由 planner 回填。

| 批次 | 内容 | 触碰的契约 | 挂的判据 |
|---|---|---|---|
| **B1.1** | 协议类型入 contract（`llm_protocol.h`）+ `ITurnProvider` + 适配器 | **新增 2 个 L3 头**；`llm_types.h` 反向 include（零行为变化） | 272 测试零回归 |
| **B1.2** | 工具装载 + 声明集打通（`build_tool_specs` 已在 `include/agenticdsl/tools/tool_specs.h`） | `IToolRegistry` **不变**（`list_metadata` 纯虚已就位，E19） | 装 2 工具 ⇒ `has_tool` 真；未知名 ⇒ **显式错误**（不静默）；声明集含 `required` |
| **B1.3** | turn/run 循环骨架（`assemble → provider → execute_tool_calls → 回填 → 判断继续`）+ 三态 + `max_turns` | 抽出 `parse_react_decision` 为共享头（**单源**，删插件副本） | mock：无工具=1 turn / 1 工具=2 turn / 3 工具串行=**3** turn（V1）；第 2 轮上下文含第 1 轮工具结果（V2）；`max_turns=2` ⇒ `stop_reason=max_turns` + `ok=true`（V3） |
| **B1.4** | 事件面切换 | 退役 5 主题 + 新增 5 主题；改 72 处命中 + ADR-0068 附录 A | `grep` 归零（V9）；5 个新主题各有发射断言（V6） |
| **B1.5** | 用量账本 | turn 边界读真实 usage（`CostTracker`）；无 usage 时估算 + `estimated=true` | `tokens_used > 0`；多 turn `total_tokens ≥` 单 turn（V6 数值断言） |
| **B1.6** | `max_steps` 退役（语义并入 `max_turns`） | **BREAKING**：删 `chat_session.h:125`、`chat_session.cpp:132/200-201/493`、`pdk_manifest.json:22`、`README.md:47`；**ADR-0021 §7 双仓同步** | `grep -rn max_steps` = 0 |

**公开 API 变更清单**（供 reviewer 逐条核对）：

| 变更 | 破坏性 |
|---|---|
| `AgentConfig` 增 `enable_turn_loop` / `fold_turns` | 加字段（源码兼容） |
| `AgentConfig` 删 `max_steps` | **BREAKING** |
| `ChatSession` 增 `set_provider(std::shared_ptr<ITurnProvider>)` | 加方法 |
| 新增 `include/agenticdsl/contract/llm_protocol.h` / `illm_turn.h` | 加头 |
| `src/common/llm/llm_types.h` 的 3 个结构搬家 | **零破坏**（反向 include） |
| `IToolRegistry` | **不变** |

---

## 五、风险与不可逆点

1. **`max_steps` 删除是 BREAKING**：公开 API + `pdk_manifest.json` + PDK 双仓（ADR-0021 §7）。不可逆点：删除后回填成本高于现在删。
2. **协议类型搬家**影响所有 include 者 ⇒ 用「`llm_types.h` 反向 include」保证零改动；若裁决改为「直接搬家 + 全量改 include」，成本从 0.5 天升到 2 天。
3. **双 provider 注入**（Q3）⇒ 必须同实例，否则 usage 双计 + mock 脚本分裂。**这是最容易在实施期踩的坑**。
4. **事件退役是破坏性变更**（豁免双发过渡）⇒ 72 处必须同批改，漏一处即 V9 红。
5. **真实 LLM 端到端（V4）当前物理不可达**：DeepSeek 账户 `Insufficient Balance` ⇒ 只能靠 **Recording Provider 守卫** 守住契约（CI `HYDRAFORGE_SKIP_REAL_LLM=1` 下可验），真实链路待账户恢复。V4 只能标 NOT-RUN，不能标 PASS。
6. **不得自行扩大范围**：MCP / 流式 / 压缩 v2 / `generate_subgraph` 第二阶段均不在本批。
7. **事件名一旦写死就是二次迁移成本**（E21）：5 个新主题名会被 5 个订阅方用例 + demo 渲染分支写死 ⇒ Q5b 必须在 B1.4 之前定，不能拖到 B1.4 里「顺手定」。

---

## 六、可机判的验收判据（裁决后逐条兑现）

1. `grep -rnE "loop\.(turn|decision|done|error)" src/ pdk/ examples/ tests/` → **0**
2. `grep -rn "max_steps" pdk/ include/ examples/` → **0**
3. mock 脚本：无工具 → `turns == 1`；1 工具 → `turns == 2`；3 工具串行 → `turns == 4`
   （**ADR-0090 §2.1 的唯一定义**：turn 数 = provider 响应次数 ⇒ 3 次带工具的响应 + 1 次收尾响应。
   本文件初版的「3」是照抄 ADR §五 V1 字面，与 §2.1 冲突，2026-11-29 B1.3 实施时按 §2.1 更正）
4. 第 2 轮 provider 请求的上下文**包含**第 1 轮工具结果（V2）
5. `max_turns=2` 时第 3 轮不发起，返回 `stop_reason == "max_turns"` 且 `ok == true`（V3）
6. 未注册工具名 ⇒ 可见错误（非静默跳过）；无 schema 工具 ⇒ 声明集里显式降级标记
7. 5 个 `harness.*` 主题各有 1 个断言**真实发射**的测试（V6）；主题名以 **Q5b 裁决**为准（推荐 `harness.turn.start` / `harness.turn.end` / `harness.turn.decision` / `harness.run.done` / `harness.run.error`）
8. `ctest -LE must_realllm -j2 -E test_skill_interpreter` → **273/273 PASS**（B1.3 新增 `test_agent_harness`；
   口径变化：B1.1/B1.2 时为 272）
9. 5 个守卫脚本全绿：`check-known-defects.py` / `gen-improvement-index.py --check` / `adr_lint.py` / `docs_drift_audit.py` / `check-httplib-macro.sh`

---

## 七、待回答（编号）

| # | 问题 | 我的推荐 |
|---|---|---|
| Q1 | harness turn 体落 `pdk/chat_session/src/`（L4）？ | **是**（否决 `src/core/agent_session`） |
| Q2 | harness 自持 turn 体（DSL 降为另一种编排形态）？ | **是**（B-乙） |
| Q3 | provider 走新 contract 窄接口 + 适配器？装饰责任在注入方？双注入同实例？ | **是 / 是 / 是** |
| Q4 | 开关 = `enable_turn_loop`(false) + `fold_turns`(true)，不做 env？ | **是** |
| Q5 | 事件切换按 E10 的 72 处清单同批改？`harness.*` 本期不落盘 transcript？ | **是 / 是** |
| Q5b | 决策点主题名用 `harness.turn.decision`（ADR-0090，三段式）并由 architect 修订 ADR-0068 附录 A 的 `harness.decision`？ | **是** |
| Q6 | 提案 AC 回填交 planner？ | **是** |

**裁决后**：B1.1 起步，按 §四 的 B1.1→B1.6 顺序执行，每步一个 atomic commit + 全量回归 + `[Reverse Indicator]` 5 字段。
