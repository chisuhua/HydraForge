# Meta-loop 架构定位（2026-12）

**生成日期**: 2026-12-18
**最后验证**: 2026-12-20（验证命令见 §十一）
**作者**: build agent（general 模式）/ Architecture Working Group
**状态**: 🔍 Proposed

> **本文性质**：**架构定位与判据**，不是新 ADR。turn 归属的决策本体在
> [`adr-0090-turn-loop-ownership-cpp-harness.md`](../adr/adr-0090-turn-loop-ownership-cpp-harness.md)；
> DSL 节点扩展在 ADR-0071 §D3（ADR-0072 为派生实施；早期契约见 ADR-0009 与归档的 ADR-0019
> 动态图执行模型）。本文回答：**meta-loop 是什么、不是什么、什么时候用、边界在哪。**
> 实现步骤不写在这里（那是 OpenSpec change 的 tasks）。

---

## 一、一句话结论

- **turn loop 是核心架构**：turn/run 循环由 C++ harness 持有（ADR-0090 §二）。
- **meta-loop 是 turn 内的正交子能力**：模型每轮写一整张 `/dynamic/**` DAG，调度器执行；
  它**不是**第二个 turn 持有者，**不**替代 turn loop（ADR-0090:293）。
- **不需要新的运行时抽象**：`GenerateSubgraphNode` + `TopoScheduler` 动态图 + `ExecutionSession`
  预算已经是 meta-loop 运行时。再包一层 `MetaLoopEngine` 只会复制调度器。
- **需要的是判据与不变量**：谁拥有控制流、预算怎么归属、终止怎么判、两者怎么组合（本文 §三–§六）。
- **桥接（2026-12-19，ADR-0094 实施）**：harness 经 `ToolRegistry` 调单一工具 `loop/meta_loop`
  → 子 `DSLEngine` 加载 `lib/loop/meta_loop.agent.md`（含 `generate_subgraph`）跑 `Autonomous`；
  `lib/loop/*.agent.md`（react / plan_execute / fork_join）仍不含该节点。示例/测试消费者：
  `examples/meta_loop` + `tests/test_generate_subgraph_real_llm.cpp`（2026-12-18 Phase 4），
  桥接回归 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`。

---

## 二、术语与两套 loop

计数口径沿用 ADR-0090 §2.1（唯一定义）：**step** = 一次工具调用；**turn** = 一次 provider 响应
及其派生的全部工具调用与结果；**run** = 从用户输入到 `agent_settled`。

| | **turn loop**（核心） | **meta-loop**（子能力） |
|---|---|---|
| 载体 | harness（C++）：`pdk/chat_session/src/agent_harness.cpp`、`ChatSession` | DSL 调度器：`/dynamic/**` 图注册 + 重建 |
| 循环体 | `prompt → assemble → provider → tool calls → 执行 → 观察 → 判断继续` | `模型生成图 → 注册 → 执行 → 模型再决定` |
| 每轮模型输出 | 文本 + `tool_calls` | **一整张 DSL 图**（可含 `assign` / `fork/join` / 再次生成） |
| 轮次计数 | 计入 turn | **不计入 turn**（ADR-0090 §2.9-1） |
| 单趟形态 | 每 turn 内 DSL 单趟编排（ADR-0090 §2.2） | 动态图追加后重建 DAG，继续同一趟 |

**一句话**：turn loop 是「模型选动作」，meta-loop 是「模型写程序」。

---

## 三、核心对照表（使用场景）

| 维度 | turn loop（核心架构） | meta-loop（正交子能力） |
|---|---|---|
| 控制流所有者 | harness（固定循环） | **模型写图** + 引擎守边界 |
| 执行者 | 工具注册表 | DSL 调度器 |
| 状态 | 对话消息 + 会话（SessionManager） | Context（图内节点间流动） |
| 终止 | `stop_reason` / `max_turns` / token 预算 | 模型不再出图 / 预算 / END 语义（见下行） |
| 预算耗尽语义 | 由 harness 的 stop 语义决定 | **三态**：`max_subgraph_depth` = 优雅收尾；`max_llm_calls` / `max_nodes` = 硬失败 |
| 预算归属 | `DSLEngine::budget_controller_`（harness 消费） | `ExecutionSession::budget_controller_`（持 `/__meta__` 预算）—— **两层未打通**（Q6） |
| 观测 | harness 事件（`harness.*`） | trace + `dsl.*` 事件（**尚未实现**） |
| 失败 | 工具错误回填给模型 | 解析错误默认 fail；`on_invalid: retry` 可回喂模型 1 次（解析/格式错误范围）；签名违规可跳转（破坏性，见 §七） |
| 需要人审 | 支持（工具审批面） | **无逐步审批面** |
| 跨 turn | 支持（会话状态） | **不支持**（只能在单 turn 内） |
| 适用 | 交互、工具协议、上下文管理、需要人审 | 任务分解、递归分解、并行计划、工作流综合、自我改写 |
| 不适用 | 需要模型自写大结构的控制流 | 日常编码、需要稳定工具协议、逐步审批、低预算/实时 |

---

## 四、组合模型（单向）

1. **turn → meta：桥接实现已落地（2026-12-19），ADR-0094 已于 2026-12-21 as-built 签批**。harness 经 `ToolRegistry` 调单一工具
   `loop/meta_loop` → 子 `DSLEngine` 加载 `lib/loop/meta_loop.agent.md`（含 `generate_subgraph`）
   跑 `ExecutionFlag::Autonomous`（单一工具调用、在单 turn 内；`AgentHarness` 本身仍只经 `ToolRegistry`
   调工具、不执行 DSL 图）。此前的 Reachability Gap 登记点
   `examples/pdk_chat_demo/tests/test_generate_subgraph_pdk_chat.cpp:257-259` 仍成立
   （`chat() → loop/run → lib/loop/*.agent.md` 路径不含 `generate_subgraph`；桥走新工具而非该路径）。
   2026-12-18 Phase 4 的示例消费者 `examples/meta_loop` 与真实 LLM E2E 保持不变；
   桥接守卫见 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`。
2. **meta ⇸ turn：不行**。生成图内不得开启新的 turn 会话 / 不得决定「再来一轮 turn」。
   这是 ADR-0090 §2.9-3 的直接推论。
3. **邻近形态（已 ship，但不是 meta-loop 的迭代形态）**：`loop/execute_plan` 工具
   （`lib/loop/plan_execute.agent.md:12-35`，实现 `pdk/loop_agent/src/pdk_entry.cpp:281-292`）
   是**单趟** plan → execute → verify；`run_execute_plan` 新建**子 `DSLEngine`**（`:422-440`），
   父子 Context 与预算**隔离**（`context` 需显式传 JSON 才进入子引擎）。
   它证明「LLM 写计划→执行」在生产里已有消费者，但**没有** meta-loop 的再生成轮次。

---

## 五、不变量

### 5.1 继承自 ADR-0090 §2.9（原文口径，本文只加必要澄清）

1. meta-loop 只能在单 turn 内发生；动态图轮次不计入 turn，且**每 turn 复位**
   （⚠️ 精确的待验证面见 §十 Q1，不要按字面当作已成立）。
2. YIELD / `resume_yield` 不作为 turn 边界。
3. DSL 内不得出现「决定是否再来一轮」的表达 —— **一轮 = turn**：禁止回边 / 自环 / 静态展开 N 段
   的 turn 循环；**不禁止**单 turn 内动态追加 `/dynamic/**` 的生成轮次（这正是 meta-loop）。
4. 共存期最多一个循环持有者 —— 选项 F 共存期已随 ADR-0090 V9 验收退出，此条保留为历史约束。

### 5.2 meta-loop 自身（本文补充）

| # | 不变量 | 依据 / 落点 |
|---|---|---|
| M1 | **迭代不是 turn**：生成/执行不产生 turn 事件、不计 turn | ADR-0090 §2.9-1 |
| M2 | **预算分层且不可逃逸**：单次 run 内，生成调用计 `max_llm_calls`；深度/节点受全局 `execution_budget`。耗尽三态：深度 = 优雅收尾（`terminated_by_budget`）；LLM / 节点 = 硬失败。跨层（harness ↔ ExecutionSession）未打通，见 Q6 | `execution_session.cpp:201-223`、`budget.h` |
| M3 | **命名空间隔离（不是能力沙箱）**：只注册 `/dynamic/**`（非动态块被**静默跳过**）；生成图自声明的 `permissions` 只校验 `tool:` 前缀 | `node_executor.cpp:113-127`、`:652` |
| M4 | **终止可判**：模型停止 vs 格式错误可区分；`/dynamic/**` 的 END 只结束本图；主图 END 在有未执行动态节点时延后 | `node_executor.cpp:699-709`、`topo_scheduler.cpp:905-926` |
| M5 | **失败可恢复**：跳转 / 整轮失败两态已实现；`on_invalid: retry` 已实现（Phase 3，2026-12-19）—— 解析/格式错误回喂模型 1 次（每次调用计入 `max_llm_calls`）；签名违规 / 重复路径注册失败不重试 | `node_executor.cpp:596-745`、`process_jump`；节点字段 `GenerateSubgraphNode::on_invalid`（`node.h`） |
| M6 | **可观测**：每次生成、注册、执行有事件（当前缺 `dsl.*` 事件） | `dsl-generator-loop-hardening` 第二阶段 |
| M7 | **组合单向**：turn 可调 meta，meta 不得开 turn | §四 |
| M8 | **注入口唯一**：动态图重建只发生在主 `execute` 循环的节点完成后。`FORK` / `JOIN` 在 `run_main_loop` 提前 `continue`，`execute_parallel`（taskflow 路径）无重建逻辑 ⇒ fork 分支内生成的图不会被展开；2026-12-21（L-C7）起解析层确定性拒绝 fork 分支内 `generate_subgraph`（`InvalidParams`），不再依赖路径/后续拓扑的偶然行为 | `topo_scheduler.cpp:254-268`、`:364-408`、`:503-551`；`markdown_parser.cpp::validate_no_generate_subgraph_in_fork` |

---

## 六、使用场景判据

**三条硬判据**（任一不满足 ⇒ 不用 meta-loop）：

1. 结果必须在**单个 turn 内**收敛（meta-loop 不跨 turn）；
2. 控制流**值得由模型写**（结构比单次工具调用复杂，且不是固定模板）；
3. 生成图里的动作**不需要逐步人审**（meta-loop 无审批面）。

> **全局前提**：下表所有 meta-loop 推荐以 §四.1 的桥接（`loop/meta_loop`，ADR-0094，2026-12-19）
> 为前提 —— 桥接已落地；但子引擎工具面本期只含白名单（`calculate` + `llama-default`），
> 宿主工具转发未开放（ADR-0094 D5）。

| 场景 | 推荐 | 说明 |
|---|---|---|
| 用户交互 / 追问 / 审批 | **turn loop** | 需要跨轮状态与人审 |
| 单步工具调用、固定工作流 | turn loop 或纯 DSL 单趟 | 控制流已知，不需要模型写 |
| 一个 turn 内的复杂子任务分解 | **meta-loop** | 经 `loop/meta_loop`（§四.1；ADR-0094） |
| 递归分解（每层可独立验证） | **meta-loop** | 深度受预算封顶 |
| 并行计划搜索 | **meta-loop** + `fork/join` | 生成图可并行（实验 H 已验） |
| 工作流综合 / 自我改写 | **meta-loop** | 产出是 DSL 本身 |
| 需要每步人工审批 | turn loop | meta-loop 无该面 |
| 长任务 / 跨轮记忆 | turn loop + session | meta-loop 不持会话 |
| 低预算 / 实时 | turn loop | 生成整图的 token 成本高 |
| 需要稳定工具协议 | turn loop | 生成 prompt 已注入 `available_tools` schema / `remaining_budget` / `last_generated`（Phase 2，2026-12-19）；严格协议保证仍以 turn loop 为主 |

---

## 七、失败模式与当前处置

| 失败模式 | 现状 | 处置 |
|---|---|---|
| 生成非法 DSL | `on_invalid` 默认 `fail`；`retry` 可回喂模型 1 次（Phase 3，2026-12-19 已做） | 已闭合（解析/格式错误范围；签名违规/重复路径/provider 错误不重试） |
| 生成重复路径 | 注册阶段拒绝（D5 已修 2026-11-28） | 已闭合 |
| 生成图内硬 `end` | 只结束本图（D2 已修） | 已闭合 |
| `max_subgraph_depth` 耗尽 | 优雅收尾 `terminated_by_budget`（D3 已修） | 已闭合 |
| `max_llm_calls` / `max_nodes` 耗尽 | **硬失败**（与深度不同） | 文档已写明；是否统一为优雅收尾属 §十 Q6 之外的开放问题 |
| 主图 END 抢跑 | 延后终止（D1 已修） | 已闭合 |
| 签名违规 | 有目标 ⇒ 跳转；无目标 ⇒ 整轮失败 | 已闭合（跳转语义见下行） |
| **签名违规跳转的破坏性** | `process_jump` **清空待跑队列并短路被放弃分支** | 多分支图里会放弃兄弟节点，使用前必须知情 |
| **静态 `next` 指向未注册 `/dynamic/...`** | `build_dag` 抛 `Next node not found` | 不支持；改用图内 `next` 或字符串 `wait_for` |
| prompt 缺决策信息 | 注入 `available_subgraphs` + `available_tools` / `last_generated` / `remaining_budget`（Phase 2，2026-12-19 已做） | 已闭合（字段来源见 design D5） |
| 每次重建全量 clone | 增量注册：只 clone 新节点 + 清空待注册队列（Phase 5，2026-12-19 已做）；400-hop 基线 1781.8→585.8ms | 已闭合（design D8） |
| fork 分支内 / 并行路径生成 | fork 分支内生成：解析层 `InvalidParams` 拒绝（L-C7，2026-12-21）；`execute_parallel` 无重建（入口取证测试锁定） | 代码强制拒绝；未来支持重建另立设计 |
| 跨 turn 状态污染 | 调度器状态已按 run 隔离；真正待验证的是调用方 Context/Session 与 `append_graphs` 持久化 | §十 Q1 |

---

## 八、当前实现态（as-built，可核对）

| 组件 | 落点 | 状态 |
|---|---|---|
| 解析 | `src/modules/parser/node_factory.cpp:286-302`（注册 `:386`） | ✅ |
| 节点类型 | `src/core/types/node.h:197-210` | ✅ |
| 执行 | `src/modules/executor/node_executor.cpp:596-745` | ✅ |
| 预算 / prompt 渲染 | `src/modules/scheduler/execution_session.cpp:158-225`、`:236-242`、`:280-310` | ✅（Phase 2 注入 `available_tools`/`last_generated`/`remaining_budget`） |
| 注册 / 重建 | `src/modules/scheduler/topo_scheduler.cpp:411-432`、`:823-960`（增量注册） | ✅ |
| 终止语义 | `src/modules/scheduler/topo_scheduler.cpp:905-926` | ✅ |
| 回归守卫 | `tests/test_generate_subgraph_e2e.cpp`（33 cases，含 prompt 注入 / retry / 20-hop stress / phase5 增量注册边语义 / 动态图内 dsl_call·llm_call 与 soft END）、`test_dsl_semantics.cpp` | ✅ |
| harness 桥接 | ADR-0094（2026-12-19）：`pdk/loop_agent` 注册单一工具 `loop/meta_loop` + `lib/loop/meta_loop.agent.md`（子引擎隔离）；回归 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`；`lib/loop/*.agent.md`（react/plan_execute/fork_join）仍不含该节点 | ✅（经 `loop/meta_loop`） |
| 示例消费者（2026-12-18，Phase 4） | `examples/meta_loop/`（可构建 + smoke `examples_meta_loop_smoke`） | ✅ |
| turn-loop 示例（2026-12-20，change `turn-loop-example`） | `examples/turn_loop/`（可构建 + smoke `examples_turn_loop_smoke`；mock S1–S10 + `--real-llm` S1/S2/S3/S4/S6/S8） | ✅ |
| 真实 LLM E2E（2026-12-18，Phase 4） | `tests/test_generate_subgraph_real_llm.cpp`（`must_realllm` label） | ✅ |

> **消费者取证口径**：`examples/superpowers/*.agent.md` 共有 **12 处**
> `type: generate_subgraph`（**7 个文件**），但该目录**无 CMakeLists、不被测试加载** ⇒ 是参考文档，
> 不是消费者。`lib/loop/meta_loop.agent.md`（2026-12-19，ADR-0094）与 `pdk/loop_agent` 的
> `loop/meta_loop` 是新的桥接入口（实现已落地；ADR-0094 2026-12-21 as-built 签批；`lib/loop/{react,plan_execute,fork_join}.agent.md` 仍不含它）；
> `chat()` 的 legacy `loop/run` 路径仍不使用它（动态子图走 `loop/execute_plan`，见 §四.3）。
> 可构建可跑的示例消费者：`examples/meta_loop/`（2026-12-18 新增；DSLEngine 直连 `generate_subgraph`，
> mock 演示两 hop 自繁殖 + 预算优雅收尾）与 `examples/turn_loop/`（2026-12-20；harness turn loop →
> `loop/meta_loop` 组合，mock S1–S10 + `--real-llm` S1/S2/S3/S4/S6/S8）。唯一真实 LLM ctest E2E 是
> `tests/test_generate_subgraph_real_llm.cpp`；harness 桥接回归 = `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`。
> `docs/architecture/agent-orchestration-architecture-2026-08.md:480` 的「零生产用例」是
> 2026-08-30 的历史记录（当日尚无桥接；2026-12-19 起 `turn → meta` 有 `loop/meta_loop`）。

---

## 九、与既有决策 / 工件的关系

| 工件 | 关系 |
|---|---|
| ADR-0090（turn 归属） | 本文的上级决策；§2.9 不变量被继承；本文不改变它 |
| ADR-0071 §D3（DSL 节点扩展）/ ADR-0072 | `generate_subgraph` 作为 DSL 节点扩展的依据（§D5 是训练与 prompt 策略，不是节点扩展） |
| ADR-0009（DSL 标准库）/ 归档 ADR-0019（动态图执行模型） | `generate_subgraph` 的早期契约与动态图模型 |
| ADR-0021 / ADR-0089 | DSL 单趟编排；loop class 形态已停用（本文不复活） |
| ADR-0068 | 事件面（`dsl.*` 事件若做，须走其登记流程） |
| `docs/research/2026-11-27-generate-subgraph-loop-capability.md` | A–I 运行时证据 |
| `.rddf/improvements/dsl-generator-loop-hardening.md` | 缺陷与第二阶段协议的登记（PARTIAL） |
| `openspec/changes/archive/2026-12-19-generate-subgraph-min-support/` | 本文判据的落地批次（Phase 1–5 已归档；生效契约为 `openspec/specs/generate-subgraph-runtime/spec.md`） |
| [ADR-0094](../adr/adr-0094-meta-loop-harness-bridge.md)（harness 桥接，✅ Approved 2026-12-21 as-built 签批） | harness → meta-loop 的桥接决策：`pdk/loop_agent` 新增工具 `loop/meta_loop` + `lib/loop/meta_loop.agent.md`；§八「harness 桥接 ❌」的落地依据 |

---

## 十、开放问题（未验证，不得写成已决）

| # | 问题 | 为什么重要 |
|---|---|---|
| Q1 | 跨 turn 的残留：调度器状态已随每次 `run()` 新建（`engine.cpp:413`），待验证的是调用方跨 turn 传入的 Context/Session，以及显式 `DSLEngine::append_graphs`（`engine.cpp:445-448`）对 `full_graphs_` 的持久化 | ADR-0090 §2.9-1 的「每 turn 复位」需按此口径重新取证 |
| Q2 | 生成图内 `tool_call` / `llm_call` 是否可用 | 已闭合（2026-12-19）：`tool_call` 覆盖见 mock 用例 Q（2026-12-18）+ 真实 LLM E2E；`llm_call`（默认工具 `llama-default`）/ `dsl_call`（显式 `llm_tool_name`）见用例 U1（`test_generate_subgraph_e2e.cpp`，Autonomous 跑完、写回上下文） |
| Q3 | `termination_mode: soft` 的动态 `end` 是否真能不终止 | 已实测（2026-12-19）：动态图内 soft END 不终止主图下游（用例 U2）；fork 分支内 soft END 被正确识别（用例 U3，非 soft 会抛 `HardEndException`） |
| Q4 | 长链（>20 跳）耗时 / 内存 | 已定量（2026-12-19）：增量注册前 400 hops 1781.8ms/11592KB ⇒ 后 585.8ms/11080KB（20/50/100/200/400 两套基线见 design D8 与 tasks 5.1/5.3） |
| Q5 | 是否需要 `dsl.*` 事件面与 `iteration` 计数 | 观测与协议化的前提 |
| Q6 | harness 与 ExecutionSession 两套 `BudgetController` 未打通：`/__meta__` 上限是否应约束 harness turn？ | `chat_session.cpp:452-453` 消费的是 `engine.cpp:96` 创建的控制器，而 `/__meta__` 预算进入 `execution_session.cpp:37`。ADR-0094（`loop/meta_loop`）只做 per-invocation 上限（子引擎 `/__meta__`），**未解决**本项 |
| Q7 | fork 分支内 / `execute_parallel` 路径是否应支持动态重建（I7） | 当前行为见 M8；fork 分支内已在解析层拒绝（L-C7）；`execute_parallel` 无重建由 `test_execute_parallel` 取证；是否支持重建仍开放 |

---

## 十一、验证

```bash
# 消费者盘点：参考文档 12 处 / 7 文件；lib/loop/meta_loop.agent.md + pdk/loop_agent 的 bridge 为 ADR-0094
grep -rn "type: generate_subgraph" examples/superpowers/ | wc -l
grep -rc "type: generate_subgraph" examples/superpowers/*.agent.md 2>/dev/null | grep -v ':0' | wc -l
grep -rl "type: generate_subgraph" lib/ pdk/ examples/ | sort
# 可构建消费者冒烟（AGENTICDSL_BUILD_EXAMPLES=ON）：
ctest --test-dir build-test -R examples_meta_loop_smoke --output-on-failure
ctest --test-dir build-test -R examples_turn_loop_smoke --output-on-failure
# turn-loop 示例真实 LLM（人工，需 key；无 key 不宣称 pass）：
#   DEEPSEEK_API_KEY=... ./build-test/examples/turn_loop/turn_loop --real-llm
# 真 LLM E2E（需 key；无 key 时 ctest -LE must_realllm 自动排除该 label）：
ctest --test-dir build-test -L must_realllm -R test_generate_subgraph_real_llm --output-on-failure
# 节点实现与接线
grep -n "execute_generate_subgraph" src/modules/executor/node_executor.cpp
grep -n "append_dynamic_graphs\|rebuild_dynamic_graph" src/modules/scheduler/topo_scheduler.cpp
# 预算三态
grep -n "terminated_by_budget\|LLM call limit reached\|Node limit reached" src/modules/scheduler/execution_session.cpp
# 回归
ctest --test-dir build-test -R 'test_generate_subgraph_e2e|test_dsl_semantics' --output-on-failure
# harness 桥接（ADR-0094）回归
ctest --test-dir build-test -R 'test_meta_loop_bridge|test_execution_result_error_taxonomy' --output-on-failure
```
