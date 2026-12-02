# Objective 路线图：对齐 Pi 的 Coding Agent（2026-11-27 → 2027-02）

> **目标文档**: `docs/architecture/2026-11-27-coding-agent-objective.md`
> **能力词典**: `docs/research/2026-11-27-pi-capability-baseline.md`（70 条，当前 26.4%）
> **状态梳理**: `.rddf/audits/2026-11-27-rddf-status-review.md`
> **维护**: 每 Phase 结束更新 §三 进度表 + §六 风险；Single-Dev，串行为主。

---

## 一、总览

> **术语消歧（2026-11-28）**: 本文件里 `D1`/`D2`/`D3` 出现在两套语境 ——
> **决策点**（objective §五：turn 循环归属 / 工具协议 / 扩展模型 / 安全默认值 / 接口优先级）
> 与 **缺陷编号**（`generate_subgraph` 元循环缺陷，见 `docs/research/2026-11-27-generate-subgraph-loop-capability.md`
> 与 `tests/DSL_KNOWN_DEFECTS.md`）。**引用时必须带上下文**；本文件 §九 附近出现的 D1/D2/D3 指缺陷，
> §五 附近的 D1/D2 指决策点。ADR-0090 = 决策 D1，ADR-0091 = 决策 D2。

```
Phase 0  决策与收口        2.2 周（11 人日） ADR×2 + rddf 状态收口 + 验收任务 + 测试门
Phase 1  可用的 Agent 循环  3.5 周           turn/run · 工具协议 · 用量账本 · 工具暴露度 · 持久化统一
Phase 2  上下文与记忆      3.5 周           最小模型目录 · 请求组装 · 压缩 v2 · 真实流式
Phase 3  接口与扩展        3 周             print/json/rpc/sdk · 扩展事件面
Phase 4  生态与 UX         3 周             MCP（全局） · 模型/路由 · 会话 UX · 信任 · 项目级 MCP
```

**总估时 ≈15 周（≈75 人日）**，不含真实 LLM 调试的不可控时间。比初版（13 周 / 65 人日）多 2 周：Phase 0 工期修正 +5 人日、审计补入的 9 条工作项 +5 人日、工具暴露度与持久化统一 +4 人日（见 `.rddf/audits/2026-11-27-pi-alignment-coverage.md` §四 S4 / §六 S1）。

**验收口径（两层，不可混用）**

| 层 | 指标 | 用途 | 当前 |
|----|------|------|------|
| **O1 终态** | **✅ 条数 ≥ 60**（计数，不是百分比） | 最终能力对齐 | 3 |
| **阶段门禁** | **加权累计 %**（✅=1 / 🟡=0.5 / ⚠=0，baseline §三 口径） | Phase 出口 | 26.4% |

**阶段出口**（本阶段条目全部转 ✅ 时的加权上限；每 Phase 末跑 objective §六.1 验收任务）：

| Phase | 条目数 | 入口 | 出口上限 | 出口下限（验收阈值） |
|-------|--------|------|----------|----------------------|
| 0（含 0.7） | — | 26.4% | 26.4% | 26.4%（只加测试不加能力） |
| 1 | 16 | 26.4% | **41.4%** | ≥ 39% |
| 2 | 20 | 41.4% | **63.6%** | ≥ 61% |
| 3 | 14 | 63.6% | **77.9%** | ≥ 75% |
| 4 | 11 | 77.9% | **91.4%** | ≥ 88%（终态 64 ✅） |

- **初版 45% / 62% / 78% / 86% 作废**：那是按「每命中一条 +1」估的，与 baseline「🟡 记 0.5」不一致（审计 §三）。本表按 baseline 口径复算，条目级映射见 §九.1，可逐条核对。
- 未计入的 6 条：**不采用** #26 #49 #59（理由见 §九.2）+ **⚠ 范式差异** #29 #31 #41。
- #62 原为 ⚠（无上下文文件），2.1 实现后转为可计条目并计入 Phase 2。
- 每个 Phase 出口必须同时更新 `docs/research/2026-11-27-pi-capability-baseline.md` §三.1 的阶段列（唯一数据源）。

---

## 二、Phase 0 — 决策与收口（2 周；估算 11 人日，允许到 2.5 周）

| # | 工作 | 产出 | 验收 |
|---|------|------|------|
| 0.1 | **ADR：turn 循环归属**（C++ Harness vs DSL 图） | `docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md` | 决策含 ≥3 备选方案 + 回滚路径；oracle → critic 双审 |
| 0.2 | **ADR：原生工具协议**（function calling 为默认，文本解析 fallback） | `docs/adr/adr-0091-native-tool-calling-protocol.md` | 同上 |
| 0.3 | RDDF 状态收口（执行 `.rddf/audits/2026-11-27-rddf-status-review.md` §三 A/B/C） | 状态修正提交 | `grep -c '^## Status'` 每文件 = 1；active change ≤ 1 |
| 0.4 | 固化验收任务（写成一个可重跑脚本 + fixture 仓库） | `scripts/acceptance/coding-agent-task.sh`（草案） | 在**当前**能力上跑一遍，记录基线失败点 |
| 0.5 | 冻结旧路线图（D2/D3/D4） | 3 个文档标 COMPLETED / 更新状态表 | 新路线图是唯一「下一步」来源 |
| 0.6 | **DSL 循环能力结论固化**（`docs/research/2026-11-27-dsl-agent-loop-feasibility.md`） | 文档 + 2 个修复项 | 回边实验/跨 run 实验可复现；`agent_loop:` 惰性标签与 `examples/agent_loop` 失效已登记 |
| 0.7 | **测试先行**（`.rddf/improvements/dsl-test-first-harness.md`）：语义套件 + 元循环 E2E（A-I）+ 示例冒烟 + known-defect 翻转 | 4 个新测试文件 + 3 个 label + `tests/DSL_KNOWN_DEFECTS.md` | `ctest -L dsl-runtime\|meta-loop\|smoke` 全绿；D1 修复时 A case 报 unexpected pass |

**工时**：0.1 ADR 2 天 + 0.2 ADR 2 天 + 0.3 收口 1.5 天 + 0.4 验收脚本 1 天 + 0.5 冻结 0.5 天 + 0.6 结论 0.5 天 + 0.7 测试门 3.5 天 = **11 人日（≈2.2 周）**；0.7 不依赖 ADR，可与 0.1/0.2 交替推进，但单人不产生并行收益。

**门禁**
- 0.1 + 0.2 ADR 未签批 ⇒ **不进 Phase 1**。
- 0.7 测试门未绿 ⇒ **不进 1.1**（harness 没有可依赖的 DSL 语义基线）。
- D3（扩展模型）/ D4（安全默认）/ D5（接口优先级）**不在 Phase 0 决策**，但必须在对应小节开工前签批：**D5 → 3.1 前；D3 → 3.2 前；D4 → 4.3 前**（审计 S3）。

---

## 三、Phase 1 — 可用的 Agent 循环（3.5 周）

### 1.1 Turn / Run 循环（P0，5 天）

**做什么**
- 在 `pdk/chat_session`（或新 `src/core/agent_session`）实现 harness 循环：`prompt → assemble → provider → tool calls → results → 判断继续`。
- turn 边界、run 边界、`agent_settled` 三态；`turn_start/end` 事件带 message + tool results。
- `max_steps` / `max_turns` 真正生效（今天 `loop/run` 不读）。
- steering / follow-up 在**正确的边界**注入（当前 turn 后 / run 后），中止时回吐队列。
- DSL 降为「单 turn 推理」：默认路径不再要求 DSL 图，但 `loop_type=plan_execute` 仍走 DSL。

**验收**
- 单元：3 个 provider 脚本（无工具 / 1 工具 / 3 工具串行）跑出正确 turn 数。
- 集成：mock provider 下「读文件 → 改文件 → 跑命令」三步不被提前终止。
- 真实 LLM：DeepSeek 完成同一任务，turn 数 ≥ 3。
- 回归：`lib/loop/*.agent.md` 既有测试不降。

**证据锚点**：`pdk/chat_session/src/chat_session.cpp:487-502`（当前单次 `loop/run`）、`lib/loop/react.agent.md:36-41`（无回边）。

**条目**：#1–#6。**承接提案**：`coding-agent-turn-loop`（What Changes 第 1–4 项；Impact 7 天中的 5 天）。

### 1.2 原生工具协议（P0，6 天）

**做什么**
- 把 `ToolMetadata.input_schema` 序列化为 provider 的 `tools` 字段（OpenAI tools / Anthropic tools / OpenAI-compatible）。
- 解析 assistant 的 `tool_calls`：参数 JSON Schema 校验 + 宽松强制转换（数字字符串、`"true"`、单值→数组），错误作为 tool result 回给模型。
- `tool` 角色消息回填；一次响应内**多工具并行**（`DomainWorkerPool` 或 `std::async`），结果按原序归并。
- 统一截断：2000 行 / 50KB（可配），完整输出落盘并给路径。
- 工具生命周期事件 `start/update/end`，**每条定稿调用必有 end**（含未知工具、非法参数）。

**验收**
- mock provider 返回两个 `tool_calls` → 两个都执行、顺序稳定、结果都进上下文。
- 非法参数（缺字段/类型错）→ 模型收到可读错误并重试一次成功。
- 未知工具名 → `end` 事件仍发出，`isError=true`。
- 真实 LLM：模型在不知道工具清单的情况下不再调用不存在的工具（对比基线）。

**证据锚点**：`pdk/loop_agent/src/pdk_entry.cpp:297`（自由文本解析）、`cloud_adapter.cpp:165-167`（只发一条 user 消息）。

**条目**：#32（声明集）、#34、#35、#37、#39、#43。**承接提案**：`coding-agent-tool-protocol`。（#32 的「活动集可变」在 1.4。）

### 1.3 用量账本与嵌套调用（P0，2 天）

**做什么**
- `loop/run` / harness 返回真实 `tokens_used` / `cost_usd`（当前恒 0；mock fallback 反而写死 42 / 0.001）。
- 用量落为 **usage entry**（不进上下文但计统计，#18）：可回放、可审计，不只从 provider 现算。
- **嵌套调用链**（#38）：子引擎/子 agent 的调用带 chain id，usage 向父级累加，不写进 transcript。
- 每个 provider 适配 usage 字段；无 usage 时按 tokenizer 估算并标记 `estimated=true`。
- 预算控制器接真实消耗；`/cost` 或 footer 可见。

**验收**
- 真实 LLM 一次调用：`total_tokens > 0` 且与 provider 返回值一致（Allowable delta 0）。
- 预算超限触发既有 `budget.checked` 事件。
- 父级 usage = 自身 + 所有嵌套调用之和；chain id 可在事件中回溯。

**证据锚点**：`pdk_entry.cpp:851-852`（硬编码 0）、`:751-752`（mock 假值）。

**条目**：#38。**承接提案**：`coding-agent-turn-loop`（What Changes 第 5 项 + Impact 7 天中的 2 天）——**1.1 与 1.3 是同一提案的两个交付面，立项时只开一个 change**（审计 M3/Q3）。
> **2026-11-30 范围调整（作者裁决 B）**：**#18（usage entry 持久化）移出 Phase 1，归 Phase 2 的 2.2（压缩 v2）** ——
> usage entry 的真实消费者是压缩阈值与成本报表，提前实现会得到一个「没有读者」的 entry 类型。
> Phase 1 的 1.3 只保留**已落地**的「harness 逐 turn 真实累加 tokens/cost」。

### 1.4 工具暴露度与发现（P1，3 天）

- 暴露度分层：`direct` / `model_only` / `deferred` / `hidden`（`codemode` 由 DSL 图等价覆盖，见 §九.2）。
- 声明集 ≠ 注册集：`loop/run` 的 `tools` 参数真正生效；活动集可变（#32 后半）。
- `deferred` 只进「名字 + 一句话描述」索引；工具搜索/按名激活后下一轮进完整 schema（#40）。
- `hidden` 不可被模型调用；`model_only` 执行前强制门控。

**验收**：55 个工具下首轮声明 ≤ 20；模型激活一个 `deferred` 工具后调用成功；`hidden` 按名调用返回 `isError` 且 `end` 事件仍发出。

**条目**：#32（活动集）、#33、#40。**承接提案**：`coding-agent-tool-discovery-tiering`（新）。

### 1.5 会话持久化统一（P1，1 天）

- 两套持久化（`ChatSession` JSON vs `SessionManager` JSONL）收敛为 **JSONL 单写者**；旧 JSON 迁移或删除。
- 迁移测试：旧文件可读、新写入不丢 entry（baseline §四 事实项，审计 S7）。

**验收**：同一会话在 harness 与 `SessionManager` 两侧 `build_context` 结果一致。

**条目**：（不在 70 条内）

### Phase 1 出口

| 判据 | 阈值 |
|------|------|
| 加权覆盖率 | **≥ 39%**（上限 41.4%：#1-6/18/32-35/37-40/43 共 16 条全部转 ✅） |
| O1 计数 | ✅ 累计 ≥ **18**（基线 3 + 15；**#18 已移出 Phase 1** → 见 1.3 的范围调整，2026-11-30 裁决 B） |
| 验收任务 | objective §六.1 三步工具链完成，turn ≥ 3 |
| 回归 | ctest 不降；DSL 三循环测试全绿 |
| 新增测试 | ≥ 12 个 case（mock 为主，真实 LLM ≥ 2） |

---

## 四、Phase 2 — 上下文与记忆（3.5 周）

### 2.0 最小模型目录（P1，2 天，从 Phase 4 前移）✅ **已 ship（2026-12-01）**

> 交付：`include/agenticdsl/contract/model_catalog.h`（`ModelDescriptor` + 静态表 + `lookup_model` +
> `compaction_threshold_tokens`）+ `src/common/llm/model_catalog_adapter.{h,cpp}` +
> `ContextCompactor` 的 model-id 构造路径；守卫 `tests/test_model_catalog.cpp`（13 例 / 50 assertions）。
> 同批修掉 `cloud_adapter` 的 4096 占位值（否则「provider 覆盖」会把 `qwen-plus` 压成 4096）。
> 归档：`openspec/changes/archive/2026-12-01-model-catalog-minimal/`。

- 只做压缩与成本需要的最小字段：`contextWindow` / `maxOutput` / 输入模态 / 价格。
- 来源：内置静态表 + provider 返回值覆盖；未收录模型用保守默认并告警。
- **目的**：解除「2.2 压缩依赖 4.2 模型目录」的依赖倒置（审计 S2）。

**验收**：`ContextCompactor` 阈值随模型变化；未知模型走默认且日志可查。
**条目**：#51。**承接提案**：`coding-agent-model-metadata`（第 1 项切片；Phase 4 只做 thinking / 路由 / 多模态）。

### 2.1 请求组装（P1，4 天）✅ **已 ship（2026-12-01，核心 + 尾巴 #11/#12/#16/#17）**

> 交付：#7/#8/#9/#10/#62 —— `pdk/chat_session/src/request_assembly.{h,cpp}`（分段 + patch +
> AGENTS.md 发现 + SYSTEM.md/APPEND_SYSTEM.md）+ `--no-context-files` + `docs/security.md`；
> 守卫 `tests/test_pdk_chat_session_request_assembly.cpp`（14 例 / 37 assertions）。
> **尾巴（2026-12-01 同批）**：#11 技能注入、#12 prompt 模板展开、#16 `context_edit`、#17 model 变更 entry
> —— 见 as-built §二.5。
> 归档：`openspec/changes/archive/2026-12-01-request-assembly/`。

- system prompt 分段（preamble / tools / rules / docs / project_context / skills / cwd），支持按名 patch。
- **AGENTS.md 发现**：工作目录 + 祖先链；`AGENTS.override.md` 同目录替换；`--no-context-files` 关闭。
- `SYSTEM.md` 替换 / `APPEND_SYSTEM.md` 追加的文件级约定（#10）。
- 技能只注入 `name/description/path`，`/skill:<name>` 强制加载全文。
- 会话内 model/thinking 变更落 entry；`context_edit` 改未来上下文、不改历史/导出/计费（#16/#17）。
- 上下文文件**不受项目信任门控**（#62）——与 Pi 一致，并在 `docs/security.md` 写明。

**验收**：验收任务中，模型在改文件前**先读**项目规则（行为可观测：先调用 `read AGENTS.md` 或其内容出现在首个请求的 system 段）。

**条目**：#7–#12、#16、#17、#62。**承接提案**：`coding-agent-context-assembly`（#10 与 #16 在其 What Changes 第 3/5 项，原路线图漏列）。

### 2.2 压缩 v2（P1，6 天）

- 触发：`contextTokens > contextWindow - reserveTokens`（默认 16384），`keepRecentTokens`（默认 20000），按模型可配（contextWindow 来自 2.0）。
- 三处检查点 + 跳过条件；切点白名单，**禁止切在 tool result**。
- 压缩边界记录 system prompt / 工具声明 checkpoint（#25），确保摘要后声明不漂移。
- 压缩产物 = 追加 `compaction` entry（`summary` / `firstKeptEntryId` / `tokensBefore`），**不重写文件**；原始 entry 保留。
- 迭代压缩；overflow/length 恢复一次；分支摘要（`/tree` 换枝）。
- 摘要模板固定（Goal / Constraints / Progress / Decisions / Next Steps / read-files / modified-files）。

**验收**：长任务（> 上下文 1.2 倍）在压缩后继续完成；`/tree` 能看到原始消息；换枝产生 branch_summary；压缩后首轮 `tools` 声明与压缩前一致。

**证据锚点**：`src/core/session_manager.cpp:401-464`（当前 compact 重写文件）、`src/core/context_compactor.h:25-60`。

**条目**：#19–#25、#27、#28、#30（#26 不采用、#29/#31 ⚠ 不计，见 §九.2）**+ #18**（usage entry，2026-11-30 从 Phase 1 移入 —— 它的真实消费者是压缩阈值与成本报表）。**承接提案**：`coding-agent-compaction-v2`。

### 2.3 真实流式（P1，4 天，接管 3 个既有提案）✅ **已 ship（2026-12-01）**

> 交付：`CloudStreamingGenerationStream`（httplib `ContentReceiver` + worker 线程 + mutex/cv，
> 边到边解析 SSE）+ UTF-8 码点边界切片（`include/agenticdsl/stream/utf8_chunk.h`）+
> sink 所有权契约（roadmap 的「`shared_ptr` **或**明确 owner」取后者：零生产调用方，不为不存在的消费者改签名）。
> 守卫 `tests/test_streaming_real_delta.cpp`（4 例：首 delta < 总时长 30% / CJK 跨分片 / 取消 / 非 2xx）
> + `tests/test_utf8_chunk.cpp`（8 例 / 71 assertions）。
> **未做**：`message_update` delta-only（该主题不存在，属 3.1 的 `--mode json`）。
> 归档：`openspec/changes/archive/2026-12-01-streaming-real/`。

- provider 层走 HTTP 增量读取（SSE chunk → delta 事件），不再「阻塞拿全文再切片」。
- UTF-8 边界安全（按码点切分）；sink 生命周期 RAII（`shared_ptr` 或明确 owner）。
- `message_update` delta-only 事件；中止时停止上游读取。

**验收**：首 token 延迟 < 完整响应时间的 30%（同一 prompt 对比）；CJK 文本无乱码；TSan 0 warning。

**接管**：`adr-0072-d1-stream-v2-true-streaming`、`fix-stream-handle-utf8-chunk-boundary`、`fix-stream-handle-sink-lifecycle` 三提案合并进本工作流，原文件标 `SUPERSEDED by coding-agent-streaming-real`。

**条目**：（无；Pi 的流式行为未单列 70 条，不计覆盖率）

### Phase 2 出口

| 判据 | 阈值 |
|------|------|
| 加权覆盖率 | **≥ 61%**（上限 63.6%：#7-12/16/17/19-25/27/28/30/51/62 共 20 条） |
| O1 计数 | ✅ 累计 ≥ 39（3 + 16 + 20） |
| 验收任务 | objective §六.1 压缩后仍完成；规则文件生效 |
| 回归 | drop_ratio ≤ 5% |

---

## 五、Phase 3 — 接口与扩展（3 周）

**开工前置**：**D5（接口优先级：先 JSON 后 RPC）签批后才开工 3.1** —— ✅ **D5 已于 2026-12-01 由作者批准**（记录见 `openspec/changes/archive/2026-12-01-interfaces-json/`）；**D3（扩展模型：.so + 事件，不引 TS）签批后才开工 3.2**（审计 S3）。

### 3.1 接口（P2，6 天）✅ **已 ship（前半 2026-12-01 + 后半 RPC 2026-12-02）**

> **后半（RPC，2026-12-02）**：`--mode rpc` —— stdin 逐行 JSON 请求 → stdout JSONL 响应/事件；
> **12 个命令**（`prompt`/`steer`/`follow_up`/`abort`/`get_state`/`get_messages`/`compact`/
> `set_model`/`get_tree`/`fork`/`clone`/`shutdown`）；`id` 原样回显（#68 ✅）；
> 事件行无 `id`（`type:"event"`）⇒ 消费方可判别。
> 守卫 `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_mode.cpp`（8 例 / 42 assertions）。
> ⚠️ **诚实边界**：Pi 的 RPC 是 **33 个命令**，本批只落地 **12 个** ⇒ **#67 记 🟡（部分）**。
> 并发模型：**带外**（`abort`/`shutdown`/`get_state`/`steer`/`follow_up` —— 长跑 prompt 期间仍生效）
> + **排队**（其余 —— 单 worker 串行，因 `ChatSession` 不可重入）。逐条现状见 as-built §二.8。

- `--print`：一次性，输出最终 assistant 文本；error/aborted 非零退出；非 TTY 自动降级。
- `--mode json`：严格 JSONL，首条 session header，`message_update` delta-only；stdout 只放协议。
- `--mode rpc`：stdin 命令 + stdout 响应/事件，`id` 关联；先实现最小命令集（prompt/steer/follow_up/abort/get_state/get_messages/compact/set_model/fork/clone/get_tree/shutdown）。
- 有序关闭（#69）：EOF / SIGINT 优雅退出，二次信号立即退出；RPC 模式下 `shutdown` 命令同语义。
- SDK 契约：`AgentSession` 的 `dispose()`、runtime 替换（new/switch/fork）、订阅重绑。
- **死 flag 处置**：`--print` 实现；`--offline` **删除**（当前无本地模型路径，保留会误导；未来本地引擎接入时由 4.2 恢复）。审计 Q4。

**验收**：同一验收任务在 interactive / print / json 三种模式下结果等价；json 流可被脚本回放；`--offline` 不再被解析。

**条目**：#65–#70（#69 原路线图漏列）。**承接提案**：`coding-agent-interfaces`。

### 3.2 扩展事件面（P2，6 天）

- 统一事件目录（session / turn / message / tool / model / compact / input）。
- `tool_call` 门控（可 block/改参）、`tool_result` 可改（#36）；`transform_context`；`session_before_*`。
- 扩展组合语义文档（通知/变更/链式/门控/覆盖）+ 错误策略（门控类 fail-closed）。
- command 注册与 prompt 模板展开（`$1` / `$@` / 默认值，#58）。
- Skills 兼容 Agent Skills frontmatter（name/description/allowed-tools），全文按需加载（#57）。
- 资源发现路径可扩展（skills / prompts / themes 目录，#56）；扩展自定义状态持久化（#55）。

**验收**：写一个 .so 插件，订阅 5 类事件并阻断一次危险工具调用；模板命令带参数展开正确；自定义状态重启后仍在。

**条目**：#36、#52–#58（#55/#56 原路线图漏列；#59 packages 非目标，见 §九.2）。**承接提案**：`coding-agent-extension-surface`。

### Phase 3 出口

| 判据 | 阈值 |
|------|------|
| 加权覆盖率 | **≥ 75%**（上限 77.9%：#36/52-58/65-70 共 14 条） |
| O1 计数 | ✅ 累计 ≥ 53（3 + 16 + 20 + 14） |
| 验收任务 | print/json 跑通；插件能阻断工具（objective §六.1） |
| 回归 | 插件 ABI 不变；既有 12 插件可加载（含 1.4 的 exposure 默认 `direct`） |

---

## 六、Phase 4 — 生态与 UX（3 周）

**开工前置**：**D4（安全默认：Agent 模式 + 危险工具审批）签批后才开工 4.3**（审计 S3）。

### 4.1 MCP 客户端（P3，5 天）

- stdio + Streamable HTTP；工具名 `mcp__<server>__<tool>`；工具走统一 tool 管道（审批/hook 生效）。
- server 级 timeout / enable / exposure（复用 1.4 的暴露度策略）。
- 配置：`~/.hydraforge/mcp.json`（**全局**）；**项目级 `.hydraforge/mcp.json` 在 4.4**，依赖项目信任（审计 S2）。
- out of scope：MCP server（ADR-0076 保持 Proposed）。

**验收**：接一个公开 MCP server（仅全局配置），拉取工具并完成一次调用。

**条目**：#42（全局部分）。**承接提案**：`coding-agent-mcp-client`。

### 4.2 模型元数据与路由（P3，4 天）

- 模型目录的 `contextWindow` / 价格**已在 2.0**；本节只做 thinking level（off..high，按模型裁剪）+ 按级别采样 + 路由。
- 虚拟模型路由（选择 vs 派发分离，state 落会话）；按物理模型记录实际窗口。
- 多模态：图片 / 文件 / 粘贴 / shell 输出进消息（#13，`content blocks` 形态）。

**验收**：切换 thinking level 影响 provider 参数；路由 state 落会话且换枝可见；图片输入进入消息。

**条目**：#13、#45、#46、#47、#48、#50（#49 缓存友好不采用、#51 已在 2.0，见 §九.2）。**承接提案**：`coding-agent-model-metadata`。

### 4.3 会话 UX 与信任/权限（P3，4 天）

- `/tree` `/fork` `/clone` 收尾；`session-tree-tui` 解除错误阻塞（依赖已 ship）。
- 审批接主路径：危险工具默认询问（Agent 模式）；`PathPolicy` / `ShellGuard` 生效；只读工具免批（#43 注解体系在 1.2）。
- 项目信任：`.hydraforge/` 资源需 trust；决策顺序 + 持久化（#60/#61）。
- **凭证最小化**（#64）：会话导出/分享前扫描敏感项并警告（导出 = 复制 JSONL 时提示）。
- `docs/security.md`：显式声明「进程隔离 ≠ 沙箱」「context files 不受 trust 门控」（#63）。

**验收**：越界写路径被拒；危险命令触发审批；拒绝信任后项目扩展不加载；导出含 `sk-` 形态串时给出警告。

**条目**：#60、#61、#63、#64（#64 原路线图无工作项）。**承接提案**：`coding-agent-session-ux-trust`。

### 4.4 项目级 MCP 配置（P3，1 天，依赖 4.3）

- 项目 `.hydraforge/mcp.json` 仅在项目被信任后加载；未信任时忽略并告警。
- **目的**：解除「4.1 依赖 4.3 项目信任」的排期倒置（审计 S2）。

**验收**：未信任项目的配置不生效；信任后重启生效；全局与项目配置合并规则可测。

**条目**：#42（项目级部分）。

### Phase 4 出口

| 判据 | 阈值 |
|------|------|
| 加权覆盖率 | **≥ 88%**（上限 91.4%：#13/42/45-48/50/60/61/63/64 共 11 条） |
| O1 计数 | **✅ 64 条 ≥ 60**（终态） |
| 验收任务 | objective §六.1 全程无人工介入，压缩 + 规则 + MCP 工具均可 |
| 反向指标 | 5 项差异能力各有回归测试 |

---

## 七、依赖图

```
0.7 测试门 ─→ 1.1 turn loop ─→ 1.2 tool protocol ─→ 1.3 usage/nested ─→ 1.4 exposure/search
0.1 ADR loop ─┘        │                                   │                    │
0.2 ADR tools ─────────┘                                   │                    │
                                                           ↓                    │
1.5 持久化统一 ────────────────────────────────────────→ 2.2 compaction v2     │
2.0 模型目录（contextWindow） ─────────────────────────→ 2.2                    │
2.1 请求组装 ──────────────────────────────────────────→ 2.2                    │
2.3 streaming ─→ 3.1 接口（D5 先签批） ─→ 4.3 UX/信任（D4 先签批） ─→ 4.4 项目级 MCP
1.2 ──────────→ 4.1 MCP（全局）
1.3 ──────────→ 4.2 模型/路由/多模态（窗口已前移 2.0）
3.2 扩展面（D3 先签批）
1.4 ──────────→ 4.1/4.2（工具暴露度与 MCP server exposure 共用）
```

关键路径：**0.7 → 1.1 → 1.2 → 2.0 → 2.2 → 3.1**。其他可并行（若有多人；单人则严格串行）。

---

## 八、风险与缓解

| # | 风险 | 影响 | 缓解 |
|---|------|------|------|
| R1 | D1 决策反转 ADR-0089，团队/文档冲突 | 架构反复 | Phase 0 先出 ADR，明确「harness 循环 ≠ reasoning loop」；不改 ADR-0089 正文，只新增 |
| R2 | 多 provider tool schema 差异（Anthropic/OpenAI/兼容端点） | 工具调用不可靠 | 先做 OpenAI-compatible canonical form + 2 个适配器；其余降级为文本解析 fallback |
| R3 | 范围蔓延成「完整 Pi」 | 永远做不完 | 70 条清单是唯一验收词典；审计补入的 9 条已登记，**新增需求必须替换已列条目**，不得净增 |
| R4 | 真实 LLM 测试慢/贵 | 反馈周期长 | mock + faux provider 为主；真实 LLM 只跑 objective §六.1 验收任务（每 Phase ≤ 3 次） |
| R5 | DSL 路径回归 | 既有能力丢失 | 每 Phase 保留 `lib/loop` 三循环测试；DSL 不作为默认路径但必须仍可用 |
| R6 | `SessionManager::compact()` 重写文件丢历史 | 数据丢失 | P2 改为追加 entry + 迁移测试（旧文件可读） |
| R7 | .so 扩展无法覆盖 in-process 语义 | 扩展面不达标 | 事件经 bus 跨插件；门控类 hook 走 `ToolCoordinator`；不承诺「可改 UI」 |
| R8 | 覆盖率两套指标混用（计数 vs 加权） | 终态不可判定 | §一 已固定：**O1 = ✅ 条数（≥60）**；**阶段门禁 = 加权 %**；每次出口同时更新 baseline §三.1 |
| R9 | 工具暴露度引入选择误差（deferred 索引质量差） | 模型激活率低、能力退化 | 索引必须含「何时用」一句话；1.4 验收含 55 工具场景；默认 `direct` 保证向后兼容 |
| R10 | 持久化统一涉及数据迁移 | 历史会话丢失 | 1.5 只做「JSONL 单写者 + 旧文件只读迁移」，不做双向同步；迁移测试先行 |

---

## 九、与既有提案的交接

| 既有提案 | 处置 |
|----------|------|
| `adr-0072-d1-stream-v2-true-streaming` | → `coding-agent-streaming-real`（标 SUPERSEDED，保留原文件） |
| `fix-stream-handle-utf8-chunk-boundary` | → 同上 |
| `fix-stream-handle-sink-lifecycle` | → 同上 |
| `fix-dsl-assert-jump-target`（新，P1） | Phase 0/1 并行；不阻塞 turn loop，但影响 DSL 守卫与静态展开方案 |
| `dsl-test-first-harness`（新，P0） | Phase 0.7 门禁：测试先于 D1/D2/assert 修复与 Phase 1 harness |
| `coding-agent-tool-discovery-tiering`（新，P1） | Phase 1.4；覆盖 #32（活动集）/ #33 / #40 |
| `session-tree-commands` | → Phase 4.3（保留原提案，解除 `session-tree-tui` 的错误阻塞） |
| `pdk-chat-demo-followups` D2（provider/switch 接线） | → Phase 4.2 |
| `adr-0072-d4-env-vars-redaction` | 已 CLOSED，不接管 |
| `h-d-m-transition-guard` / `wave-3-finetune-base-model` / `l2-*` / `self-evolution-9-stage-*` | **不接管**；与 coding agent 对齐正交，保持原状态 |
| 7 个 Phase 7 control-* | **不接管**；MCP client 在 4.1 重开（不从 GATED 提案复活） |

### 9.1 条目 → 提案映射（覆盖率唯一换算表）

| Phase | 条目 | 承接提案 | 出口目标 |
|-------|------|----------|----------|
| 1 | #1–#6 | `coding-agent-turn-loop` | ✅ |
| 1 | #38 | `coding-agent-turn-loop`（1.3） | ✅ |
| 2 | #18（2026-11-30 从 Phase 1 移入） | `coding-agent-compaction-v2`（2.2） | ✅ |
| 1 | #32（声明集）、#34、#35、#37、#39、#43 | `coding-agent-tool-protocol` | ✅ |
| 1 | #32（活动集）、#33、#40 | `coding-agent-tool-discovery-tiering` | ✅ |
| 2 | #7–#12、#16、#17、#62 | `coding-agent-context-assembly` | ✅ |
| 2 | #19–#25、#27、#28、#30 | `coding-agent-compaction-v2` | ✅ |
| 2 | #51 | `coding-agent-model-metadata`（2.0 切片） | ✅ |
| 3 | #36、#52–#58 | `coding-agent-extension-surface` | ✅ |
| 3 | #65–#70 | `coding-agent-interfaces` | ✅ |
| 4 | #13、#45–#48、#50 | `coding-agent-model-metadata` | ✅ |
| 4 | #42 | `coding-agent-mcp-client`（+ 4.4 项目级） | ✅ |
| 4 | #60、#61、#63、#64 | `coding-agent-session-ux-trust` | ✅ |

> 每个能力提案抬头已写 `**Baseline items**`；change 立项时在 proposal.md 的 AC 段补 `[#n]` 标签，使覆盖率可从 AC 机器计算（审计 Q1）。流程/测试类提案（`rddf-status-governance` / `dsl-test-first-harness` / `fix-dsl-assert-jump-target` / `dsl-generator-loop-hardening`）无 baseline 条目。

### 9.2 未采纳与已知限制（O1 例外清单的显式化）

| 条目 | 状态 | 理由 |
|------|------|------|
| #26 超长单条 user span 双摘要合并 | **不采用** | 单条消息超窗属输入侧问题：4.2 的多模态按「文件引用」而非内联进消息，2.1 限制单条注入大小；不复用压缩摘要路径（会破坏消息边界语义） |
| #49 缓存友好（previous / failed continuation） | **不采用** | provider 侧 prompt-cache 特性，不是协议面；跨模型切换后收益不稳定，且与「物理模型可替换」冲突 |
| #59 packages（npm/git/本地） | **非目标** | objective §七 非目标（与 Pi 自身「不做 npm」一致） |
| #29 摘要关闭 prompt-cache 写入 | ⚠ 不计 | 无 prompt-cache 机制；#49 不采纳后该约束无对象 |
| #31 压缩不删原始 entry | ⚠ 不计 | 树保留是既有事实；由 R6（追加 entry，不重写）保证，已并入 #23 |
| #41 脚本化调用层（codemode） | ⚠ 不计 | **DSL 图即等价物**（结构化、可预算、可审计）；`generate_subgraph` 元循环进一步强化该差异能力 |

**已知限制（不在 70 条内，但会被误认为能力）**

| 事实 | 处置 |
|------|------|
| DSL fork 分支串行（`topo_scheduler.cpp:397-398`） | **不修**：Phase 1 起 DSL 非默认路径；fork 并行只在 C++ `ForkJoinLoop`，在 `pdk/loop_agent/README.md` 写明 |
| 两套持久化（`ChatSession` JSON vs `SessionManager` JSONL） | 1.5 统一为 JSONL 单写者 |
| `--offline` 解析后零消费 | 3.1 **删除**（`--print` 保留并实现） |
| `SkillInterpreter` 无 seccomp/namespace | 4.3 文档声明「进程隔离 ≠ 沙箱」，不声称沙箱 |
| 顶层 `termination_mode` 被 parser 丢弃（`node_factory.cpp:36` 只读 `metadata`），规格 §5.6 与实现不一致 | `dsl-runtime-semantics-defects` 修（Phase 0.7 矩阵发现，known-defect `termination-mode-top-level`） |
| 多节点 fork 分支的中间节点不写入 `executed_` ⇒ `Unmet` 失败（`topo_scheduler.cpp:406-426`） | `dsl-runtime-semantics-defects` 修（known-defect `fork-branch-multi-node`）；现有分支都是单节点所以未暴露 |

---

## 十、进度表（每 Phase 结束更新）

| Phase | 状态 | 加权 | ✅ 累计 | 验收任务 | 备注 |
|-------|------|------|--------|----------|------|
| 0 | 🟡 部分完成 | 26.4% | 3 | 基线记录 | 0.3 收口 ✅；0.7 测试门 ✅；0.1/0.2 ADR **已签批**（❌ Not Implemented = 决策定案、实现待 Phase 1 的 change；审稿链 oracle+critic 3/2 轮） |
| 0.7 | ✅ 完成 | 26.4% | 3 | `dsl-test-first-harness` | 29 语义 + 9 元循环 + 冒烟 + 7 个 known-defect；矩阵见 `tests/AGENTS.md` |
| 1 | ✅ **出口 5/5 达成** | **40.7%**（目标 ≥39）✅ | **18**（目标 ≥18）✅ | objective §六.1 ✅ 已跑通 | 1.1–1.6 全部落地（含 #4/#5/#6/#37/#38 收尾）；真实 LLM 的 ctest case ×2 已于 2026-12-01 补齐（`must_realllm`，qwen 显式 override）；ADR-0090 的 C 裁决（`harness.*` **不**落 transcript）与 transcript 启用（D）已收口；逐条现状见 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` |
| 2 | ✅ **出口 4/4 达成**（2.0 ✅ / 2.1 全部 ✅ / 2.2 ✅ / 2.3 ✅） | **62.9%**（目标 ≥61）✅ | **39**（目标 ≥39）✅ | objective §六.1 ✅（压缩后仍完成：`scripts/acceptance/phase2-compaction.sh` 6/6，qwen-plus 实跑；规则文件生效：Phase 1 已验） | 2.0 最小模型目录 / 2.1 请求组装（含尾巴 #11/#12/#16/#17）/ **2.2 压缩 v2（ADR-0079 v1.3 ✅ Approved）** / 2.3 真实流式 全部 ship；回归 drop_ratio 0%（288/288 PASS） |
| 3 | 🟡 **进行中**（3.1 ✅ 全 ship / 3.2 待 D3） | **68.6%**（目标 ≥75） | **44**（目标 ≥53） | objective §六.1（print/json/rpc 跑通 ✅；插件阻断工具待 3.2） | 3.1 前半 ship：`--print` / `--mode json`（严格 JSONL + `message_update` delta-only）/ 有序关闭 / SDK `dispose()` / 删死 flag `--offline`（`openspec/changes/archive/2026-12-01-interfaces-json/`）；**3.1 后半 ship（2026-12-02）：`--mode rpc`（12 命令 + `id` 回显 + 带外/排队并发模型）** ⇒ #67 记 🟡（Pi 33 命令只落 12）/ #68 ✅；剩余 3.2 扩展事件面（D3 先签批） |
| 4 | ⚪ 未开始 | 91.4%（目标 ≥88） | **64 ≥ 60** | objective §六.1 | D4 先签批；4.4 在 4.3 之后 |

> **2026-12-01 覆盖口径修正**：Phase 2 行的加权值此前误记为 64.3%（45.0/70）。按
> ✅=1 / 🟡=0.5 / ⚠=0 复算，`39 + 10×0.5 = 44.0` ⇒ **62.9%**。出口判据（≥61% / O1 ≥39）
> 不受影响；Phase 3.1 前半 +4 条（#65/#66/#69/#70，其中三条由 🟡 转 ✅）⇒ `43 + 7×0.5 = 46.5`
> = **66.4%**。

---

## 十一、未来扩展点（不进 15 周主计划）

### `generate_subgraph` 元循环（LLM 自写工作流）

**已验证**（`docs/research/2026-11-27-generate-subgraph-loop-capability.md`，实验 A-I）：`generate_subgraph` 可以自繁殖——模型每轮写一张 `/dynamic/**` 图，图中再放一个 `generate_subgraph`，调度器重建后继续执行；实测 2 层（3 次 LLM 调用）成功。

**定位**：与 turn/run **正交**的能力——turn loop 是「模型选动作」，meta-loop 是「模型写程序」。适合任务分解搜索、递归分解、工作流综合；**不替代**日常编码的 turn/run。

**准入前提**（4 个缺陷，见 `.rddf/improvements/dsl-generator-loop-hardening.md`）：
- D1 重建后新根节点被追加到旧 ready queue 尾部，主图下游抢跑并硬终止（实验 A 失败）
- D2 动态图内硬 `end` 终止整个调度器（实验 D 失败）
- D3 预算超限是硬失败（实验 E 失败）
- D4 `max_llm_calls` 不统计生成调用

**已排除**（实验 G/I）：重复 clone 导致 in_degree 重复计数挂死——`dynamic_graphs_` 元素被 move 走，不会二次注册。
**已确认**（实验 H）：动态图内可承载 `fork → x,y → join`。

D1/D2 是现有 DSL 的缺陷，建议在 Phase 0/1 顺手修（1-2 天）；产品化（协议/事件/成本/测试）放在 15 周之后。

---

## 十二、本文档不是什么

- 不是 OpenSpec change：每个 Phase 下的工作流需各自立项（improvement → proposal → design → tasks）。
- 不是承诺：15 周是「单人、无外部阻塞」的估计；真实 LLM 调试、provider 变更、构建环境问题都会拉长。
- 不是替代 `docs/specs/architecture.md`：五层模型不变，本文只定义 L3.5 Harness 的职责边界。
