# Coding Agent 目标与架构重述（2026-11-27）

> **性质**: 目标重述 + 架构定位 + 关键决策建议。**不是** ADR；需要正式决策的点在 §五 单列，各自走 architect 流程。
> **输入**: Pi 能力基线（`docs/research/2026-11-27-pi-capability-baseline.md`）、HydraForge 现状盘点（同文件 §四）、RDDF 状态梳理（`.rddf/audits/2026-11-27-rddf-status-review.md`）。
> **作者**: builder 侧调研草稿；improvement 立项前仍需 planner/metis 复审（见 §七）。

---

## 一、为什么要重述

过去 4 个月项目的重心从「DSL 执行引擎」漂移到「Harness / RSI / 自进化」再漂移到「L2 reference example」。结果是三套叙事并存：

| 叙事 | 载体 | 今天的问题 |
|------|------|------------|
| AgenticOS（万物皆 Agent，Agent 皆 Plugin） | `docs/specs/architecture.md` | 五层模型成立，但没有回答「一个能干活的 coding agent 长什么样」 |
| Harness / RSI / 自进化 | `docs/architecture/*-architecture-*.md` | 闭环骨架齐备，但被评测的对象（coding agent）本身能力不足，进化上限被锁死 |
| pdk_chat_demo | `examples/pdk_chat_demo/` | 是 demo：单轮 ReAct、工具靠自由文本解析、`tokens/cost` 恒 0、流式是假的 |

同时，`docs/research/pi-agent-vs-pdk-chat-demo-analyze.md`（2026-07-30）的差距表已经**过期**：其中 P0/P1/P2 的多数项（会话树、事件钩子、消息队列、CLI 丰富化、provider 动态发现）已 ship，但该文档仍在被引用为「下一步」。

**重述的目的**：给出一个可判定、可排期、可验收的 coding agent 目标，并把「与 Pi 对齐」从口号变成 70 条可勾选的机制清单。

---

## 二、目标（Objective）

### 2.1 一句话

> **把 `pdk_chat_demo` 从「DSL 驱动的单轮对话 demo」升级为「与 Pi 行为对齐的 coding agent」：由 C++ harness 持有 turn/run 生命周期，由原生 tool calling 驱动行动，由 JSONL 树会话 + 压缩承担记忆，由 print/JSON/RPC/SDK 承担接口；DSL 图保留为「程序化编排层」，不作为 turn 循环的唯一载体。**

### 2.2 三层目标

| 层 | 目标 | 判定 |
|----|------|------|
| **O1 能力对齐** | Pi 的 70 条机制清单实现 **≥ 60 条 ✅**（计数指标，60/70 = 85.7%；**不是加权百分比**），其余条目有明确的「不采用」或「⚠ 范式差异」理由 | 逐条勾选，见 `docs/research/2026-11-27-pi-capability-baseline.md` §三；阶段门禁用加权 %（见 roadmap §一） |
| **O2 可验收** | 每个 Phase 结束时，用**同一个**真实任务（见 §六）跑通并通过自动化测试 | ctest + 真实 LLM 双轨；不接受「mock 通过即通过」 |
| **O3 不丢差异** | DSL 图、fork/join、预算、插件进程隔离、自进化 harness 五项差异能力在 O1 完成后仍可用 | 回归测试不下降（drop_ratio ≤ 5%，per AGENTS.md Reverse Indicator Rule） |

### 2.3 「对齐」的定义（避免无限扩张）

对齐 = **行为等价**，不是**实现等价**：

- 接受：C++ 实现、不同的文件格式细节、不同的命令名（文档映射）。
- 不接受：缺机制。例如「Pi 能多轮工具调用而我们不能」不是实现差异，是能力缺失。
- 明确不对齐：TypeScript 扩展生态、40+ provider 全覆盖、全屏 TUI、npm 包分发、microVM 沙箱。这些进 §七 非目标。

---

## 三、架构重述

### 3.1 分层（既有五层模型不变，Harness 是 L4 的内部结构）

既有 L0-L4 **不变**（`docs/specs/architecture.md`）；Harness 是 **L4 的内部结构**，**不新增 L3.5 层**
（ADR-0090 §二.4 决策 + §七.2 同步项）：

```
L4  Application Services      pdk_chat_demo（coding agent 实例）
   └─ Harness（L4 内部结构）     turn/run 生命周期、请求组装、队列、压缩、工具装载、事件
L3  PDK Contract              工具/命令/插件宏、IInteractionBus、IToolRegistry、Policy
L2  Plugin Tools              fs / shell / session / budget / provider / temporal / model_router
L1  OS Services               SessionManager(JSONL 树) / ContextCompactor / Budget / Trace / SkillInterpreter
L0  Runtime Core              MarkdownParser → DAG → TopoScheduler → NodeExecutor → LayeredContext
```

**关键点**：Harness 是 L4 的内部结构，不构成新的一层；它调用 L0 执行「单 turn 推理图」，也直接调用 L2 工具。

### 3.2 两个循环，各归其位

| 循环 | 归属 | 职责 | 现状 |
|------|------|------|------|
| **turn/run 循环** | Harness（C++，新增） | 组装请求 → 调 provider → 解析 tool calls → 执行工具 → 回填 → 决定是否再开 turn；steering/follow-up 队列；中止；压缩检查点 | **不存在**（今天由单趟 DSL 图充当，且无回边） |
| **单 turn 推理** | DSL 图（保留） | `think`（prompt 模板）→ 可选 `decide` / `plan` → 输出 | 存在（`lib/loop/react.agent.md`） |
| **结构化编排** | DSL 图（保留） | plan_execute、fork_join、自定义 `.agent.md` | 存在（部分能力串行） |

**这解决了 ADR-0089 的冲突**：ADR-0089 软停用的是「C++ 实现的 *reasoning* loop（ReactLoop/PlanExecuteLoop）」，不是「*harness* 的 turn 循环」。Harness 循环不是 agent 推理循环，它不持有 prompt 策略，只持有协议与状态机。因此**不需要反转 ADR-0089**，只需新增 ADR 明确边界。

> **该判断已由代码与运行时实验证明**（回边 → `Unmet dependencies or cycles`；同一 `run()` 内节点只执行一次；跨 `run()` 重跑但循环在调用方；子引擎不注册 `loop/run`）。详见 `docs/research/2026-11-27-dsl-agent-loop-feasibility.md`。

### 3.3 记忆面

```
SessionManager (JSONL 树)
  ├─ entry: message | tool_result | model_change | compaction | branch_summary | context_edit | usage | label
  ├─ active branch → build_context_entries() → LLM messages
  └─ compaction: 摘要 entry 替换旧消息；原始 entry 永不删除
ContextCompactor
  └─ 阈值触发 / 切点选择 / 摘要生成 / overflow 恢复
```

今天已有 JSONL 树 + 压缩骨架；缺的是 Pi 语义（切点白名单、`firstKeptEntryId`、overflow 恢复、分支摘要、`context_edit`）。

### 3.4 行动面

```
Assistant response (text + tool_calls)
        ↓ 原生 function calling（新增）
Harness: 校验参数 → before hook → 执行（可并行）→ after hook → tool_result 消息
        ↓
ToolRegistry（55+ 工具，进程内 + .so 插件）
```

今天的问题是：**工具清单从不发给模型**（`loop/run` 忽略 `tools` 参数），工具调用靠 `parse_react_decision` 解析自由文本，且只取 `tool_calls[0]`。这是 P0。

### 3.5 接口面

```
AgentSession ──┬─ interactive（现有行式 CLI）
               ├─ print（一次性，退出码语义）
               ├─ json（JSONL 事件流）
               ├─ rpc（stdin/stdout JSONL 命令）
               └─ SDK（C++ 嵌入 API，ChatSession 已是雏形）
```

Pi 的判据是「所有接口共用同一 agent + session 机制」。HydraForge 今天只有 interactive，`--print` / `--offline` 是死 flag。

### 3.6 扩展面

| Pi | HydraForge 今天 | 建议 |
|----|-----------------|------|
| 进程内 TS 扩展（~35 事件） | `ToolCoordinator` hook（4 类）+ IInteractionBus | **不引入 TS**；把 hook 面扩到 session/turn/tool/compact，插件经 .so 订阅 |
| Skills（Agent Skills 规范） | `.skill.md` 命令式脚本 + 进程隔离 | 兼容 Agent Skills frontmatter（name/description），全文按需加载 |
| Prompt templates | 3 套并存，未接 chat | 统一为「命令模板」，在进 agent 前展开 |
| Packages / themes | 无 | **非目标**（不做 npm 生态；themes 可选后置） |

### 3.7 安全面（必须显式声明）

Pi 的立场：**没有内置权限系统，工具以进程 OS 权限运行，隔离靠容器**。

HydraForge 的资产更厚（PathPolicy / ShellGuard / SecureToolRegistry / IApprovalHandler / SkillInterpreter 子进程），但**生产 chat 路径全部绕过**：`loop/run` 直连 registry，审批回调恒 `true`，`SecureToolRegistry` 只在测试里实例化。

目标：不是「比 Pi 更安全」的口号，而是**把已有的安全设施真正接到 chat 主路径**，并像 Pi 一样在文档里声明边界（进程隔离 ≠ 沙箱）。

**Git 操作类比**：Pi 的 `docs/security.md` 明确写「trust 不是启动边界」「context files 不看 trust」。HydraForge 也必须写同样的否定式声明，否则读者会误以为 PathPolicy 是默认生效的。

### 3.8 差异能力：LLM 自写工作流（meta-loop）

除 turn/run 外，DSL 还有一条 Pi 没有的路径：`generate_subgraph` 让模型**每轮写一整张 DAG**，调度器执行后由模型决定是否继续。实测可自繁殖（`docs/research/2026-11-27-generate-subgraph-loop-capability.md`），但当前受 4 个缺陷约束（ready queue 未清理、动态 `end` 全局终止、预算硬失败、生成调用不计数）。

定位：**不与 turn/run 竞争**——turn loop 是「模型选动作」，meta-loop 是「模型写程序」。不建议进 13 周主计划；D1/D2 作为现有缺陷顺手修，产品化留作扩展点（`.rddf/improvements/dsl-generator-loop-hardening.md`）。

---

## 四、Pi 能力基线（摘要）

完整 70 条见 `docs/research/2026-11-27-pi-capability-baseline.md` §三。九组与 HydraForge 初评：

| 组 | 机制 | Pi | HydraForge（初评） | 差距性质 |
|----|------|----|--------------------|----------|
| A | turn/run 状态机（6 条） | 完整 | ≈2/6 | **核心缺失**：没有多 turn 工具循环 |
| B | 请求组装（7 条） | 完整 | ≈1.5/7 | 缺 AGENTS.md、prompt 分段、技能按需加载、多模态 |
| C | 会话可编辑性（5 条） | 完整 | ≈2.5/5 | 树 / 分支已 ship；缺 context_edit、usage entry |
| D | 压缩（13 条） | 完整 | ≈2.5/13 | 有骨架，缺 Pi 语义与 overflow 恢复 |
| E | 工具调用（12 条） | 完整 | ≈4/12 | **核心缺失**：无原生 tool calling、无并行、无截断契约 |
| F | 模型层（8 条） | 完整 | ≈2/8 | 缺 thinking level、虚拟模型、按模型窗口 |
| G | 扩展/资源（8 条） | 完整 | ≈2/8 | 有 hook/插件；缺 packages、模板、Agent Skills 规范 |
| H | 信任/权限（5 条） | 声明式 | ≈0.5/5 | 设施有，未接线；无项目信任 |
| I | 接口（6 条） | 完整 | ≈1.5/6 | 只有 interactive + 嵌入 API |

**初评合计 ≈ 18.5/70（26.4%）**。该数字是「机制条目覆盖率」（✅ 计 1，🟡 计 0.5，⚠ 不计），不是代码量；每条在立项前必须重新取证（避免再次出现 2026-07-30 那种「差距表过期」）。

---

## 五、关键决策点（需要 ADR）

| # | 决策 | 建议 | 理由 | 需要谁 |
|---|------|------|------|--------|
| **D1** | turn 循环由谁持有：DSL 图 vs C++ Harness | **C++ Harness 持有**；DSL 降为单 turn 推理/编排 | DAG 无环是硬约束，循环无法在 DSL 内表达；Pi 的参考实现也是 harness 持有 | architect + oracle + critic |
| **D2** | 工具协议：自由文本 vs 原生 function calling | **原生 tool calling 为默认**，保留文本解析作 fallback | 模型不知道工具清单 = 不可能可靠调用；`tool_calls` 已被所有主流 provider 支持 | architect |
| **D3** | 扩展模型：进程内 vs .so 插件 | **保持 .so + 事件扩展**，不引入 TS | 进程隔离是既有差异能力；Pi 的扩展与主进程同权限，本就不安全 | architect |
| **D4** | 安全默认值：全自动 vs 审批 | **默认 Agent 模式 + 危险工具审批**；PathPolicy/ShellGuard 接入主路径 | 已有设施闲置；Pi 的「无权限系统」是明确的产品选择，不等于我们要复制 | architect |
| **D5** | 接口优先级：先 RPC 还是先 JSON | **先 JSON（事件流），再 RPC** | JSON 是 RPC 的子集；JSON 同时是测试与回放的载体 | planner |

> D1/D2 是路线图的前置；D3/D4/D5 可以在对应 Phase 开始前决策。**未决策前不得开工**（避免按错误架构写代码）。

> **2026-11-28 更新**：D1 已由 `docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md` 正式化（D1 = C++ Harness 持有，与上表建议一致）；
> D2 已由 `docs/adr/adr-0091-native-tool-calling-protocol.md` 正式化（原生 function calling 为默认 + 文本解析 fallback，与上表建议一致）。
> D3/D4 仍未决策；D4（安全默认值）在 1.4b3 已部分落地为 `model_only` 档 + 默认拒绝的审批缝，
> 但**审批 UI / 策略来源**（`ToolCoordinator` 接线）仍待 D4 正式化。
>
> **2026-12-01 更新**：**D5 已由作者批准**（`先 JSON（事件流），再 RPC`）。决策与落地记录见
> `openspec/changes/archive/2026-12-01-interfaces-json/` —— Phase 3.1 前半（`--print` / `--mode json` /
> 有序关闭 / SDK `dispose()`）已按该顺序 ship；`--mode rpc` 与 #67/#68 留后续 change。

---

## 六、成功判据

### 6.1 统一验收任务（每个 Phase 都要跑）

> 在一个真实 C++ 仓库里完成：读 `AGENTS.md` 规则 → 搜索并读 2 个文件 → 改 1 个文件 → 跑构建 → 根据失败修 1 次 → 输出总结。

判据：
1. 全程无需人类介入工具调用（工具选择由模型决定）。
2. 每个工具调用有 `tool_execution_start/end` 事件，参数与结果可回放。
3. 会话可从任意节点 fork 并继续。
4. 触发一次压缩后，任务仍能完成（摘要保留目标与关键决定）。
5. `usage`（tokens/cost）非零且与 provider 返回一致。
6. 中止后队列消息回到输入侧，不丢失。

### 6.2 Phase 门禁

> 下表 P0–P3 指**实施阶段**（roadmap Phase 1–4）；roadmap 的 **Phase 0 是决策阶段**，不设验收任务门（只有 ADR 与测试门）。

| 实施阶段（roadmap） | 门禁 |
|----------------------|------|
| P0（Phase 1） | 验收任务能用**单次**真实 LLM 调用完成 3 步以上工具链（多 turn 生效） |
| P1（Phase 2） | 压缩后继续完成任务；AGENTS.md 规则生效（改文件前先读规则） |
| P2（Phase 3） | `--print` 与 `--mode json` 能跑同一任务并产出等价结果 **且 插件能阻断一次危险工具调用**（门控拒绝 ⇒ 该调用**不执行**，模型收到可读拒绝结果） |
| P3（Phase 4） | 一个外部 MCP server 的工具可被调用；`/model` 切换后任务可继续 |

> **2026-12-03 增补（作者裁决，architect 执行）**：P2 门禁增加「插件能阻断一次危险工具调用」。
> 理由：Phase 3 的产物是**接口与扩展面**；此前 P2 只验「同一任务的两种输出等价」（= 接口一致性），
> **不验扩展面是否真的有控制力** ⇒ 一个「订阅了事件但什么也拦不住」的扩展面也能过门。
> 证据（可机判）：**两条通路均须有 E2E 证据** —— ① hook Deny 路径
> （`tests/test_hook_wiring_e2e.cpp`：Deny ⇒ 工具**未执行** + `tool.audit.denied` 可归因到 hook 名与理由）
> 与 ② 扩展门控拒绝（`tests/test_pdk_chat_session_extension_events.cpp`：`tool.before_call` 拒绝 ⇒
> 工具**未执行** + 回填一条拒绝结果）。⚠️ **不豁免其中一条**（两条护的是不同机制：
> ADR-0069 的 hook 面 vs ADR-0069 §8 的扩展事件面）。
> ⚠️ **该门禁不要求「插件一定拒绝」**：要求的是「**能**拒绝」⇒ 门禁验的是**通路存在且生效**，
> 不是「默认策略就是拒绝」。失败策略语义见 `docs/specs/extension-events.md`（通知 fail-open /
> 门控 fail-closed）。

### 6.3 反向指标

- drop_ratio ≤ 5%（现有 ctest 不下降）。
- 五个差异能力（DSL 图 / fork-join / 预算 / 插件隔离 / harness）在每 Phase 结束时各有一条回归测试。

---

## 七、非目标（明确不做）

| 非目标 | 原因 |
|--------|------|
| TypeScript 扩展运行时 | 语言与安全模型不符；扩展能力用 .so + 事件补齐 |
| 40+ provider 全覆盖 | 先做 8 个已支持的 + OpenAI 兼容端点；provider 广度不是能力短板 |
| 全屏差分 TUI | 行式 + 树渲染够用；TUI 是 UX 打磨，不是 agent 能力 |
| npm 包分发 / themes | 生态问题，不是 coding agent 能力 |
| microVM 沙箱 | 声明边界 + 容器化文档；不在进程内造沙箱 |
| 内置 sub-agent / plan mode | Pi 也没有；HydraForge 的 fork-join 已覆盖并行，plan 由 plan_execute 覆盖 |
| 反转 ADR-0089 | 软停用的是 reasoning loop，不是 harness 循环（见 §3.2） |

---

## 八、文档关系

| 文档 | 角色 |
|------|------|
| `docs/research/2026-11-27-pi-capability-baseline.md` | Pi 70 条机制清单 + HydraForge 逐条现状（证据） |
| `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` | 排期、依赖、Phase 门禁、预算 |
| `.rddf/improvements/coding-agent-*.md` | 10 个工作流的 5-segment 提案 |
| `.rddf/audits/2026-11-27-rddf-status-review.md` | 既有提案的状态收口 |
| `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` | **现状态**：Phase 1 已落地什么 / 差什么 / 覆盖率复算（2026-11-30 逐条取证） |
| `docs/research/pi-agent-vs-pdk-chat-demo-analyze.md` | **历史文档**，2026-07-30；其差距表已被本文件取代 |

> 本文件与路线图是**草稿级**：D1/D2 需 ADR 正式化；improvement 需 planner/metis 复审后才进入 rdd-builder。
