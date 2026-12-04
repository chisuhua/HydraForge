# Pi RPC 命令面：33 命令清单 + 显式 N/A 集（2026-12-03）

> **来源**：Pi 仓库 `/workspace/main/pi/packages/coding-agent/docs/rpc-commands.md`（42 篇文档之一，
> 与 https://docs.pi.dev/latest 同源）。
> **用途**：baseline #67「RPC 命令面（33 命令，id 关联）」此前只有六个字、**无清单** ⇒
> 本文件是该判据的**清单本体**，也是 3.1b 实施与验收的唯一依据。
> **口径**：本仓的协议形状与 Pi 不同（Pi 用 `{"type": "<cmd>"}` + `success/data`；本仓用
> `{"id","method","params"}` + `ok/result`）⇒ **命令语义对齐、线格式不追 Pi**（#68 的
> `id` 原样回显是本仓的独立贡献，见 `openspec/changes/archive/2026-12-02-interfaces-rpc/`）。

## 一、清单（33 条）

「归类」列 = 本仓的并发模型：**带外**（读线程立即处理，碰的是**自带锁**的独立面）/
**排队**（交给单 worker 线程串行，改会话状态）。判据沿用 `coding-agent-interfaces` 3.1b 段，
不逐条重争。

| # | 命令 | Pi 语义（1 行） | 本仓落点 | 状态 |
|---|------|-----------------|----------|------|
| 1 | `prompt` | 送一条用户提示（流式中需指定 `streamingBehavior`） | `rpc_handler.cpp` 排队分支 → `session.chat()` | ✅ 已落地 |
| 2 | `steer` | 运行中插一条 steering 消息 | 带外 → `session.push_steering()` | ✅ 已落地 |
| 3 | `follow_up` | 运行中排一条 follow-up 消息 | 带外 → `session.push_follow_up()` | ✅ 已落地 |
| 4 | `abort` | 中止当前操作并等会话空闲 | 带外 → `session.request_stop()` | ✅ 已落地 |
| 5 | `clear_queue` | 清空 steering/follow-up 并**返回被清的文本** | 带外 → 需新增 `ChatSession::drain_queue()`（现 `try_clear_queue` 只回计数） | 🎯 **本批实现** |
| 6 | `new_session` | 开一个新会话（可带 parent 追踪） | 排队 → `SessionManager::open(new id)` + `session.load_from_disk()` | 🎯 **本批实现** |
| 7 | `get_state` | 当前会话状态（model/thinking/isStreaming/…） | 带外 → 只报自带锁的面 | ✅ 已落地（**字段集**本批对齐 Pi，见 §三） |
| 8 | `get_messages` | 会话内的全部消息 | 排队 → `session.history()` | ✅ 已落地 |
| 9 | `set_model` | 切到指定模型 | 排队 → `session.set_model()` | ✅ 已落地 |
| 10 | `cycle_model` | 循环到下一个可用模型 | 排队 → 需**模型目录**（装配期从 provider 快照传入） | 🎯 **本批实现** |
| 11 | `get_available_models` | 列出全部已配置模型 | 带外 → 同上目录 | 🎯 **本批实现** |
| 12 | `set_thinking_level` | 设置推理档位 | —— | ⛔ **N/A**（§二 N1） |
| 13 | `cycle_thinking_level` | 循环推理档位 | —— | ⛔ **N/A**（N1） |
| 14 | `get_available_thinking_levels` | 列出支持的推理档位 | —— | ⛔ **N/A**（N1） |
| 15 | `set_steering_mode` | steering 投递模式（all / one-at-a-time） | —— | ⛔ **N/A**（§二 N2） |
| 16 | `set_follow_up_mode` | follow-up 投递模式 | —— | ⛔ **N/A**（N2） |
| 17 | `compact` | 手动压缩上下文 | 排队 → `session.compact_now()` | ✅ 已落地（**返回字段**不同，见 §三） |
| 18 | `set_auto_compaction` | 开关自动压缩 | —— | ⛔ **N/A**（§二 N3） |
| 19 | `set_auto_retry` | 开关瞬时错误自动重试 | —— | ⛔ **N/A**（§二 N4） |
| 20 | `abort_retry` | 中止进行中的重试 | —— | ⛔ **N/A**（N4） |
| 21 | `bash` | 执行 shell 并把输出**放进下一轮上下文** | —— | ⛔ **N/A**（§二 N5） |
| 22 | `abort_bash` | 中止运行中的 bash | —— | ⛔ **N/A**（N5） |
| 23 | `get_session_stats` | token / 成本 / 上下文占用统计 | 排队 → 从 `usage` entries 汇总 | 🎯 **本批实现** |
| 24 | `export_html` | 导出会话为 HTML | —— | ⛔ **N/A**（§二 N6） |
| 25 | `switch_session` | 切换到另一个会话文件 | 排队 → `SessionManager::open(id)` + `session.load_from_disk(id)` | 🎯 **本批实现** |
| 26 | `fork` | 从某条用户消息**派生新会话**（Pi 语义） | 排队 → `session/fork` 工具 | ✅ 已落地（**2026-12-04 语义变更**：旧「会话内开分支」⇒ 见 §三.1） |
| 27 | `clone` | 复制当前分支 | 排队 → `session/clone` 工具 | ✅ 已落地 |
| 28 | `get_fork_messages` | 列出**可分叉**的用户消息 | 排队 → 当前分支链上的 user 消息 | 🎯 **本批实现** |
| 29 | `get_entries` | 全部 entries（append 顺序，支持 `since` 游标） | 排队 → `SessionManager::list_all_nodes()` | 🎯 **本批实现** |
| 30 | `get_tree` | 会话分支树 | 排队 → `render_session_tree()` | ✅ 已落地（**返回文本**非结构化树，见 §三） |
| 31 | `get_last_assistant_text` | 最后一条 assistant 文本 | 排队 → `session.history()` | 🎯 **本批实现** |
| 32 | `set_session_name` | 设置会话显示名 | 排队 → `SessionManager::rename_session()` | 🎯 **本批实现** |
| 33 | `get_commands` | 列出可发现的命令（扩展命令 / prompt 模板 / skill） | 带外 → `CommandRegistry::list_commands()` | 🎯 **本批实现** |

**统计**：✅ 已落地 **11**（另加本仓自有的 `shutdown`）＋ 🎯 本批实现 **11** ＋ ⛔ 显式 N/A **11** = **33**。

## 二、显式 N/A 集（逐条理由）

> 判据：**不是**「没时间做」，而是「本仓**没有对应的数据模型 / 机制 / 落点**」；
> 若要支持 = **新增能力或新协议决策**（⇒ 需另立提案 / ADR），不在 3.1b 的命令面补齐范围内。

| id | 命令 | 理由（可核对） |
|----|------|----------------|
| N1 | `set_thinking_level` / `cycle_thinking_level` / `get_available_thinking_levels` | 本仓**无推理档位数据模型**：`src/common/llm/llm_types.h` 的 `LLMParams` / `ModelInfo` 无 thinking / reasoning 字段，`available_models()` 也不暴露 ⇒ 命令**无对象可操作**。引入 = 新协议语义（档位枚举 + provider 映射 + 落盘），**须新 ADR**。 |
| N2 | `set_steering_mode` / `set_follow_up_mode` | 本仓 steering / follow-up 队列是**单条 FIFO 消费**（`chat_session.cpp` 的 `try_pop_input`：steering 优先、逐条弹出），**没有** Pi 的「all / one-at-a-time」两种投递模式 ⇒ 无可切换的状态。补齐 = 改队列投递语义（新行为 + 新测试面）。 |
| N3 | `set_auto_compaction` | 自动压缩只存在于 **DSL engine 路径**（`src/core/engine.cpp:429` → `ContextCompactor::should_compact`）；**harness / ChatSession 路径没有自动压缩开关**（压缩只由 `compact_now()` 手动触发）⇒ 无可开关的量。 |
| N4 | `set_auto_retry` / `abort_retry` | 本仓**无自动重试机制**：重试语义在 ADR-0074 的 D7 重试阶梯（模型侧 / provider 侧），**不在 harness 的工具执行路径** ⇒ 无可开关 / 可中止的进行中重试。 |
| N5 | `bash` / `abort_bash` | 本仓的 shell 是 **PDK 工具**（`pdk/shell_tools` 的 `shell/exec`），**只能由模型调用**；Pi 的 bash 是**会话级内建命令**，其输出要进**下一轮 prompt 的上下文**。本仓 chat 路径**没有「把外部文本注入上下文」的落点**（`ChatSession::history()` 只读、上下文由 harness 内部投影）⇒ 忠实实现需新增上下文注入面 + 新的消息类型 ⇒ 单独立项。**降级说明**：模型仍可自行调用 `shell/exec` 达成同等效果。 |
| N6 | `export_html` | 本仓只有 **TUI 文本树渲染**（`examples/pdk_chat_demo/tui/tree_renderer.h` 的 `render_session_tree`），**无 HTML 导出器** ⇒ 导出 HTML = 新子系统（HTML 模板 + 转义 + 资源落盘）。**替代**：结构化数据已由 `get_entries` / `get_tree` 覆盖。 |

## 三、与 Pi 的**形状**差异（语义对齐、线格式不追 Pi）

| 命令 | 差异 | 处置 |
|------|------|------|
| 全部 | Pi：`{"type":"<cmd>"}` + `{"type":"response","command":...,"success":...,"data":...}`；本仓：`{"id","method","params"}` + `{"id","ok","result"}` / `{"id","ok":false,"error":{code,message}}` | 本仓形状（#68 的 `id` 原样回显 + 事件行无 `id`）**保持不变**；Pi 兼容层不在本批范围 |
| `prompt` / `steer` / `follow_up` | Pi 参数名 `message`（+ `images` / `streamingBehavior`）；本仓 `params.text` | 保持 `params.text`；`images` 与 `streamingBehavior` 属**模型多模态 / 流中插话语义**，本仓 steer/follow_up 已是独立命令 ⇒ 不并入 |
| `get_state` | Pi 返回 `model` / `thinkingLevel` / `isStreaming` / `isCompacting` / `steeringMode` / `followUpMode` / `sessionFile` / `sessionId` / `sessionName` / `autoCompactionEnabled` / `messageCount` / `pendingMessageCount` | 本批**补齐可得的字段**（`model` / `sessionId` / `messageCount` / `isStreaming` / `pendingMessageCount` / `sessionFile`）；`thinkingLevel` / `steeringMode` / `followUpMode` / `autoCompactionEnabled` 属 N1/N2/N3 ⇒ **键缺席**（不伪造默认值） |
| `compact` | Pi 返回 `summary` / `firstKeptEntryId` / `tokensBefore` / `estimatedTokensAfter` / `usage`；本仓返回 `compacted`（条数） | 保持本仓形状；差异登记在此，不假装等价 |
| `get_tree` | Pi 返回**结构化**树（`{entry, children}` 数组）；本仓返回 TUI **文本**渲染 | 保持文本；结构化需求由 `get_entries` 覆盖 |
| `switch_session` / `new_session` | Pi 用 `sessionPath` / `parentSession`（文件路径）；本仓会话以 **id** 索引（`SessionManager::open(id)`） | 本仓用 `session_id` 参数（路径 ⇔ id 的差异登记） |
| `fork` | Pi 用 `entryId`；本仓用 `node_id` | 保持本仓参数名；**语义已对齐 Pi**（派生新会话）⇒ 旧「会话内开分支」移到本仓**额外**提供的 `branch` 方法（非 Pi 命令，见 §三.1） |

### 三.1 本仓额外方法（非 Pi 33 条）

| 方法 | 语义 | 实现 | 备注 |
|------|------|------|------|
| `branch` | 在**当前会话内**从某节点新开一条分支 | 排队 → `session/new_branch` 工具 | **Pi 无同名命令**；承载 `/fork` 语义变更前的旧能力。工具名不用 `session/branch`（已被 legacy `infra.session` 插件占用，同名注册会抛 `already registered`） |

> **破坏性变更登记（2026-12-04，Pi #71）**：`fork` 方法此前 = 「会话内开分支」，现 = 「派生新会话」。
> **不提供**旧语义别名（需要旧行为的调用方改用 `branch`）。命令面同构：`/fork` = 新会话、`/branch` = 会话内开分支。

### 三.2 N/A 的两种性质（2026-12-04 按作者裁定拆分）

此前 11 条 N/A 混记两类，会让「22/33 + 11 N/A」被读成「33 条里 11 条不算缺口」。现拆分：

| 性质 | 条数 | 命令 |
|------|------|------|
| **无对象**（本仓无对应数据模型/机制 ⇒ Pi 的约束在本仓无处落地） | **5** | `set_thinking_level` `cycle_thinking_level` `get_available_thinking_levels` `set_steering_mode` `set_follow_up_mode` |
| **未实现**（本仓缺能力，不是「不适用」） | **6** | `set_auto_compaction` `set_auto_retry` `abort_retry` `bash` `abort_bash` `export_html` |

> 其中 `bash` / `abort_bash` 与 baseline **#76**（用户 `!` bash）同源，`export_html` 与 **#75**
> （导出/分享）同源 ⇒ 这三条的实际缺口归入 K 组，不再当作「命令面 N/A」。
> `set_auto_compaction` 属压缩**配置面**（baseline **#78** 设置面），`set_auto_retry`/`abort_retry`
> 属 **#77**（agent 级重试）。⇒ #67 的**有效分母 = 27**（33 − 5 无对象），实做 22/27。

## 四、验收口径

- **命令面覆盖** = 本批实现 11 条 ⇒ 累计 **22/33**（含 11 条显式 N/A）。
- **每条命令**：带外/排队归类正确、参数校验有可读错误、响应必带 `id`、事件行不带 `id`。
- **测试形态**：**表驱动**（一张 `{method, params, 期望}` 表 + 一个循环），不写 11 个复制粘贴的
  `TEST_CASE`；带外/排队两条路径**都要**覆盖（各跑一遍同一张表 ⇒ 断言归类正确）。
- **TSan**：并行批次（含 hook 的批次）必须 0 warning（本批新增的会话面命令也会并发触达）。
- **#67 评分**：命令面从 12/33 → 22/33；**是否升 ✅ 由 roadmap / 作者裁决**（余下 11 条已逐条
  说明为何不适用）—— 本仓不自行改写 baseline 评分。
