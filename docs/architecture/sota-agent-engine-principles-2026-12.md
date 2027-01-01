# SOTA Agent 引擎构建原则与路线建议（2026-12）

**生成日期**: 2026-12-21
**最后验证**: 2026-12-21（验证命令见 §八）
**作者**: build agent（general 模式）/ Architecture Working Group
**状态**: 🔍 Proposed（原则与路线建议；不含新决策）
**父文档**: [loop-architecture-2026-12.md](loop-architecture-2026-12.md)
**关联文档**: [loop-cleanup-plan-2026-12.md](loop-cleanup-plan-2026-12.md)、[loop-contracts-observability-2026-12.md](loop-contracts-observability-2026-12.md)、[meta-loop-architecture-2026-12.md](meta-loop-architecture-2026-12.md)
**相关 SoT**: [self-evolution-architecture-2026-08.md](self-evolution-architecture-2026-08.md)、[harness-architecture-2026-09.md](harness-architecture-2026-09.md)、[rsi-architecture-2026-09.md](rsi-architecture-2026-09.md)

> **本文性质**：面向“如何把 HydraForge 构建为 SOTA（state-of-the-art）agent 引擎”的**非规范性目标画像与路线建议**。它不替代 ADR，不是当前实现承诺，不宣称已经达到 SOTA，**不作为本轮 ADR/OpenSpec 的验收依据**。  
> 与既有 ADR/SoT 的边界：turn loop 归属以 ADR-0090 为准；meta-loop 以 [meta-loop-architecture-2026-12.md](meta-loop-architecture-2026-12.md) 与 ADR-0094 为准；自进化方向以三份 SoT（`self-evolution-architecture-2026-08.md` / `harness-architecture-2026-09.md` / `rsi-architecture-2026-09.md`）为准，本文不另立第二套 SoT，重复处只作方向引用。本文回答“目标引擎应该长什么样、按什么原则建、分几步走”。  
> **范围提醒**：Phase 0–1 与当前 P0/P1 清理相关；Phase 2–4 属后续/可选方向，不进入本轮开工验收；文中接口/原则命名均为建议，非必须重命名项。

---

## 一、“SOTA Agent 引擎”在本项目语境下的含义

SOTA agent engine 不只是模型能力；它是 **模型 + 执行框架 + 工具/协议 + 上下文/记忆 + 评测/进化 + 可靠性/安全** 的系统工程结果。对本项目，建议把目标明确为：

1. **单一、可理解的控制面**：一个顶层 turn loop 持有交互循环；所有子能力以明确契约为其服务，不争抢循环所有权；
2. **程序合成能力**：模型不仅能调用工具，还能生成、验证、执行、修复结构化程序/DAG（meta-loop 的演进方向）；
3. **可观测与可重放**：每个 turn / tool / 生成图 / 子引擎 / 进化候选都有统一 trace，可回放、可评估、可对比；
4. **上下文与记忆可工程化**：显式的上下文投影、token 预算、压缩、记忆/artifact，不靠把全部历史塞进 prompt；
5. **安全与治理内建**：能力/权限/审批/沙箱/审计覆盖所有组合层，而不是只覆盖顶层工具调用；
6. **可度量、可进化的闭环**：离线 evaluation + GEPA/MCTS 等进化能力从生产 trace 中学习，经回归门与版本治理发布/回滚；
7. **可靠性与成本可控**：统一预算/取消/超时/重试/降级/模型路由与可复现的测试夹具。

**判据**：所谓“SOTA”不是自封，而是由以下可复现指标与契约门禁支撑：任务成功率、工具成功率、成本/延迟、预算遵守、可重放度、回归无退化、权限/审批覆盖、故障/取消行为。详见 §六。

---

## 二、现状基线（as-built）

### 2.1 已有基础（可复用资产）

- **循环归属已定**：ADR-0090 把 turn/run 循环归 harness；DSL 是单 turn 编排器；meta-loop 是 turn 内正交子能力（ADR-0094）。
- **harness 能力较完整**：`AgentHarness` 有 native tool calling / free-text fallback、工具声明/发现（deferred/hidden/model-only）、exposure policy、skill scope、approval gate、extension hooks、streaming（token/tool-call delta）、steering/pending、turn-boundary compaction、provider/usage 统计、事件单点发射。
- **meta-loop 运行时已成型**：`generate_subgraph` + `/dynamic/**` 注册 + 重建 DAG + 增量注册 + `/__meta__` 预算 + `available_tools`/`last_generated`/`remaining_budget` 注入 + `on_invalid: retry`（解析/格式范围）+ 优雅/硬失败三态。
- **工具与契约资产**：`ToolRegistry`/`ToolCoordinator`/`ToolCallExecutor`、`ToolResult`、`ToolExposurePolicy`、`ToolApprovalGate`、`IToolExecutionBackend`、`ILLMProvider`/`ITurnProvider`、`IInteractionBus`/EventLog/SessionWriter/SessionManager、`LayeredContext`。
- **自进化/搜索组件**：`GEPALoop`（T19）、`MCTSWorkflowSearch`（T20）、`SkillCompiler`、`IEvaluator`、`MutationGovernor`、`IGenomeRegistry`、`BehavioralRegressionGate`、`apply_harness_mutation`、`evolution::*` 工具注册、`workflow_materializer`（设计与实现存在）。
- **治理/测试文化**：大量 ADR、OpenSpec change、契约守卫测试、mock/replay 夹具、reverse indicator 规则、CI/门禁脚本。

### 2.2 主要缺口（详见兄弟文档）

| 缺口类别 | 文档 / 编号 |
|---|---|
| 双路径默认分流、legacy 语义陷阱、错误码、TLS provider、预算/取消/策略穿透、fork 语义、deprecated 清理 | [loop-cleanup-plan](loop-cleanup-plan-2026-12.md) `L-C1`–`L-C8` |
| 统一 ExecutionContext、事件/Trace/Replay、子引擎契约、meta 硬化、结构化并发、上下文/记忆、evolution 集成 | [loop-contracts-observability](loop-contracts-observability-2026-12.md) `L-I1`–`L-I8` |
| 本章 §三–§七 | 目标原则、参考架构、阶段路线、指标、反模式 |

---

## 三、十条架构原则建议（L-S1 – L-S10）

### L-S1 — 单一控制面与明确的循环所有权

**主张**：一个顶层 `TurnLoop`（harness）持有交互循环；meta-loop、DSL 编排、并行、进化都作为显式能力/工具被调用，不持有 turn 循环。

**为什么**：多个循环持有者会导致双计 turn、事件源分裂、预算/取消/上下文泄漏与不可预测行为（ADR-0090 已定性并实践）。

**在 HydraForge 的落点**：
- 保持 ADR-0090 归属；按 `L-C1` 收敛双路径（默认 harness，legacy 显式/弃用）；
- 术语/接口分层：`TurnLoop` / `MetaLoopCapability` / `DslWorkflow` / `ParallelMap` / `EvolutionLoop`；
- 自进化能力不能偷偷在 turn 内修改自身（进化属离线/受治理平面）。

**反模式**：在 DSL 里写回边/自环模拟循环；让 meta-loop 开新 turn；再引入第二个“顶层 loop 引擎”。

### L-S2 — 统一运行时上下文（cross-cutting context by construction）

**主张**：用显式 `ExecutionContext` 在 run → turn → tool → subengine → dynamic node → evolution 全链传递：`trace/span`、`deadline`、`stop_token`、分层预算、策略、provider、上下文投影、事件 sink。

**为什么**：预算/取消/权限/观测是横切关注点；散落各层（TLS、多套 BudgetController、局部 mint gate）必然出现“一层能拦、一层能逃”和口径分裂（`L-C4`–`L-C6`、`L-I1`）。

**在 HydraForge 的落点**：
- 按 ADR-0096 定义 run 级执行作用域（provider resolver/bundle、外部 token + 内部 `stop_source` 同一取消域、子预算 reservation、run ledger）；**不要把 `ILLMProvider*` 或 `stop_token` 临时塞进上下文**——harness 持 `ITurnProvider`、子引擎需 `ILLMProvider`，须显式能力模型；
- 先修 `L-C9`（`ChatSession::request_stop()` 与 harness `current_token_` 断链），否则默认翻转会丢取消；
- 子引擎按 `SubEngineContract` 接收子预算与策略继承模式；
- 取消/超时：`stop_token` 是**协作取消**，不承诺强杀不配合 provider；硬隔离超时另走进程隔离；取消须覆盖 provider、生成节点、并行分支；
- 统一 token/cost **单账本多投影**：`HarnessRunResult`、`ChatResult`、CostTracker 兼容视图、事件、ToolUsage 聚合都是同一 run ledger 的投影，**禁止相加**。（注：**目标设计口径**；as-built 现状见 ADR-0096 D4 2027-01-01 现行口径订正 —— 已接面仅 harness 自身 `llm_call` 的 token 维；`ToolUsage` 为工具链聚合非账本投影；`CostTracker` USD 非账本投影；裁决 `.rddf/reviews/adr-0096-d4-ruling.md`）

**反模式**：新增一套全局/TLS 状态；把 per-invocation 当总预算；子引擎重置父预算。

### L-S3 — 事件溯源、可重放与可观测性内建

**主张**：所有执行路径发出统一 schema 的事件/span；记录足以重放的关键输入（prompt/模型/参数/schema/生成图/校验/执行结果）；支持确定性回放与 diff。

**为什么**：没有可观测与可重放，调试、评估、蒸馏、自进化都不可信；事件主题/白名单/持久化是长期契约，需先统一。

**在 HydraForge 的落点**：
- 补齐 `dsl.*` / meta 生成/注册/执行 / 子引擎边界 / 预算/取消 / approval 事件；
- 遵循 ADR-0068 登记流程与既有 SessionWriter/EventLog 边界（不随意扩张 transcript 白名单）；
- `HarnessRunResult` + CostTracker + trace 统一 usage/cost；
- mock/recorded provider 驱动 replay 夹具；关键行为用回放测试锁定。

**反模式**：只在 JSON 返回值里报状态、不留事件/trace；日志靠字符串拼接；只统计 harness 自身 token 忽略子引擎。

### L-S4 — 程序合成（meta-loop）作为受控的一等能力

**主张**：模型能生成结构化程序/图，但必须经过类型/schema 校验、确定路径/命名空间约束、受控工具面/能力授权、预算/深度/取消约束、可观测与有限结构化修复。

**为什么**：这是 turn loop 之外最强差异化能力，也是主要的攻击面/成本来源；“无约束生成 + 自动执行”不可用于生产。

**在 HydraForge 的落点**：
- 校验前置：节点类型、字段、引用/端口、工具存在与 schema、DAG 合法、`/dynamic/**` 唯一性；校验失败返回结构化错误；
- Repair retry：从仅解析/格式错误扩展到可分类错误，带错误上下文、最大次数与预算计数；
- 工具面：默认白名单；宿主工具转发必须经 capability/policy/审批/审计/防递归（另立 ADR）；
- 生成/执行全链路事件与 trace；fork 分支内生成已解析层显式拒绝（`L-C7`，2026-12-21）；若需重建另立设计；
- 将“生成程序”视为**可测试、可回放、可评估的产物**（DSL 文本/图快照进入 trace）。

**反模式**：静默跳过非法/不支持节点；把字符串拼接当成安全边界；把 meta 生成图当沙箱使用（M3 只是命名空间隔离）。

### L-S5 — 结构化并发与确定性合并

**主张**：并行 tool call、fork/join、子任务/子代理采用结构化 task group：父级取消级联、分支预算配额、明确错误策略（fail-fast/collect）、确定性合并顺序、分支可观测标识。

**为什么**：无结构并发导致资源泄漏、顺序不确定、取消不生效、审计碎片；DSL fork 与 C++ ForkJoinLoop 语义不一致易误用。

**在 HydraForge 的落点**：
- 统一并行原语与语义：domain worker pool、DSL fork、harness parallel tool calls 共用调度/取消/预算原则；
- 分支继承 `ExecutionContext` 的安全子视图，输出带 branch/span；
- 并发度来自预算/配置，不写死；
- DSL fork 当前串行先文档/测试锁死（`L-C7`）；C++ `ForkJoinLoop` 定位为库级并行原语，默认 handler 不作为 LLM agent 执行器；
- 对子代理/子循环设定递归深度/成本上限与结果契约。

**反模式**：无界 fan-out；分支共享可变状态无同步；把 `std::thread` 裸起当 orchestration；同一批次结果顺序依赖调度。

### L-S6 — 上下文工程与记忆是独立一等面

**主张**：上下文是显式投影（system/project/skills/memory/conversation/tool outputs/artifacts），有 token 预算、压缩策略、检索/引用与权限；不是把所有东西塞进 prompt。

**为什么**：长任务/SOTA 能力瓶颈常在上下文管理与记忆；隐式全历史复制既贵又污染；显式投影可测试、可评估、可优化。

**在 HydraForge 的落点**：
- 定义 `ContextProjection` 契约与显式上下文通道（延续 ADR-0094 显式 `prompt`/`context` 原则）；
- 预算估算 + compaction 触发/事件；压缩后投影的回归测试；子引擎 prompt 也受预算约束；
- artifact 引用 + tool output 截断/落盘（复用 `ToolOutputLimit`/`PathPolicy`）；
- 记忆检索/写入作为独立 capability，受 policy 与敏感数据分级约束；
- 上下文评估指标：token 使用、压缩影响、任务成功率、幻觉/遗漏率。

**反模式**：隐藏地复制全部历史给子引擎；只靠字符截断；无评估地改 prompt/compaction。

### L-S7 — 工具协议与能力安全内建

**主张**：native tool calling 优先，能力发现/协商显式，free-text fallback 仅对无能力 provider 且显式标注；工具 schema 校验、结构化错误、能力/权限/审批/沙箱/审计全覆盖。

**为什么**：工具是 agent 的手；静默降级/假成功/策略不穿透会造成不可控行为；工具生态（MCP/插件）需要稳定契约。

**在 HydraForge 的落点**：
- `supports_native_tool_calls` 装配期 fail-fast；fallback 正向可用、可见；
- 统一错误码与 lossless wire code（ADR-0023 amendment；`L-I6`/`L-C3`）；已知值 typed enum + 扩展 wire string 不丢；schema/参数严格校验；
- 工具声明/激活/隐藏/审批（exposure policy、deferred、model-only）与 `ToolCallContext` 贯通；`exposure` 只管可见性，审批按 ADR-0092（`IExecutionPolicy` + 注册元数据 + transport fail-closed）；
- 子引擎**工具面**（`isolated` 默认 / `restricted` / `inherit`）与**审批面**分开；无 `uncensored` 例外；生成图不得自签权限；
- capability-based 权限：fs 路径/网络/进程/资源配额；生成图/子引擎同策略；审计事件不可缺；
- 插件/manifest/注册守卫一致（`L-C8`）。

**反模式**：无 provider 却 mock 成功（`loop/run` 旧行为）；工具结果靠字符串判断成败；子引擎默认 auto-approve 危险工具。

### L-S8 — 评估驱动的离线进化闭环

**主张**：生产 trace → 脱敏采集 → 评估/回归 → 候选生成（GEPA/MCTS/prompt/skill/workflow 变异）→ 治理与版本化（persist-before-commit）→ 灰度/回滚。运行时只加载已发布版本，不在主 turn 内未受治理地自我修改。

**为什么**：自进化必须可信、可测、可复现、可回滚；否则是随机漂移。仓库已有 GEPA/MCTS/genome/governance 组件，但主路径未接线（`L-I8`）。

**在 HydraForge 的落点**：
- 标准 eval harness：任务集、golden、mock/replay、成本/延迟/成功率/回归指标、反向指标（保持现有 R8/R9/R13 等约定）；
- trace/outcome 导出与脱敏（复用既有蒸馏/redact/ContextRequest 约定）；
- `evolution::*` 工具默认不暴露，显式装配 + 审批/成本/预算元数据；
- 把 `workflow_materializer` 与 `register_cognitive_tools` 接入标准离线流水线，补齐测试；
- genome/prompt/skill/workflow 版本化、发布、回滚；不要直接改正在服务的 prompt。

**反模式**：在用户 turn 内跑昂贵的 MCTS/GEPA 搜索；未过回归门直接 commit；缺少 baseline/消融/反向指标。

### L-S9 — 可靠性与成本/模型路由是默认能力

**主张**：模型能力协商、路由、重试/降级、配额、错误分类（产品错误 vs 外部 blocked）、streaming、离线/重试恢复都为 harness 标准能力。

**为什么**：生产环境模型/provider 能力差异大、成本与延迟敏感；无路由与分类的 agent 无法规模化运维。

**在 HydraForge 的落点**：
- 既有 `model_router` / routing outcome / `model.selected`/`physical_model` 落点继续完善；
- 统一错误分类与重试策略（可重试/不可重试/预算/限流/鉴权/网络）；
- deadline/预算驱动降级（例如压缩上下文、换 cheaper model、终止）；
- 流式 token/tool-call delta 与取消语义一致；
- 指标化：每任务 tokens/cost、p95 延迟、重试率、路由命中率、失败分类。

**反模式**：无界重试；把鉴权/限流错误记成产品 bug 或反之；不记录实际物理模型。

### L-S10 — 契约优先、可测试、无静默降级

**主张**：关键行为用显式契约与测试锁死（schema、错误码、事件、预算、取消、权限、回放）；mock 只用于测试/示例，生产路径 fail-fast 或显式标注降级。

**为什么**：多组件/多路径/多插件的系统，行为靠文档约定不可靠；静默 fallback 是最隐蔽的可靠性/安全漏洞来源。

**在 HydraForge 的落点**：
- 修复 legacy mock fallback/假 usage（`L-C2`）；补齐守卫测试与 manifest 一致性检查；
- 每个 loop/组合能力有最小契约测试 + 回归夹具；verifier 用可复现命令取证；
- 文档头四字段、验证命令、索引登记按 `docs/architecture/README.md` 规范；
- 变更通过 OpenSpec/ADR 流程；关键不变量用 guard test 锁死（已有文化延续）；
- 对跨层组合（turn→meta、子引擎、并行）配 mock + 真 LLM 分层测试，CI 不具备真 key 时明确 skip/blocked 语义。

**反模式**：测试里默认成功、生产里也默认成功；文档与代码漂移不设守卫；未声明的全局状态。

---

## 四、目标参考架构

```
┌──────────────────────────────── 宿主 / API / CLI / TUI ─────────────────────────────┐
│ 配置：AgentConfig / SessionConfig / Budget / Policy / ModelRouter          │
└──────────────────────────────────────┬─────────────────────────────────────────────┘
                                       ▼
┌──────────────────────────── Turn Loop（交互控制面）────────────────────────────────┐
│ ChatSession：会话/历史/compaction/steering/持久化/取消                            │
│ AgentHarness：prompt→assemble→provider→tool calls→执行→回填→判断继续               │
│ 能力：native tool protocol / free-text fallback（显式）/ streaming / extension hooks │
└──────────────────────────────────────┬─────────────────────────────────────────────┘
                                       │ ExecutionContext（预算/取消/策略/provider/上下文/trace）
                                       ▼
┌──────────────────────────── 能力层（可调用，不持顶层循环）──────────────────────────┐
│ ToolRegistry / 宿主工具（fs、shell、网络等；policy+approval+audit）                 │
│ MetaLoopCapability：生成 → 校验 → 注册 → 执行动态图（受预算/策略/深度/取消约束）       │
│ DslWorkflowCapability：单趟模板/子图（react、plan_execute、fork_join）               │
│ ParallelMapCapability：结构化并发（分支预算/取消/确定性合并）                        │
│ Memory / ContextProjection / ArtifactStore（显式上下文视图）                        │
└──────────────────────────────────────┬─────────────────────────────────────────────┘
                                       ▼
┌──────────────────────────── 执行运行时（DSLEngine / TopoScheduler）──────────────────┐
│ 无环 DAG 调度 / 节点执行 / generate_subgraph 动态图重建 / 工具/LLM 调用             │
│ 预算/取消/事件/trace 由 ExecutionContext 统一注入                                    │
└──────────────────────────────────────┬─────────────────────────────────────────────┘
                                       ▼
┌──────────────────────────── 模型/Provider 与工具底座 ──────────────────────────────┐
│ ILLMProvider / ITurnProvider / 装饰器（成本/记录/路由）/ 插件 / ToolCoordinator     │
└────────────────────────────────────────────────────────────────────────────────────┘

（离线平面，不嵌入主 turn）
┌──────────── Trace / Event Store → Eval Harness → 候选生成（GEPA/MCTS/Compiler）─────┐
│ → Behavioral Regression / MutationGovernor → Genome/版本发布/回滚 → 生产加载已发布版 │
└────────────────────────────────────────────────────────────────────────────────────┘
```

**核心信息**：主运行时的唯一循环是 Turn Loop；所有“更复杂的循环”都降为 **capability + 明确契约**；离线进化平面与在线执行平面通过 trace/版本化产物解耦。

---

## 五、分阶段建设路线

### Phase 0 — 收口基础风险（对应清理计划 P0）

**目标**：消除会误导使用/破坏契约的结构性风险。

- 决策并收敛 `L-C1` 双路径默认；`L-C2` legacy fail-fast/usage；`L-C3` 错误码信封；`L-C4` provider 显式传播；`L-C5` 最小预算/取消贯通；`L-C6` 子引擎策略默认安全；`L-C7` fork 语义确定；`L-C8` 清债。
- 出口判据：`loop/run` 不再静默 mock 成功；默认路径语义唯一；错误码可穿透；并行 meta 可用；取消/总预算至少最小闭环；子引擎无默认 auto-approve 危险面。

### Phase 1 — 统一契约与可观测性（对应契约文档 Stage 1–2）

**目标**：一条 run 可追踪、可回放、可截断、可预算。

- `L-I1` ExecutionContext 最小贯穿；`L-I2` 事件/trace/replay + 统一 usage；`L-I3` SubEngineContract；`L-I6` 信封/taxonomy/manifest 守卫。
- 出口判据：所有关键路径有 trace；子引擎事件可见；预算/取消有硬契约；错误 taxonomy 测试通过；并行/结构化并发基础契约。

### Phase 2 — 程序合成与上下文能力（对应契约文档 Stage 2–3；后续方向，不进入本轮验收）

**目标**：meta-loop 达到生产可用的受控程序合成；上下文/记忆可工程化。

- `L-I4` 生成图校验/结构化修复/受控宿主工具转发（需 ADR）；`L-I5` 结构化并发；`L-I7` ContextProjection/compaction/artifact/记忆接口。
- 出口判据：非法/越权/预算/取消全部确定行为；生成图可回放；长上下文 token 可控；子能力只接收授权上下文。

### Phase 3 — 评估驱动的进化闭环（后续方向，多 change 拆分，不在本轮验收）

**目标**：从生产 trace 到版本化能力的离线闭环可重复、可回归、可回滚。

- `L-I8` eval harness + trace 导出 + GEPA/MCTS 标准装配 + `workflow_materializer` 路线 + genome/版本发布/回滚；保持治理与回归门、反向指标/反作弊约束。
- 出口判据：最小 trace→eval→candidate→regression→promote 闭环通过；运行时不加载未发布变异；有回滚演练。

### Phase 4 — 高级能力（可选/按需求另立项；非承诺）

- 多代理/子代理编排（结构化并发 + 共享 artifact/blackboard + 预算/深度治理）；
- 更强记忆/检索、跨 run 学习；
- 模型路由与成本策略优化、缓存/批处理；
- 更强安全沙箱与供应链治理；
- 多模态/跨进程/持久化执行（durable execution）等按产品需求评估。

> 顺序原则：**先契约与可观测，再程序合成与并发，再闭环进化**；不要在没有 trace/预算/策略的情况下扩大自主性。

---

## 六、关键指标与验收口径（建议，非本轮强制门禁）

> ⚠️ 下表为**指标候选清单**，尚未提供基线值、采集脚本、数据源与 CI 落点；在补齐这些之前，**不得**把它们当作已生效验收门禁或宣称达标。每个阶段实施时只选择该阶段可采集且可复现的子集，并把采集命令/夹具写入对应 change。

| 指标 | 定义（建议） | 目标 / 用途 |
|---|---|---|
| 任务成功率 | eval golden tasks / 生产采样任务成功比例 | 主要效果指标 |
| 工具调用成功率 | 成功工具调用 / 总调用（结构化错误分类） | 定位工具/协议问题 |
| 端到端延迟 | p50/p95（run / turn / tool / meta 子调用） | 体验与性能 |
| Token / Cost per task | 含子引擎与重试的总消耗（统一账本） | 成本控制与路由 |
| 预算遵守率 | 超预算 run 数 / 总 run 数（应为 0） | 预算契约 |
| 取消响应 | 取消请求到实际停止/返回的时间 | 可控性 |
| 可重放度 | 使用记录输入可重放出相同事件/结果结构的 run 比例 | 调试/eval/进化可信度 |
| 回归退化 | 行为回归测试失败率 / `drop_ratio`（仓库反向指标规则） | 发版门 |
| 策略覆盖 | 工具调用经 policy/approval/audit 的比例（目标 100%） | 安全 |
| 错误分类准确率 | 结构化错误码端到端保持率（无 Unknown 吞没） | 诊断/重试策略 |
| 生成图接受率 | 生成图通过校验的比例、repair 后成功率、平均重试次数 | meta-loop 质量 |
| 上下文效率 | prompt token 使用率、压缩触发/效果、上下文相关失败率 | 上下文工程 |
| Evolution 有效率 | 候选通过回归并发布的比例 / 回滚率 | 自进化健康度 |

**验收要求**：这些指标应有可复现命令/脚本、固定夹具、在 CI 或发布门中可执行；不能只靠人工估计。

---

## 七、反模式与边界

1. **第二循环持有者**：任何组件试图自己决定“再来一轮 turn”或绕过 harness 直接调 provider 形成顶层循环。
2. **静默 fallback / 假成功**：mock 在缺 provider/缺能力时返回 `success=true`；字符串猜测错误。
3. **无界自主**：无预算/深度/取消的生成图递归或进化搜索；运行时未治理的自我修改。
4. **上下文泄漏**：隐式把全部宿主历史/敏感数据复制入子引擎；无授权的记忆/artifact 读取。
5. **把推理状态藏进全局/TLS**：provider、预算、policy 用全局/线程变量隐式传播。
6. **命名负债**：把单趟模板/薄壳叫“loop”，诱导使用者误解并发/循环语义。
7. **只做观测日志不做契约**：事件/错误码/权限不进入类型/测试/守卫，文档漂移无人发现。
8. **伪并行**：不定义合并顺序/错误策略/取消的分支并发；或把并发度写死。
9. **多账本相加双计**：把 `HarnessRunResult`、CostTracker、ToolUsage、事件用量相加当作总耗；必须单账本多投影。
10. **把工具面三态当审批判据 / `uncensored` 逃生口**：工具面与审批面是两个轴；无策略/无元数据/无 transport 应按 ADR-0092 fail-closed。

---

## 八、需要决策/立项的事项（建议清单）

> 这些事项超出本文（分析文档）权限；按仓库治理路由处理。

| # | 事项 | 建议路由 | 关联 |
|---|---|---|---|
| 1 | 默认 loop 路径收敛（harness 默认、显式 legacy、`enable_turn_loop=true` 缺配置 fail-fast；只弃用 ChatSession 隐式 fallback） | **ADR-0095** + OpenSpec | `L-C1` / `L-C2` / `L-C9` |
| 2 | run 级执行作用域：provider resolver/bundle（ITurnProvider/ILLMProvider）、取消域、分层预算、单账本多投影 | **ADR-0096** + OpenSpec（E1/E2 切片） | `L-C4` / `L-C5` / `L-C9` / `L-I1` |
| 3 | 子引擎工具面（默认 isolated）/审批面（ADR-0092 fail-closed）/审计；宿主工具转发默认关闭 | **ADR-0097** + OpenSpec | `L-C6` / `L-I3` / `L-I4` |
| 4 | 工具错误信封 lossless wire code（已知 typed enum + 扩展 string） | **ADR-0023 amendment** + OpenSpec | `L-C3` / `L-I6` |
| 5 | 统一事件/trace/replay schema 与事件主题登记（domain 清单同步；不让 NodeExecutor 发 tool.execution.*） | ADR-0068 Appendix A/domain 登记 + OpenSpec | `L-I2` |
| 6 | meta-loop 生成图类型/schema 校验与 repair retry 语义 | OpenSpec（接口/行为改变时同步 ADR） | `L-I4` |
| 7 | 结构化并发与 DSL fork 语义（先取证；不改固定 4-worker/fork 串行除非另立 ADR + benchmark） | 设计文档 + ADR/OpenSpec | `L-C7` / `L-I5` |
| 8 | `evolution` 离线流水线装配、工具暴露策略与版本化发布（多 change） | OpenSpec；涉及安全/权限部分走 ADR | `L-I8` |
| 9 | deprecated C++ loop 删除或迁移、g1 迁移、manifest 治理（删不存在声明，不新增实现） | 按 ADR-0089 v1.4 既有轨迹 + OpenSpec | `L-C8` |
| 10 | ADR-0094 as-built 签批（✅ 2026-12-21 作者裁决）；D4/D6/V7 限制待 ADR-0096 实施同步 | 已办 | ADR-0094 |

---

## 九、验证命令（可复现）

```bash
# 文档头四字段与索引
head -12 docs/architecture/sota-agent-engine-principles-2026-12.md
grep -n "sota-agent-engine-principles-2026-12" docs/architecture/README.md

# 当前核心架构证据（turn loop / meta-loop / bridge）
grep -n "enable_turn_loop\|use_harness" pdk/chat_session/src/chat_session.cpp include/agenticdsl/pdk/chat_session.h
grep -n "harness.turn\|harness.run\|execute_tool_calls" pdk/chat_session/src/agent_harness.cpp
grep -n "execute_generate_subgraph" src/modules/executor/node_executor.cpp
grep -n "append_dynamic_graphs\|rebuild_dynamic_graph" src/modules/scheduler/topo_scheduler.cpp
grep -n "loop/meta_loop\|run_meta_loop" pdk/loop_agent/src/pdk_entry.cpp

# 进化 / 评估组件与接线现状
grep -rn "register_cognitive_tools\|materialize_to_dsl\|apply_harness_mutation" src/ pdk/ examples/ tests/ --include=*.cpp --include=*.h
grep -n "class GEPALoop\|reflect_and_commit" include/agenticdsl/cognitive/gepa_loop.h
grep -n "class MCTSWorkflowSearch\|SearchResult search" include/agenticdsl/cognitive/mcts_workflow_search.h

# 策略/事件/预算现状检查点
grep -n "ApprovalHandler\|ApprovalPolicy\|exposure_policy\|llm_call_consumer" src/core/engine.cpp pdk/chat_session/src/agent_harness.h pdk/chat_session/src/chat_session.cpp
grep -rn "dsl\." src/ pdk/ include/ --include=*.cpp --include=*.h | head -20
```

> 本文是架构分析/路线建议，不构成实现完成证据；任何能力状态以代码与 verifier/CI 证据为准。

---

## 十、关联与下一步

- 架构事实基线/组合矩阵：[loop-architecture-2026-12.md](loop-architecture-2026-12.md)
- P0 结构风险清理：[loop-cleanup-plan-2026-12.md](loop-cleanup-plan-2026-12.md)
- P1 契约/可观测性：[loop-contracts-observability-2026-12.md](loop-contracts-observability-2026-12.md)
- 自进化/治理 SoT 继续按既有 `self-evolution-architecture-2026-08.md` / `harness-architecture-2026-09.md` / `rsi-architecture-2026-09.md` 执行；本文只补充“agent 引擎层”的目标原则与路线。

> 下一步建议：先对 §八 的决策事项做路由（ADR / OpenSpec / 直接修复），**本轮只推进 Phase 0（清理）与必要的 Phase 1 契约基线**；Phase 2–4 作为后续方向，另按需求/评估立项。每阶段以可复现指标（补齐采集脚本后）与守卫测试收口，而不是以“功能已实现”口头宣告。
