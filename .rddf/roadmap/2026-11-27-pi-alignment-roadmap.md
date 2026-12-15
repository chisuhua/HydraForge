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
| 4 | 12 | 77.9% | **80.9%** ✅ **已达成（2026-12-08）**（分母 **81**；#71 + 4.2 六条 + 4.3 四条 + **4.4** 全 ✅ ⇒ O1 **60** / 65.5/81） | **≥ 80% / O1 ≥ 60**（作者 2026-12-04 裁定；原 ≥88% 在分母 81 下**本 Phase 不可达**，已下调） |

- **初版 45% / 62% / 78% / 86% 作废**：那是按「每命中一条 +1」估的，与 baseline「🟡 记 0.5」不一致（审计 §三）。本表按 baseline 口径复算，条目级映射见 §九.1，可逐条核对。
> ✅ **阈值裁定（2026-12-04，作者已决）**：分母 71 → **81**（新增 K 组 #72–#81），
> 且 5 条「部分达成」由 ✅ 订正为 🟡 ⇒ 现状 **49 ✅ / 15 🟡 / 15 ❌ / 2 ⚠ = 56.5/81 = 69.8%，O1 49**。
> **Phase 4 出口阈值由 ≥88% 下调为 ≥80%（O1 ≥60 不变）**：本 Phase 的 11 条（#71 已完成）
> 全 ✅ ⇒ **80.9% / O1 60** ⇒ 恰好达线。
> **K 组 #72–#81 仍在覆盖率分母内（不隐藏缺口），但**不**计入 Phase 4 出口** ⇒ 作为
> 「Phase 4 之后的 UX 面」单列（§六 末段）。
>
> ✅ **pi 对齐核心层收官（2026-12-14）**：Phase 0–4 全部达成，**加权 66.5/81 = 82.1% ·
> O1 62**（≥60），出口门禁全绿。⇒ **本路线图不再以「补齐 K 组」为目标**。
> K 组按「是否依赖交互形态」分三层：**core 3**（#73 #74 #77，留本图 Phase 5 候选）·
> **两半 4**（#72 #75 #76 #78，引擎出 API + 下游出交互）· **product 3**（#79 #80 #81
> + #52 的 UI 面，**移交 AgentForge**）。逐条归属与理由见 §六「pi 对齐核心层收官」段，
> 判据见 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §四.1a B。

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

**开工前置**：**D5（接口优先级：先 JSON 后 RPC）签批后才开工 3.1** —— ✅ **D5 已于 2026-12-01 由作者批准**（记录见 `openspec/changes/archive/2026-12-01-interfaces-json/`）；**D3（扩展模型：.so + 事件，不引 TS）签批后才开工 3.2**（审计 S3）—— ✅ **D3 已于 2026-12-02 由作者批准并正式化**：`docs/adr/adr-0069-tool-coordinator-hooks.md` **§决策 8**（8.1 归属 = **宿主注入**，loader 只加载；8.2 **D3-A 终态 / D3-B 首片**；8.3 canonical ABI 纪律）。审稿留痕 `.rddf/reviews/adr-0069-d3.md`。

> **⚠️ 决策内容的实质变化（2026-12-02 取证后）**：D3 原表述「.so vs 进程内」在代码里早已成立，真正的缺口是**接通与归属** —— 取证发现五类扩展面里 **hook / agent 是死通路、command 无 ABI 符号**（loader 只 dlsym 5 个符号；`set_hook_registry` 零调用方）。⇒ 3.2 的范围因此**重排为三段**（见下）。

### 3.1 接口（P2，6 天）✅ **已 ship（前半 2026-12-01 + 后半 RPC 2026-12-02）**

> **后半（RPC，2026-12-02）**：`--mode rpc` —— stdin 逐行 JSON 请求 → stdout JSONL 响应/事件；
> **12 个命令**（`prompt`/`steer`/`follow_up`/`abort`/`get_state`/`get_messages`/`compact`/
> `set_model`/`get_tree`/`fork`/`clone`/`shutdown`）；`id` 原样回显（#68 ✅）；
> 事件行无 `id`（`type:"event"`）⇒ 消费方可判别。
> 守卫 `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_mode.cpp`（8 例 / **43** assertions，2026-12-02 实测）。
> ⚠️ **诚实边界**：Pi 的 RPC 是 **33 个命令**，本批只落地 **12 个** ⇒ **#67 记 🟡（部分）**。
> **2026-12-03 更新（3.1b 已实施）**：清单本体产出（33 条逐条 + **11 条显式 N/A 集**逐条理由，
> 见 `docs/research/2026-12-03-pi-rpc-command-inventory.md`）⇒ 本批再落 **11 条** ⇒
> 命令面 **22/33**。⚠️ **#67 是否升 ✅ 待作者 / roadmap 裁决**（余下 11 条已逐条说明为何不适用：
> 本仓无对应数据模型 / 机制 / 落点）—— **出口算式的前提因此变了**，见 §十 的裁决请求。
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

### 3.2 扩展事件面（P2，原估 6 天 → **修订为 3 段，合计 ≈8.5 人日**）

> **2026-12-02 重排依据**：D3 正式化后（ADR-0069 §决策 8）取证发现「扩展面」不是一个整块工作，
> 而是**一条死通路 + 一批缺失 ABI**。首段必须先做，否则 Phase 3 出口的
> 「插件能阻断一次危险工具调用」这条验收**物理上不可达**（hook 今天从不执行）。

#### 3.2a **D3-B：接通 hook 通路**（P0，≈2 人日）— **#36 的前置**（非 3.2b/3.2c 的前置）

**做什么**（**六件套**，缺一则 ADR-0069 §决策 7 条件 6 不可达。第 0 件由 metis 补 —— 最容易漏、且漏了会逼实施者走 ADR 明文否决的路）：

0. 🔴 **给 `PluginLoader` 加 hook registry 入参**：`load_all(IToolRegistry&)` /
   `load_so(path, IToolRegistry&, ...)` 今天**只收 `IToolRegistry&`**
   （`include/agenticdsl/plugin/plugin_loader.h:74/85-88`），而 `pdk_register_hooks` 需要
   **`IToolHookRegistry&`** 实参 ⇒ **必须扩参**（或加可选的 hook-registry setter），由宿主传进来。
   ⚠️ 漏这件的后果很具体：做完第 2 件会发现「符号查到了但没法调」，
   此时最省事的解法**恰好是 ADR-0069 §8.1 明文否决的「loader 自建 registry」**。
1. **canonical ABI 声明**补进**既有** contract 头 `include/agenticdsl/contract/itool_hook_registry.h`
   （⚠️ 该头**已存在**，缺的是其中的 `pdk_register_hooks` 声明 —— 当前该文件内零命中 ⇒ **不要新建头**）。
   插件 include 它，不再各自 `extern "C"` 自行声明（ADR-0069 §8.3）。
2. **loader 增查符号并调用**：`dlsym(handle, "pdk_register_hooks")`，实参来自第 0 件的宿主转发。
3. **`CoordinatorBackend` 新增 hook registry 透传入口**（其内部 `coordinator_` 当前外部不可达，
   `coordinator_backend.h:47`）—— ⚠️ **不做这件，chat 主路径就永远没 hook**（治理倒置）。
4. **宿主在装配点把**同一个 `IToolHookRegistry`**（不是 `IToolRegistry`）注入两处 `ToolCoordinator` 实例**
   （`main.cpp:679` 的 chat 后端 + `:705` 交 engine 的那个）+ 未注入时的启动期 WARN 自检
   （**两个触发条件**：① registry 未注入；② registry 已注入但 chat 路径无 `set_tool_backend` —— 后者
   是第二种静默治理倒置，只查 ① 发现不了）。
5. **新增 E2E**：经 PluginLoader 真实加载 `budget_agent` → 超限调用被 pre-hook Deny → 发 `tool.audit.denied`
   且 payload **可归因到 hook 名 + deny_reason**（ADR-0069 §5）。只断言「事件发了」= 假绿；
   只断言「工具未执行」也假绿 —— Deny 与 ToolNotRegistered 都会让调用计数不变，**必须比 `error_code`**。
   ⚠️ 既有 `tests/test_budget_agent_hooks.cpp:50-56` 是自备 registry/coordinator + 直接 dlopen 的
   **私有接线，不计入本条**。
6. **hook 寿命 × 插件卸载契约**（metis 补）：`IToolHookRegistry` 只有 register、**没有 unregister**，
   而 hook 是插件 `.so` 内的函数指针；demo 关闭序列是 `dispose() → dlclose`（`main.cpp:862-865`）
   ⇒ **dlclose 后 registry 里全是悬垂函数指针**。本段必须一并定（清空，或保证无在途调用）。
   ⚠️ 与 3.1b 未来的「卸载插件」RPC 命令直接相撞 —— 已在 `coding-agent-interfaces` 登记该交叉。

**验收**：ADR-0069 §决策 7 **条件 6** 三条腿全绿（loader 腿 / 宿主腿 / E2E 腿，判据见该 ADR）。
**条目**：**#36**（调用前 block/改参 + 结果可改，🟡→✅）。
**顺带（同批实施项，非决策）**：修 `manifest_validator.cpp:227-238` 提前 return 吞掉后续可选字段校验。

#### 3.2b **D3-A 余下：command 面 + 事件目录 + 组合语义**（P2，≈5 人日）

> **依赖澄清（2026-12-02 metis）**：本段**无 3.2a 硬依赖** —— 事件目录 / 组合语义 / 资源发现 /
> 自定义状态持久化都不消费 hook。排在 3.2a 之后只是因为**同文件冲突**
> （`src/common/tools/tool_coordinator.*` 与 `examples/pdk_chat_demo/main.cpp` 装配区）。

- 统一事件目录（session / turn / message / tool / model / compact / input）+ 五类语义标注（#53/#54）。
- `transform_context`（请求前修剪）、`session_before_compact` / `_fork` / `_switch` 门控事件（#53/#54）。
- 扩展组合语义文档（通知/变更/链式/门控/覆盖）+ 错误策略（门控类 fail-closed）（#54）。
- **command 面 ABI**：`pdk_register_commands(ICommandRegistry&)`（`ICommandRegistry` 已在 contract 层
  ⇒ 不撞 ADR-0021 §3.5；遵守 §8.1 归属规则）+ prompt 模板展开（`$1` / `$@` / `${1:-default}`，#58）。
- 资源发现路径可扩展（`skills/` / `prompts/` / `themes/`，全局 + 项目，#56）；
  扩展自定义状态持久化（append entry + 恢复，#55）。
- ⚠️ **agent 面不在本段擅自定签名**：`pdk_register_agent` 的规范签名归 **ADR-0053 §决策 3**
  （现与 `pdk/temporal_agent` 实际导出漂移，收敛方向二选一须在 D3-A 走 ADR-0053 修订流程）。

**验收**：订阅 5 类事件的插件可阻断/改写；模板命令带参数展开正确；自定义状态重启后仍在；
既有 12 插件加载不回归（ABI 兼容）。
**条目**：#52、#53、#54、#55、#56、#58。

#### 3.2c Skills 兼容（P2，≈1.5 人日）

- Agent Skills frontmatter（`name` / `description` / `allowed-tools` / `disable-model-invocation`），
  启动只注入 name/description/path，全文按需加载（#57）。
- **与已 ship 的 2.1 尾巴复用同一套目录约定**（`SystemPromptSections::skills` 段已填，
  `pdk/chat_session/src/request_assembly.cpp`）⇒ 本段只做 frontmatter 规范化 + 按需全文。

**条目**：#57。

**承接提案**：`coding-agent-extension-surface`（已按本三段重写 Status / What Changes / AC）。

### Phase 3 剩余工时汇总（2026-12-02 起，2026-12-03 更新；单项细节见各提案文件）

| 段 | 内容 | 提案 | 估时 |
|----|------|------|------|
| 3.2a | D3-B hook 通路接通（**六件套**，含 metis 补的第 0 件） | `coding-agent-extension-surface` | ✅ **2026-12-02 已 ship** |
| — | `chat-session-impl-dtor-race`（TSan 债；不在 Pi 条目内，但建议排在 V5 前） | `chat-session-impl-dtor-race` | ≈1.5 人日 |
| 3.2b | D3-A 余下：command 面 + 事件目录 + 组合语义 + 资源发现 + 自定义状态 + 模板 | `coding-agent-extension-surface` | ✅ **2026-12-03 已 ship**（#58 / #56 / #53 / #54 / #55 / #52） |
| 3.2c | Agent Skills frontmatter（含**技能作用域** ⇒ 未列工具对模型不可见） | `coding-agent-extension-surface` | ✅ **2026-12-03 已 ship**（#57） |
| 3.1b | 补齐 #67 的 RPC 命令面（**O1 计分必备**） | `coding-agent-interfaces` | ✅ **2026-12-03 实施**：清单本体（33 条 + 11 条显式 N/A）⇒ 本批落 **11 条** ⇒ 命令面 **22/33**；change `2026-12-03-interfaces-rpc-commands` 已归档；守卫 10 例 / 91 断言 ⇒ core 301/301 + examples 40/40 |
| — | ADR-0091 V8 → V7 → free_text 路径 → V5 → 断言改造 | `coding-agent-tool-protocol` | ≈6 人日 ⚠️ V8 的 1 人日假设「装配入口已存在一半」；V7 的 free_text 搬迁（从 plugin 抽到 harness）1 人日偏乐观 |
| **合计** | | | **≈18.5 人日** |

### Phase 3 出口

> ✅ **2026-12-03 作者确认：Phase 3 出口达成**（加权 79.3% ≥ 75% ✓；O1 **53** ≥ 53 ✓；
> ⚠️ **2026-12-04 口径变更后**：加权 **78.9%**（56.0/71，新增 #71）≥ 75% ✓、O1 **53** 不变 ⇒ **判定不变**；
> 验收任务 print/json/rpc 跑通 ✓ + 「插件能阻断一次危险工具调用」✓（objective §6.2 P2）；
> 回归：插件 ABI 不变 + 既有 12 个 `.so` 可加载 ✓）。逐条状态见 as-built **§三.2**，缺口归属见 **§四.1**。
> ⚠️ 口径：O1 = 53 **依赖 gap 复审的两处记账修正**（#31 ⚠→✅、#50 ❌→🟡，均为**历史漏记**而非新增能力）
> ⇒ 见 `docs/research/2026-12-03-pi-gap-reaudit.md`。
> **下一阶段**：Phase 4（生态与 UX）；⚠️ **4.3 的前置**仍是「D4（安全默认：Agent 模式 + 危险工具审批）签批」。

| 判据 | 阈值 |
|------|------|
| 加权覆盖率 | **≥ 75%**（上限 77.9%：#36/52-58/65-70 共 14 条） |
| O1 计数 | ✅ 累计 ≥ 53（3 + 16 + 20 + 14） |
| 验收任务 | print/json/**rpc** 跑通；**插件能阻断一次危险工具调用**（**objective §6.2 P2 门禁** —— 2026-12-03 已升为正式门禁） |
| 回归 | 插件 ABI 不变；既有 12 插件可加载（含 1.4 的 exposure 默认 `direct`） |

> **出口硬前置（2026-12-02 加，同日经 metis 校正论证强度）**：**#36 的本体就是 hook 面**
> （调用前 block/改参 + 结果可改）⇒ **不做 3.2a，#36 不可能转 ✅** —— 这是它排第一的**硬理由**。
> ⚠️ 但「插件能阻断一次危险工具调用」这条**验收判据**此前标注来源为「（objective §六.1）」——
> **该引用落空**（已核实）：objective §六.1 的 6 条判据里**没有**这一条，§6.2 的 P2 门禁也只要求
> 「`--print` 与 `--mode json` 能跑同一任务并产出等价结果」。
> - **2026-12-03 收口（作者裁决 + architect 执行）**：该判据**已写入 objective §6.2 的 P2 行**
>   （正式门禁）⇒ **权威判据 = objective §6.2 P2**，roadmap 本段只做**指向 + 口径细化**，
>   **不再自持一套**（避免同一判据两处活体定义）。
> - **口径细化**（roadmap 侧，供执行时对齐）：
>   - **两条通路均须有 E2E 证据**（objective §6.2 增补段）：① hook Deny 路径
>     （`tests/test_hook_wiring_e2e.cpp`：Deny ⇒ 工具**未执行** + `tool.audit.denied` 可归因到 hook 名与理由）
>     ② 扩展门控拒绝（`tests/test_pdk_chat_session_extension_events.cpp`：`tool.before_call` 拒绝 ⇒
>     工具**未执行** + 回填一条拒绝结果）。
>   - **「危险」所指**：本批用 **budget 超限** 作可复现代理（`budget_agent` 的 FailClosed pre-hook 已存在），
>     **不是**「越界写 / 危险命令」（那属 4.3 的 PathPolicy / ShellGuard 面）——两者语义类不同，
>     budget-deny 过了不等于越界写也过了。
>   - **验收形式**：ctest E2E（经 PluginLoader 真实加载 + 宿主注入 + Deny + `tool.audit.denied`
>     且 payload 可归因到 hook 名）；**不新增** acceptance 脚本。
>   - **门禁不要求「插件一定拒绝」**：要求的是「**能**拒绝」（通路存在且生效）。
> ⇒ 3.2 的顺序结论不变（#36 硬依赖）；「待办（architect）」**已闭合**（objective §6.2 已改）。
> ⚠️ 另据 metis：**3.2b / 3.2c 并不硬依赖 3.2a**（事件目录、组合语义、资源发现都不消费 hook）——
> 把它们排在 3.2a 之后是**文件冲突规避**（同改 `tool_coordinator.*` / `main.cpp` 装配区），属排期约束而非语义依赖。
>
> **起点已更新**：3.1 全 ship 后覆盖率 **69.3%（48.5/70）/ O1 44**（2026-12-02，见 as-built §三）；
> **3.2a 后（当前，2026-12-03）= 70.0%（49.0/70）/ O1 45**。
>
> **出口可达性核算（2026-12-03 逐条复算，替代 2026-12-02 版）**：
> Phase 3 的 3.2a / 3.2b / 3.2c **已全部 ship**（2026-12-03）⇒ 剩余只 **#67**（🟡）。
>
> | 情形 | 加权 | 覆盖率 | **O1** |
> |------|------|--------|--------|
> | 3.2a 后（2026-12-03 早段） | 49.0 | 70.0% | 45 |
> | 3.2b 的 #58/#56 后 | 50.5 | 72.1% | 47 |
> | 3.2 全 ship（#52–#58 全 ✅） | 54.0 | 77.1% | 52 |
> | **2026-12-03 gap 复审后（#31 ⚠→✅、#50 ❌→🟡）** | 55.5 | 79.3% | **53** ✅ |
> | **2026-12-04 口径变更（新增 #71 ⇒ 分母 71）** | **56.0** | **78.9%** | **53** ✅ |
> | **2026-12-04 晚：Phase 4.3 子项 tree UX（#71 🟡→✅）** | **56.5** | **79.6%** | **54** |
> | **2026-12-04 二次口径变更（+K 组 #72–#81；5 条 ✅→🟡）** | **56.5** | **69.8%** | **49** |
> | （参考）若 #67 改记 ✅ | 56.5 | 80.6% | 55 |
>
> ✅ **2026-12-03 gap 复审 ⇒ Phase 3 出口达成（O1 53 ≥ 53；加权 79.3% ≥ 75%）**：
> 复审（`docs/research/2026-12-03-pi-gap-reaudit.md`）逐条核对 70 条，发现**两处记账偏差**：
> **#31**（压缩不删除原始 entry）基线理由「需核实是否丢历史」已核实关闭（重写式 `compact()` 退役 ⇒
> 原始 entry 永不改写）⇒ ⚠→✅；**#50**（路由状态持久化）`model_change` entry 已持久化
> provider+model 到会话分支 ⇒ ❌→🟡。**两项都是「已落地但没记进 ✅」**，不是新增实现。
> ⇒ 出口**不再依赖 #67**（#67 仍按作者 2026-12-03 裁定记 🟡，不变）。
>
> ⚠️ **2026-12-03 算术订正**：本表 2026-12-02 版的加权与拆分**系统性偏低 0.5**，根因与订正明细见
> as-built §三 的「2026-12-03 算术订正」段（#18 在 2.2 行被重复计入；2.1 尾巴行把 #11/#16 当成 🟡）。
> ⇒ **O1 门（≥53）的结论不变**：3.2 全做完 ⇒ O1 52（差 1）；#67 记 ✅ ⇒ O1 53 ⇒ 出口达成。
> ⇒ 加权阈值（≥75%）**两种口径都过**（订正后 77.1% / 77.9%）。
>
> ⚠️ **关键结论（2026-12-03 更新，并已被同日 gap 复审取代）**：O1 门（≥53）曾只剩 #67 一个变量
> （当时 O1 = 52）。**gap 复审后（#31 ⚠→✅、#50 ❌→🟡）O1 = 53 ⇒ 出口达成**，
> **#67 的口径不再是出口的阻塞项**（作者裁定「记 🟡」依然有效，只是**不再影响出口结论**）。
>
> **2026-12-03 裁决请求（前提已变，O1 算式待定）**：3.1b 的事实是「命令面 **22/33** + **11 条显式 N/A**
> （逐条理由）」，而不是「33 条全做」⇒ 上表的「#67 补齐 ⇒ +1」**是否仍然成立，取决于
> 「11 条 N/A 算不算已覆盖」这一评分口径**。本仓**不自行改写 baseline 评分** ⇒ 请作者裁决：
> (a) #67 记 ✅（N/A 视为已覆盖，O1 = 53，出口达成）；或
> (b) #67 记 🟡（部分覆盖，O1 = 52 ⇒ 出口仍差 1 条 ⇒ 需另找一条 ✅ 或调整阈值）。
>
> **✅ 裁决结果（2026-12-03，作者）：选 (b) —— #67 记 🟡（只认 22/33 实做，11 条 N/A 不计覆盖）。**
> ⇒ **O1 = 52**，加权 **54.0/70 = 77.1%**（加权门 ≥75% **达成**）。
> ⇒ ~~**Phase 3 出口 O1 门（≥53）未达成，差 1 条**~~；3.2a / 3.2b / 3.2c 本身的 7 条已全部 ✅。
> 后续两条路（待作者排期）：① 从 Phase 4 取 1 条转 ✅（现实候选 `#47` / `#48` 虚拟模型路由）
> ⇒ 属**范围扩展**；② 调整出口阈值 ⇒ 改 roadmap 出口门禁 ⇒ **需 architect**。
>
> **✅ 同日 gap 复审后的修正（2026-12-03，见上）**：#31 ⚠→✅、#50 ❌→🟡 ⇒ **O1 = 53**、
> 加权 **55.5/70 = 79.3%** ⇒ **Phase 3 出口两个门禁均达成**
> （⚠️ **2026-12-04 口径变更**：新增 #71 ⇒ 分母 71 ⇒ 加权 **56.0/71 = 78.9%**、**O1 53 不变** ⇒
> **两个门禁判定不变**（78.9% ≥ 75% ✓；53 ≥ 53 ✓））；上面的「差 1 条 / 两条后续路径」
> **已被复审结论取代**（#67 的裁决本身不变，只是**不再决定出口**）。
> （与 §一 的规划态上限 77.9% / O1 53 基本吻合，差异来自 #67 现记 🟡 而非 ❌；
> §一 的总表是规划态估算，**不在此改写**。）
>
> **指针更正（metis 发现原文自相矛盾）**：本文件此前写「累计口径唯一数据源是 baseline §三.1」，
> 但 baseline §三.1 的实测表**停在 47.9%** 且该节自述「当前态以 as-built 为准」⇒ **指针成环**。
> 实修：**当前覆盖率与 O1 的唯一权威 = `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §三**；
> baseline §三.1 只作**阶段换算表与条目映射**的历史基准（其 §A–§I 逐条状态是 2026-11-27 冻结快照，不改）。

---

## 六、Phase 4 — 生态与 UX（3 周）

**开工前置**：**D4（安全默认：Agent 模式 + 危险工具审批）签批后才开工 4.3**（审计 S3）。
**当前状态（2026-12-04）**：**Phase 3 出口已达成**（加权 **78.9%**（2026-12-04 口径变更后）· O1 53 · 作者已确认，见
`docs/architecture/2026-12-04-pi-alignment-phase3-closure.md`）⇒ **Phase 4 可开工**（4.1 / 4.2 无前置；
4.3 仍需 D4 签批；4.4 依赖 4.3）。
**进展（2026-12-04 晚）**：**4.3 的 tree UX 子项（#71）已 ship**；同日晚**二次口径变更**
（穷举式复核后补 K 组 #72–#81 + 5 条 ✅→🟡 订正）⇒ 现状实测 **加权 56.5/81 = 69.8% / O1 49**
（as-built §三，唯一权威）；**4.3 主体**（信任 / 审批 / 声明）**仍等 D4 签批**，4.1 / 4.2 的 change 文档已就绪但未实施。
**进展（2026-12-05）**：**4.2 模型元数据与路由已落地**（#13 #45 #46 #47 #48 #50 六条 → ✅）
⇒ 现状实测 **加权 61.0/81 = 75.3% / O1 55**（as-built §三，唯一权威）；
Phase 4 剩 **5 条**（4.1 的 #42 + 4.3 的 #60 #61 #63 #64）。
**进展（2026-12-05，4.1 MCP 客户端落地）**：**#42 ❌→🟡**（不是 ✅）
⇒ 现状实测 **加权 61.5/81 = 75.9% / O1 55（不变）**。
⚠️ **为什么只记 🟡**：4.1 交付的是**全局配置那一段**（`~/.hydraforge/mcp.json` + 两种 transport +
`tools/list` 拉取 + `mcp__<server>__<tool>` 命名 + 进宿主 `IToolRegistry`）；
#42 的**项目级** `.hydraforge/mcp.json` 属 **4.4**，而 4.4 依赖 4.3 的项目信任 ⇒ 被 D4 门禁挡住
⇒ 本批**不可能合法 ✅**（记 ✅ 会把 O1 与加权各虚增一档）。
⇒ Phase 4 剩 **4 条待做**（4.3 的 #60 #61 #64 等 D4 签批 + #42 的 4.4 项目级部分）
+ **1 条是文档句**：#63 只差「扩展同进程同权限」那一句 ⇒ 属文档项，**不要**与前三条写成同质阻塞。
**进展（2026-12-07）**：**4.3 会话 UX 与信任/权限已落地并归档**（`2026-12-07-phase4-session-ux-trust`）
—— **#63 单独翻 ✅**（三句声明已在 `docs/security.md`，作者裁定**不在根 README 重复**）、
**#60 / #61 / #64 ❌→✅**（`src/common/trust/`：项目信任门控 + 决策顺序与持久化；
`credential_scan` **只扫已存在的落盘面、不新造导出面**）⇒ 现状实测
**加权 65.0/81 = 80.2% / O1 59**（as-built §三，唯一权威）。
⇒ **加权门（≥80%）已过线，O1 门（≥60）差 1** —— 只差 **#42 的项目级部分（4.4）**：
4.4 落地 ⇒ **80.9% / O1 60** ⇒ 两门同时达线。
⚠️ **4.3 带来三个行为变更（不是回归）**：未信任项目的 `.hydraforge/{skills,prompts}` 与
`<root>/plugins/*.so` 默认**不加载**；headless（无 TTY）下需审批的工具**立即拒绝**（不再挂 300s）；
`--yolo` **只**跳过 `force_approval_always == false` 的工具（危险度底线与 MCP 仍要批）。
**进展（2026-12-08）**：**4.4 项目级 MCP 配置已落地并归档**（`2026-12-08-phase4-mcp-project-config`）
—— **#42 🟡→✅**（4.1 的**全局**段 + 4.4 的**项目级**段）⇒ 现状实测
**加权 65.5/81 = 80.9% / O1 60**（as-built §三，唯一权威）。
⇒ **Phase 4 出口两门同时达线**（加权 **≥80%** / O1 **≥60**）。
项目级 = `<项目根>/.hydraforge/mcp.json`，**仅在项目被信任时加载**（复用 4.3 的**同一次**决策，
不二次询问）；合并 = **同名项目级整条覆盖** + 异名并集 + 被取代的名字**点名打印**；
项目级里的相对 `command` / `cwd` 按**项目根**解析（全局语义逐字节不变）。
⚠️ **4.4 带来的行为变更**（不是回归）：① 未信任项目的项目级 MCP 配置**不加载也不解析**（响亮告警）；
② **信任一个项目 = 允许它定义以宿主权限运行的 MCP server**（stdio = spawn 任意程序）；
③ 项目级配置**在仓库内** ⇒ 别把 `headers` / `env` 的凭证写进去（会随 clone 分发）。

### Phase 4 的 12 条工作面（2026-12-04 口径变更后：+ #71 会话树 UX；**#71 已关闭，剩 11 条**）

| 条目 | 现状 | 缺什么 | 归属小节 | 承接提案 |
|------|------|--------|----------|----------|
| **#13** 多模态 | **✅（2026-12-05）** | 已落地：`ContentBlock` + `ChatMessage::content_blocks` + 4.5 MiB 解码字节上限（`src/common/llm/multimodal.h`）+ cloud `content: [...]` + 本地 adapter 可读拒绝；守卫 `tests/test_multimodal_input.cpp`（5 例）。**边界**：不缩放 / 不校验像素 | 4.2 | `coding-agent-model-metadata` |
| **#42** MCP | **✅（2026-12-05 全局 + 2026-12-08 项目级）** | **已落地**：`src/common/mcp/` —— stdio（posix_spawn + **换行分帧**）与 Streamable HTTP（单端点逐条 POST + SSE/单 JSON/数组三形态 + `Mcp-Session-Id` 回带 + 404 重握手一次）；`initialize`→版本协商（只认 `2025-11-25`）→`notifications/initialized`→`tools/list`（跟完游标 + 游标去重 + 页数上限）；`mcp__<server>__<tool>` 命名（清洗 + FNV-1a 稳定 hash，纯函数）；元数据填齐（inputSchema / 4 注解**只收紧** / `exposure=kModelOnly` / timeout）⇒ 进**宿主** `IToolRegistry`，声明集·schema 校验·审批·审计·截断同权治理；全局 `~/.hydraforge/mcp.json`；启动期并发拉取 + 全局预算。守卫 8 binary / 122 cases / 703 断言 + 72 次负向探针 + TSan 0 warning。**缺**：项目级配置（4.4，依赖 #60/#61 信任）。**显式不做**：resources/prompts/sampling/elicitation/roots、legacy SSE、GET 监听/DELETE 终止、可信 server 标记 | 4.1 ✅（全局）/ **4.4 待做**（项目级） | `coding-agent-mcp-client`（🟡 PARTIAL） |
| **#45** 思考级别 | **✅（2026-12-05）** | 已落地：`ThinkingLevel` 四档 + 目录声明 + `thinking_request_fields` 四态 + 裁剪 fail-fast 两态；守卫 `test_model_catalog` + `test_model_thinking_level` | 4.2 | `coding-agent-model-metadata` |
| **#46** 按级别采样 | **✅（2026-12-05）** | 已落地：`sampling_by_level` + 四档单点解析（请求 > 级别 > legacy 逐字 > 模型默认[惰性]）+ 覆盖 WARN | 4.2 | 同上 |
| **#47** 虚拟模型路由 | **✅（2026-12-05）** | 已落地：`RoutingProvider` + `ProviderWrapper` 两段式 + `engine.set_provider_wrapper`（两处装配点）+ demo 经 `model_router/*` **工具**接线 ⇒ 虚拟模型可选；守卫 `test_model_virtual_routing`（20 例）+ `test_tool_model_router`（3 例）。**遗留**：L1→L3 依赖漂移（需 architect） | 4.2 | 同上 |
| **#48** 选择/派发分离记录 | **✅（2026-12-05）** | 已落地：五跳（`GenerationResult` → `TurnResponse` → `HarnessRunResult` → assistant `model`（含折叠路径）→ `ChatResult`）+ usage entry `physical_model` + `model.response` additive；压缩阈值按物理模型；守卫 `test_model_physical_observability`（6 例） | 4.2 | 同上 |
| **#50** 路由状态持久化 | **✅（2026-12-05）** | 已落地：`model_change`（provider+model）+ usage entry `meta.routing{virtual_model, reason, state}` ⇒ 路由结果进**分支链** append-only entry | 4.2 | 同上 |
| **#60** 项目信任门控 | **✅（2026-12-07）** | **已落地**：`src/common/trust/`（`find_project_root` + `resolve_project_trust`）；未信任 ⇒ `.hydraforge/{skills,prompts}` 与 `<root>/plugins/*.so` **不加载**（自动发现 + 显式 `plugins[]` 两条路径都接）。守卫 `tests/test_project_trust.cpp` | 4.3 ✅ | `coding-agent-session-ux-trust` |
| **#61** 信任决策顺序 + 持久化 | **✅（2026-12-07）** | **已落地**：顺序 = `--trust` → `~/.hydraforge/trust.json` → 交互询问（**无 TTY ⇒ 立即拒绝**，不挂起）；落盘含 `at`（读侧忽略 ⇒ 旧文件仍可读）；非法 `--trust` 值 exit 1 | 4.3 ✅ | 同上 |
| **#63** 「无内置沙箱」声明 | **✅（2026-12-07）** | **三句全齐**：`docs/security.md:11` 无内置沙箱 / `:30` 扩展同进程同权限 / `:62` 想要真正的隔离（当前不提供 + 子进程化 or 容器/VM，ADR-0075）。**裁定：不在根 README 重复**（一处真源）。⚠️ 历史理由「README 无此声明」是**规范位认错**（`docs/security.md` 才是声明真源）| 4.3 | 同上 |
| **#64** 凭证最小化 | **✅（2026-12-07）** | **已落地（落点选 (a)）**：只扫**已存在的落盘面**（会话 JSONL 写入 + `export_branch_from`），**不新造导出面**；`src/common/utils/credential_scan.{h,cpp}` **只告警不改 payload**（落盘内容逐字节不变），同类只报一次、不回显凭证本体。守卫 `tests/test_credential_scan.cpp` + `tests/test_session_manager_credential_warning.cpp` | 4.3 ✅ | 同上 |
| **#71** 会话树 UX | **✅（2026-12-04 关闭）** | 已落地：`/tree <id>` 真切枝（接 `switch_branch_with_summary()`）· `/tree <user msg>` 回填 + 下一轮首条 user 消息前 fork · `/fork` = **派生新会话**（Pi 语义）· `/branch` = 会话内开分支（旧语义改名保留）· `/clone` = **只拷 active branch**。**残余**：交互式**选择器** 与 CLI `--fork` ⇒ `session-tree-tui`（Wave 2） | 4.3 子项 | `openspec/changes/archive/2026-12-04-phase4-session-tree-ux/` |

⇒ **Phase 4 出口已达成（2026-12-08）**：#71 / 4.2 六条 / 4.3 的 #60 #61 #63 #64 / **4.4 的 #42** 全部 ✅
⇒ **O1 60 / 加权 65.5/81 = 80.9%**（两门：≥80% 与 O1 ≥60 同时达线；出口算式与 4.1 落地前一致：
#42 从 ❌ 挪到 🟡 只是把 +1 拆成「+0.5 已得 + 0.5 待 4.4」，终点没变）。
（✅ **阈值已下调为 ≥80% / O1 ≥60**（作者 2026-12-04）⇒ 恰好达线；K 组不计入本 Phase 出口）。⚠️ 全库天花板 **76/81 = 93.8%**
（另 2 条：#29 无 prompt cache 机制 ⇒ 约束无对象；#41 范式差异；#26/#49/#59 明确不采用）。

### Phase 4 之后的 UX 面（K 组 #72–#81）

> 来源：`docs/research/2026-12-04-pi-capability-resweep.md`（作者 2026-12-04 裁定补入 baseline）。
> 这 10 条是「**命令 / CLI / 配置 / 交互**」面 —— 此前**完全没有条目承载**（`#71` 只是其中一条）。

| # | 面 | 现状 | 与已排期工作的关系 | **层归属（2026-12-14）** |
|---|----|------|-------------------|------------------------|
| **#72** | 斜杠命令（Pi 26 / HF 8，缺 21） | 🟡 | `/trust` 依赖 **D4**；`/mcp` 依赖 4.1；其余独立 | **两半** —— 注册/执行在 core；补全/呈现在下游 |
| **#73** | CLI 参数（模型/思考/会话目录/资源开关/导出/`@path`） | 🟡 | `--model/--thinking` 依赖 **4.2**；`--fork` 与 #71 残余同源 | **core** |
| **#74** | 会话管理命令（`/new` `/resume` `/name` `/session` `/import` `/delete`） | 🟡 | 独立（RPC 已有 3 条，缺命令形态 + import/delete） | **core** |
| **#75** | 导出/分享/复制 | ❌ | 独立；**`#64`（凭证最小化）的前置** | **两半** —— 序列化 API 在 core |
| **#76** | 用户 `!` bash | ❌ | 独立（需 `BashExecutionMessage` entry 类型） | **两半** —— entry 类型在 core |
| **#77** | agent 级重试/退避 | ❌ | 独立（provider 层已有） | **core** |
| **#78** | 设置面（75 键 + `/settings` + 作用域） | 🟡 | 部分键依赖 4.2（thinking）/ 4.1（mcp） | **两半** —— 配置模型在 core |
| **#79** | 键位面 | ❌ | 依赖交互面改造（当前是行编辑，无组件模型） | **product（下游）** |
| **#80** | 主题与终端显示 | ❌ | 同上 | **product（下游）** |
| **#81** | 扩展 UI / RPC 扩展 UI | ❌ | 依赖交互面改造；`#52` 的 UI 面就是这条 | **product（下游）** |

✅ **裁定（2026-12-04）**：本组**留在覆盖率分母内**（缺口不被隐藏），但**不计入 Phase 4 出口**；
Phase 4 出口阈值相应由 ≥88% 下调为 **≥80% / O1 ≥60**（见 §一）。

---

#### ✅ **pi 对齐核心层收官（2026-12-14）**

**结论**：Phase 0–4 全部达成且出口门禁全绿 —— **加权 66.5/81 = 82.1%**、**O1 62 ≥ 60**。
**pi 对齐的「核心层」到此为止，本路线图不再以「补齐 K 组」为目标。**

**为什么收官而不是继续补**：K 组 10 条按「是否依赖具体交互形态」分层后是
**3 core / 4 两半 / 3 product**（逐条见上表最后一列；判据与逐条理由见
`docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §四.1a B）。
其中 **product 3 条 + #52 的 UI 面 = 5 条只有具备交互层的下游能做** ——
本仓是引擎仓，不做 TUI ⇒ 继续挂在本路线图里会让「引擎还欠 14 条」与
「下游从零开始」两个判断同时为真、互相拖住。

**移交与保留**：

| 归属 | 条目 | 承接方 |
|------|------|--------|
| **移交下游产品路线图** | #79 键位面 · #80 主题/终端 · #81 扩展 UI（+ #52 的 UI 面） | **AgentForge**（TUI 产品仓，另立提案）—— **2026-12-15 已裁决「当前不立项」+ 触发条件**（见 AgentForge ADR-AF-001 附段） |
| **引擎侧仍开放**（不进 pi 核心欠账） | #73 CLI 参数 · #74 会话管理命令 · #77 agent 级重试 · #53 事件面补齐 | 本路线图的 **Phase 5 候选**（按需排期，无门禁）—— **2026-12-15 已裁决「当前不立项」+ 触发条件**（见下小节） |
| **需两半协同** | #72 · #75 · #76 · #78 | 引擎出 API + AgentForge 出交互；先做引擎侧 API —— **2026-12-15 已裁决「当前不立项」+ 触发条件**（见下小节） |
| **明确不做** | #26 #49 #59（不采用）· #29 #41（不计分）· #33（与 #41 同源） | —— |

**对出口口径的影响**：无。Phase 0–4 的出口结论不受本裁定影响（已达成）；
K 组从来不计入 Phase 4 出口（2026-12-04 裁定），本裁定只是把**归属**写实。

**不要再做的一件事**：不要把 K 组 product 条目重新拆成引擎待办去「凑覆盖」——
那样会得到一套没有消费者的 UI API（本仓无组件模型，`ctx.ui` 之类零命中就是这个原因）。

#### ✅ **K 组剩余 8 条写死为「当前不立项」（2026-12-15，作者裁决）**

> **触发面**（与 product 3 条同源但**落点不同**）：
> product 3 条的落点是**下游交互面**（AgentForge）；这 8 条的落点是**本仓引擎面**。
> ⇒ **两侧触发条件同时满足才整体启动**，届时**合并成一个提案**（不是 8 个）。

| 组 | 条目 | 当前不立项的理由 | 触发条件（满足即启动） |
|---|---|---|---|
| **两半** | #72 斜杠命令 · #75 导出/分享/复制 · #76 用户 `!` bash · #78 设置面 | 引擎侧的 API **只有交互层宿主才有消费者**；而唯一的产品侧承接方 AgentForge 已裁决「定位 = 工程验证 ⇒ 不做 TUI」⇒ **产品半无消费者 ⇒ 引擎侧 API 现在做出来同样是「没有消费者的 UI API」**（正是上面「不要再做的一件事」禁止的形态） | ① AgentForge 定位由「工程验证」升级为「正式产品」**且**其提出该面的具体需求；② 或出现**另一个带交互层的 SDK 消费方**并提出需求 ⇒ 届时**合并成一个提案**（引擎侧 API），不是 4 个 |
| **core** | #73 CLI 参数 · #74 会话管理命令 · #77 agent 级重试 | 本仓是引擎仓，这三条**纯属引擎能力**（无交互依赖）⇒ 不构成「不该做」的技术理由；但它们**既无提案承载、也无门禁**（实测：112 份提案里 `Baseline items` 无一命中 #72–#78）⇒ 若不显式写死，就永久停在「静默挂账」状态 | ① 任一 SDK 消费方提出该面的具体需求；② 或 pi 对齐进入 **Phase 5 并正式排期** ⇒ 届时按 §六「Phase 4 之后的 UX 面」立项，**一条一个提案**（core 面彼此独立） |
| **事件面** | #53 完整生命周期事件面（`session_before_tree` / `session_compact(_failed)` / `session_info_changed` / `user_bash` 等） | 同上：事件面是**宿主交互层的消费面**（本仓 `IInteractionBus` 只提供投递，订阅方在下游）；且本仓**自己的** demo 只消费 5 个 `harness.*` 主题 ⇒ 补齐其余主题在本仓**无观测者** | 同 core 组；⚠️ 与 `coding-agent-extension-surface` 的残余（`session.before_fork` / `session.before_switch` 两个**门控点**）**同族但不同项** ⇒ 一并写死 |

**为什么本轮才写死（不是拍脑袋）**：这 8 条的归属在 **2026-12-14** 已写死（as-built §四.1a B 的
层归属列 + 本图 §六末段的移交表），但**归属 ≠ 立项与否** ⇒ 此前它们处于
「有归属、无提案、无门禁」的**第三态**（既不是「在排期」，也不是「已写死不立项」）。
⇒ 本裁决只把第三态收敛成第二态（**显式写死 + 触发条件**），**不改任何条目的状态**：
#72 🟡 · #73 🟡 · #74 🟡 · #75 ❌ · #76 ❌ · #77 🟡 · #78 🟡 · #53 🟡 —— 分母仍 **81**、
加权仍 **66.5/81 = 82.1%**、O1 仍 **62**（K 组本就不计入 Phase 4 出口）。
⚠️ **对下游的硬约束**：这 8 条**不是**「已交付」，**不得**在任何覆盖率口径里记为 ✅。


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

> **✅ 已落地（2026-12-05，change `2026-12-04-phase4-model-metadata-routing`）**：六条全部转 ✅。
> 验收口径对照：**thinking level 影响 provider 参数** ✅（`test_model_thinking_level` 7 例 / 51 断言，
> 含 Recording Provider 断言请求体）；**路由 state 落会话** ✅（usage entry `meta.routing`；
> 「换枝可见」由 entry 属于分支链保证，**未**单独构造换枝场景断言）；**图片输入进入消息** ✅
> （`test_multimodal_input` 5 例 / 27 断言）。**遗留**：L1→L3 依赖漂移（`routing_provider.h` include
> `agenticdsl/pdk/model_router.h`，需 architect 裁定下沉 contract）；策略等值排序 tie-break；
> 图片不缩放/不校验像素。

### 4.3 会话 UX 与信任/权限（P3，4 天）✅ **已 ship（2026-12-07，`2026-12-07-phase4-session-ux-trust`）**

- `/tree` `/fork` `/clone` 收尾；`session-tree-tui` 解除错误阻塞（依赖已 ship）。
- 审批接主路径：危险工具默认询问（Agent 模式）；`PathPolicy` / `ShellGuard` 生效；只读工具免批（#43 注解体系在 1.2）。
- 项目信任：`.hydraforge/` 资源需 trust；决策顺序 + 持久化（#60/#61）。
- **凭证最小化**（#64）：会话导出/分享前扫描敏感项并警告（导出 = 复制 JSONL 时提示）。
- `docs/security.md`：显式声明「进程隔离 ≠ 沙箱」「context files 不受 trust 门控」（#63）。

**验收**：越界写路径被拒；危险命令触发审批；拒绝信任后项目扩展不加载；导出含 `sk-` 形态串时给出警告。

**条目**：#60、#61、#63、#64（#64 原路线图无工作项）。**承接提案**：`coding-agent-session-ux-trust`。

### 4.4 项目级 MCP 配置（P3，1 天，依赖 4.3）✅ **已 ship（2026-12-08，`2026-12-08-phase4-mcp-project-config`）**

- 项目 `.hydraforge/mcp.json` 仅在项目被信任后加载；未信任时忽略并告警。
- **目的**：解除「4.1 依赖 4.3 项目信任」的排期倒置（审计 S2）。

**验收**：未信任项目的配置不生效；信任后重启生效；全局与项目配置合并规则可测。

**条目**：#42（项目级部分）。

### Phase 4 出口

| 判据 | 阈值 |
|------|------|
| 加权覆盖率 | **≥ 80%**（作者 2026-12-04 裁定下调；分母 81 下 Phase 4 的 11 条全 ✅ ⇒ **80.9%**。原 ≥88% 需 K 组一起做才可达，K 组不计入本 Phase 出口） |
| O1 计数 | **✅ 60 条 ≥ 60**（Phase 4 完成时；起点 O1 **49** ⇒ 本 Phase +11）。⚠️ 原来写的 65 是分母 71 口径下的数，分母 81 后应读作 60 |
| 验收任务 | objective §六.1 全程无人工介入，压缩 + 规则 + MCP 工具均可 |
| 反向指标 | 5 项差异能力各有回归测试 |

> ✅ **出口达成（2026-12-08）**：4.4（项目级 MCP 配置）落地 ⇒ #42 🟡→✅ ⇒
> **加权 65.5/81 = 80.9% / O1 60** ⇒ 两门（≥80% / O1 ≥60）**同时达线**。
> 逐条现状见 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §三（唯一权威）。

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
3.1b #67 剩余 21 RPC 命令
D3 已签批（ADR-0069 §8）─→ 3.2a hook 接通（D3-B，#36）─→ 3.2b command/事件目录/组合语义（D3-A）─→ 3.2c skills frontmatter
1.7 CoordinatorBackend 接进 chat 主路径 ─────────────↗（hook 注入口在它内部）
1.4 ──────────→ 4.1/4.2（工具暴露度与 MCP server exposure 共用）
```

关键路径：**0.7 → 1.1 → 1.2 → 2.0 → 2.2 → 3.1 → 3.2a（D3-B hook 接通）→ 3.2b**。其他可并行（若有多人；单人则严格串行）。

#### 剩余工作的**合并全序**（2026-12-02；metis 指出三份材料各写各的顺序、没有任何一处写出总序）

```
3.2a hook 接通（D3-B, #36）      ← 最先：#36 的本体；且让 hook 先在【串行】下跑起来
   ↓
chat-session-impl-dtor-race      ← 次之：会话析构的 TSan 债要在加并发【之前】清掉，
   ↓                                否则新线程让归因不可信
ADR-0091 V8（能力位进 harness）   ← 决定走哪条协议
   ↓
ADR-0091 V7（protocol 打标）      ← 必须在 V5 之前，否则并行后无法归因是哪条路径产生的结果
   ↓
ADR-0091 V5（并行执行）           ← 最后：改执行并发度（与 hook 执行耦合，见下）
   ‖（无交叉，可并行插入）
3.1b 补齐 #67 的 21 个 RPC 命令   ← O1≥53 的计分必备项；只改 rpc_handler 分发
3.2b / 3.2c                      ← 无硬前置，但与 3.2a 同文件 ⇒ 建议其后
```

**文件级冲突点（同批做必须预先声明，否则互相冲掉）**：
- `examples/pdk_chat_demo/main.cpp` 装配区（`:679` / `:705` 附近）—— **3.2a 的宿主注入** 与 **V8 的能力位装配入口** 改同一处。
- `include/agenticdsl/tools/tool_call_executor.h` —— **V7 的打标** 与 **V5 的并行化** 同文件；不同批设计则打标点被并行重构冲掉。
- `src/common/tools/coordinator_backend.*` —— **3.2a 的 hook 透传** 与 **V5 的 `current_call_` 改造** 同文件。

⚠️ **两不管地带（metis 命中，需 ADR 层补）**：3.2a 之后 hook **第一次真执行**，
V5 之后 hook **第一次在 worker 线程上并发执行插件代码**（hook 作者从未按线程安全写过，因为此前从不执行）。
但 ADR-0091 §二.7.2 的并发封口清单**只字未提 hook**，ADR-0069 §4「同步钩子 only」也未提线程安全。
⇒ 需一条 ADR 修订把「并行批次下 hook 的并发契约」显式归给一方（**待 architect**，见本批移交清单）。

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
| 4 | **#71**（2026-12-04 新增）会话树 UX | `2026-12-04-phase4-session-tree-ux`（**已归档**） | ✅ |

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
| 3 | ✅ **出口达成**（加权 **78.9%**（2026-12-04 口径变更后）/ 3.1 ✅ 全 ship / **D3 已签批 2026-12-02** / **3.2a ✅（hook 通路，2026-12-02）** / **3.2b ✅ 全 ship（#58/#56/#53/#54/#55/#52，2026-12-03）** / **3.2c ✅（#57，2026-12-03）** / **#67 作者裁定记 🟡（只认 22/33）** / **2026-12-03 gap 复审：#31 ⚠→✅、#50 ❌→🟡 ⇒ O1 53**） | **79.3%**（目标 ≥75 ✅） | **53**（目标 ≥53 ✅） | objective §六.1（print/json/rpc 跑通 ✅；「插件阻断工具」硬依赖 **3.2a**） | 3.1 前半 ship：`--print` / `--mode json`（严格 JSONL + `message_update` delta-only）/ 有序关闭 / SDK `dispose()` / 删死 flag `--offline`（`openspec/changes/archive/2026-12-01-interfaces-json/`）；**3.1 后半 ship（2026-12-02）：`--mode rpc`（12 命令 + `id` 回显 + 带外/排队并发模型）** ⇒ #67 记 🟡（Pi 33 命令只落 12）/ #68 ✅；剩余 **3.2 扩展面** —— 已按 D3 拆为 **3.2a hook 接通（D3-B，P0 前置）→ 3.2b command/事件目录/组合语义 → 3.2c skills frontmatter**；**3.1b = 补齐 #67 的 21 个 RPC 命令（🟡→✅，≈2.5 人日）—— ⚠️ 经复算是 Phase 3 出口 O1≥53 的**计分必备项**，非可选** | 另有 ADR-0091 的 V5/V7/V8 实施（顺序 V8→V7→V5，契约见 ADR-0091 §二.7，≈6 人日）与 `chat-session-impl-dtor-race`（建议排在 3.2a 之后、V5 之前） |
| 4 | ✅ **出口达成**（**4.1 ✅ / 4.2 ✅ / 4.3 ✅ / 4.4 ✅**） | **80.9%**（2026-12-08 实测；门 **≥80%** ✅） | **60**（门 **≥60** ✅） | objective §六.1 | 4.1 MCP 全局段 + **4.4 MCP 项目级段**（#42 🟡→✅）/ 4.2 元数据与路由 6 条 / 4.3 信任与 UX 4 条（#60 #61 #63 #64）全部 ship 并归档 ⇒ **两门同时达线**。⚠️ 本行原记「≥88% / 92.3% 可达值」是 **2026-12-04 裁定前**的旧口径，已按 §一 与 §六 出口（≥80% / O1 ≥60）订正；**余下 11 条 🟡 + 8 条 ❌ + 2 条 ⚠ 属 K 组与「明确不采用」**，不计入本 Phase 出口 |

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
