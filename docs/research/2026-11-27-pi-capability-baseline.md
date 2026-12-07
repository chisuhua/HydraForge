# Pi 能力基线与 HydraForge 差距（2026-11-27）

> **Pi 基线来源**: `/workspace/main/pi/packages/coding-agent/docs/*.md`（42 篇，与 https://docs.pi.dev/latest 同源；已核对 `how-pi-works` 逐字一致、26 篇标题一致）。
> **HydraForge 现状来源**: 2026-11-27 只读盘点（path:line 证据见各行）。
> **状态记号**: ✅ 具备 · 🟡 部分/骨架 · ❌ 缺失 · ⚠ 范式差异（不是缺失）
> **用途**: 路线图的验收词典。**每条在立项前必须重新取证**——2026-07-30 的同类差距表就是因为没复验而过期。
> **复评**: Phase 1 的 16 条已于 2026-11-30 逐条重新取证（现状标记、证据、覆盖率复算见
> `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md`）；本文件的「初评」列保持 2026-11-27 快照原样。
> **2026-12-01 追加**：Phase 2.0 的 #51（最小模型目录）与 Phase 2.1 的 #7/#8/#9/#10/#62（请求组装）
> 已交付并复评；实测加权 **47.9%**（✅ 24 / 🟡 19 / ❌ 24 / ⚠ 3）—— 数字见 §三.1 的「实测」表。
> **2026-12-03 追加（逐行过期指针，不改行）**：本表为 **2026-11-27 冻结快照**，其中若干行的「证据 / 差距」
> 已被后续落地推翻 —— 最显著的是 **#36**（原写「chat 主路径绕过 coordinator」⇒ 已过期：**#34**（2026-11-30，
> V2 接线）起 chat 主路径经 `CoordinatorBackend` 走 Coordinator；**3.2a = #36 hook 通路**（2026-12-02））。
> **逐条现况一律以 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md`（§二 条目映射 + §三 覆盖率）
> 为准**，本表只作口径定义与阶段换算的历史基准。

---

## 一、Pi 的一句话机制

> 消息进入 active branch → 用 system prompt + active branch + 可用工具 + 模型设置构建请求 → provider 流式返回 text/tool calls → 记录响应、执行工具、记录结果 = **一个 turn**；若工具结果或排队消息需要再请求，则再开一个 turn；否则 run 结束。

---

## 二、九组机制清单（70 条）

### A. Turn / run 状态机（1-6）

| # | 机制 | HF | 证据 / 差距 |
|---|------|----|-------------|
| 1 | turn = 一次 assistant 响应 + 其派生的全部 tool call/result | ❌ | 无 turn 概念；`lib/loop/react.agent.md:36-41` observe 直接 `next: [/main/end]`，单趟 DAG |
| 2 | run 可含多个 turn；run 结束 ≠ 会话空闲 | ❌ | `ChatSession::chat()` 一次调用 = 一次 `loop/run`（`pdk/chat_session/src/chat_session.cpp:487-502`） |
| 3 | 独立「已静止」终态（`agent_settled`），区别于 `agent_end` | 🟡 | 有 `loop.done`（`pdk_entry.cpp` emit），但无重试/压缩重跑后的静止语义 |
| 4 | `turn_start` / `turn_end` 事件，`turn_end` 带 message + toolResults | 🟡 | `loop.turn.start/end` 已 emit（ADR-0068），但载荷不含工具结果、不可请求 continuation |
| 5 | steering / follow-up 双队列，语义分层 | 🟡 | 队列存在（`chat_session.cpp:235-238`），但消费点是输入循环（`:884-895`），不是「当前 turn 结束后注入」 |
| 6 | 中止 run 且把排队消息回吐 | 🟡 | 取消返回 `Cancelled`（`pdk_entry.cpp:765-776`），队列保留；无「回吐到编辑器」语义 |

### B. 请求组装（7-13）

| # | 机制 | HF | 证据 / 差距 |
|---|------|----|-------------|
| 7 | 请求四要素：system prompt + active branch + 工具声明 + 模型设置 | 🟡 | 有 system prompt + history 文本；**工具声明从不发送**（`loop/run` 忽略 `tools` 参数） |
| 8 | system prompt 分段 + 增量补丁（`sections` / `toolsAdded` / `toolsRemoved`） | ❌ | 单一字符串（`AgentConfig::system_prompt`，`chat_session.h:123`） |
| 9 | 上下文文件发现（AGENTS.md / CLAUDE.md，工作目录 + 祖先） | ❌ | 运行时零读取（`grep AGENTS.md` 仅注释/测试锚点） |
| 10 | `SYSTEM.md` 替换 / `APPEND_SYSTEM.md` 追加 | 🟡 | CLI `--system-prompt` / `--append-system-prompt` 已接（`main.cpp:174-176`），但无文件级约定 |
| 11 | 技能只注入 name/description/path，全文按需加载 | ❌ | Skill 未注入 prompt；`.skill.md` 是命令式脚本（`examples/pdk_chat_demo/skills/code-review-run.skill.md:7-10`） |
| 12 | prompt 模板在「变成 user message 前」展开 | 🟡 | 有三套模板（`src/common/prompts/`），chat 链路未接；无 `/命令` 参数展开 |
| 13 | 多模态：文件 / 图片 / 粘贴 / shell 输出进消息 | ❌ | 无图片；`ModelCapability::Vision` 只是标签（`cloud_adapter.cpp:365-369`） |

### C. 会话与上下文可编辑性（14-18）

| # | 机制 | HF | 证据 / 差距 |
|---|------|----|-------------|
| 14 | append-only JSONL 树，entry 有 id/parentId | ✅ | `src/core/session_manager.h:1-18,46-88` |
| 15 | 上下文仅由 active branch 重建 | ✅ | `build_context_entries()`（`session_manager.h`），`test_session_build_context` |
| 16 | `context_edit`：改未来上下文，不改历史/导出/计费 | ❌ | 无 entry 类型 |
| 17 | 模型/思考级别变更落为 entry | 🟡 | 有 `/model` 切换（`chat_session`），但未落 entry；无 thinking level |
| 18 | 「不进上下文但计统计」的 entry（usage） | ❌ | 无 usage entry；`tokens/cost` 恒 0（`pdk_entry.cpp:851-852`） |

### D. 压缩（19-31）

| # | 机制 | HF | 证据 / 差距 |
|---|------|----|-------------|
| 19 | 阈值：`contextTokens > contextWindow - reserveTokens`，可配置 | 🟡 | `ContextCompactor` 有阈值（`src/core/context_compactor.h:25-60`），无 contextWindow 概念 |
| 20 | 三处检查点：工具批次后 / 新 prompt 前 / run 后溢出恢复 | 🟡 | 仅显式 `/compact` 与阈值调用；无 overflow 恢复 |
| 21 | 跳过条件（批次终止且无排队） | ❌ | — |
| 22 | 切点算法：尾部累计到 `keepRecentTokens`；切点白名单；禁止切在 toolResult | 🟡 | 有摘要式压缩，无切点白名单/ token 估算语义 |
| 23 | 压缩产物为可持久 entry（summary + `firstKeptEntryId` + `tokensBefore`） | 🟡 | `SessionManager::compact()` 重写文件（`session_manager.cpp:401-464`），非追加 entry |
| 24 | 迭代压缩从上轮 `firstKeptEntryId` 起算 | ❌ | — |
| 25 | 压缩边界带 system prompt / 工具 checkpoint | ❌ | — |
| 26 | 超长单条 user span 双摘要合并 | ❌ | — |
| 27 | overflow/length 恢复有序流程 | ❌ | 无 length 处理 |
| 28 | 分支摘要（换枝时摘要弃枝） | ❌ | — |
| 29 | 摘要关闭 prompt-cache 写入 | ⚠ | 无 prompt cache 机制 |
| 30 | 压缩可被拦截/取消/替换（before/success/failed） | 🟡 | `context.compact.before/after` 事件存在，无取消/替换 |
| 31 | 压缩不删除原始 entry | ⚠ | 树保留，但 `SessionManager::compact()` 会重写文件（需核实是否丢历史）　**⇒ 2026-12-03 复审：已核实并关闭 —— 重写式 `compact()` 退役（抛错），压缩改为追加 `compaction` entry + 投影 ⇒ 原始 entry 永不改写 ⇒ 现记 ✅**（as-built §二.4 / §三.2） |

### E. 工具调用（32-43）

| # | 机制 | HF | 证据 / 差距 |
|---|------|----|-------------|
| 32 | 注册集合 ≠ 声明集合；活动集可变 | 🟡 | `ToolRegistry` 全量注册；`loop/run` 不读 `tools`，无法裁剪 |
| 33 | 暴露度分层（direct/model-only/codemode/deferred/hidden） | ❌ | 无 |
| 34 | 参数 JSON Schema 校验 + 宽松强制转换 + 错误回给模型 | 🟡 | `DECLARE_TOOL_V3` 有 schema（`tool_macros.h:133-160`），不用于模型参数校验 |
| 35 | 工具生命周期事件 start/update/end，每条必有 end | 🟡 | `tool.execution.start/end` 有测试（`test_tool_execution_events`），无 update；未知工具路径未覆盖 |
| 36 | 调用前可 block/改参，结果可改 | 🟡 | `ToolCoordinator` pre/post hook（`tool_coordinator.h:82-100`）；chat 主路径绕过 coordinator |
| 37 | 结果结构：content blocks + details + isError + usage + nestedCalls | 🟡 | `ToolResult{success,data,error_code,...}`（`tool_result.h`），无 content blocks/usage |
| 38 | 嵌套工具调用（链 ID、不写 transcript、usage 累加） | 🟡 | 嵌套子引擎存在（`pdk_entry.cpp:404-454`），无链 ID / usage |
| 39 | 输出截断契约（行/字节上限 + 落盘路径） | 🟡 | `shell/exec` 有超时，无统一截断（Pi: 2000 行 / 50KB） |
| 40 | 工具搜索（发现未声明工具并激活） | ❌ | — |
| 41 | 脚本化调用层（codemode） | ⚠ | **DSL 图即等价物**（结构化、可预算、可审计），不是缺失 |
| 42 | MCP（stdio / streamable HTTP，`mcp__server__tool`） | ❌ | 无代码；ADR-0076 🔍 Proposed gated |
| 43 | 工具注解（readOnly/destructive/idempotent/openWorld） | 🟡 | `ToolMetadata` 有 category/approval（`tool_macros.h:95-152`），无四注解 |

### F. 模型层（44-51）

| # | 机制 | HF | 证据 / 差距 |
|---|------|----|-------------|
| 44 | provider 抽象 + 认证优先级 | ✅ | `ILLMProvider`（`llm_types.h:84-131`）+ factory 8 backend（`llm_provider_factory.cpp:117-133`） |
| 45 | 思考级别一等公民（off..max，按模型裁剪） | ❌ | 无 |
| 46 | 按思考级别配置采样 | ❌ | 无 |
| 47 | 虚拟模型路由（选择→派发） | 🟡 | `pdk/model_router` 4 策略，但非请求级路由，无 state/reason |
| 48 | 选择与派发分离记录（assistant 记实际物理模型） | 🟡 | 无 |
| 49 | 缓存友好（continuation 用 previous / retry 用 failed） | ❌ | 无 prompt cache |
| 50 | 路由状态持久化在会话分支 | ❌ | 无　**⇒ 2026-12-03 复审：❌→🟡 —— `model_change` entry 已把 provider+model 持久化进会话分支（模型选择随分支保存已落地，与 #17 同源），缺「路由 state / 物理派发结果」⇒ 非 ✅ 但也不该记 ❌**（as-built §三.2） |
| 51 | 按实际物理模型计算窗口/压缩阈值 | ❌ | 无 contextWindow 数据 |

### G. 扩展 / 资源（52-59）

| # | 机制 | HF | 证据 / 差距 |
|---|------|----|-------------|
| 52 | 进程内扩展模型（注册 tool/command/provider/UI） | 🟡 | .so 插件 + `DECLARE_TOOL` / `DECLARE_COMMAND`；无统一 API 对象 |
| 53 | 完整生命周期事件面（~35） | 🟡 | `IInteractionBus` 已定义主题，覆盖 turn/decision 等；缺 session/model/tool_call 门控 |
| 54 | handler 组合语义（通知/变更/链式/门控/覆盖） | ❌ | 无明确语义文档 |
| 55 | 扩展可持久化自定义状态 | ❌ | — |
| 56 | 资源发现可扩展（skills/prompts/themes 路径） | 🟡 | `PluginConfig` 支持 so/skill/dsl/wasm（`chat_session.h:141-147`），无资源目录约定 |
| 57 | Agent Skills 规范（frontmatter，按需全文） | 🟡 | `.skill.md` 命令式脚本；有 `allowed_tools` 白名单（`skill_interpreter.h:38-45`） |
| 58 | prompt 模板规范（`$1` / `$@` / 默认值 / 引号） | ❌ | 无 |
| 59 | packages（npm/git/本地，版本钉住） | ❌ | 非目标 |

### H. 信任 / 权限（60-64）

| # | 机制 | HF | 证据 / 差距 |
|---|------|----|-------------|
| 60 | 项目信任门控资源加载 | ❌ | 无 trust 概念 |
| 61 | 信任决策顺序 + 持久化 | ❌ | 无 |
| 62 | 上下文文件不受 trust 门控 | ⚠ | 无上下文文件读取，谈不上门控 |
| 63 | 明确声明「无内置沙箱」 | ✅ | **2026-12-07 复核：三句全齐** —— `docs/security.md:11`「**不提供内置沙箱**」/ `:30`「扩展与插件：**同进程、同权限**」/ `:62`「**想要真正的隔离**：当前实现不提供 + 子进程化 or 容器/VM（ADR-0075）」。⚠️ 历史：2026-12-03 前记「README 无此声明」是**理由过期**（声明的规范位是 `docs/security.md`，该文件头写明「任何改变事实的改动 MUST 同步本文件」）；同批复核还订正了「SkillInterpreter 无 seccomp」这一**与实现相反**的说法（`skill_child_main.cpp:329-418` 有 BPF 白名单）。**裁定：不在根 README 重复**（一处真源 + 指针），故本项 ✅ |
| 64 | 凭证最小化（导出/分享警告） | ❌ | 无导出 |

### I. 接口（65-70）

| # | 机制 | HF | 证据 / 差距 |
|---|------|----|-------------|
| 65 | 所有接口共用同一 agent/session 机制 | 🟡 | 只有 interactive（`main.cpp`）+ 嵌入 `ChatSession` |
| 66 | JSON 事件流（严格 JSONL，LF 切分，delta-only） | ❌ | 事件日志是纯文本 `[HH:MM:SS] topic: summary`（`event_handler.cpp:94`） |
| 67 | RPC 命令面（33 命令，id 关联） | ❌ | 无 RPC |
| 68 | 命令-响应关联（id 回显，异步） | ❌ | — |
| 69 | 有序关闭（EOF/信号，二次信号即退） | 🟡 | 有 `app.shutdown` 信号处理，无 RPC 语义 |
| 70 | SDK 边界（session 拥有模型/工具/队列/压缩） | 🟡 | `ChatSession` 11 参构造可嵌入（`tests/test_pdk_chat_session.cpp`），但无 runtime 替换/dispose 契约 |

### J. 会话树 UX（71）

> ⚠️ **本组为 2026-12-04 追加**（快照后补）：Pi 的 **tree UX**（`/tree` / `/fork` / `/clone` 三个命令的
> **语义**）此前**不在 70 条机制清单内** ⇒ 本仓的覆盖率口径**看不到**这块缺口
> （机制层 #14/#15/#16/#28 已 ✅，但**命令语义**未对齐）⇒ 经作者裁定补 1 条。
> **编号 71 追加在末尾**（不重排既有编号 ⇒ 既有引用全部保持有效）。

| # | 机制 | HF | 证据 / 差距 |
|---|------|----|-------------|
| 71 | 会话树 UX：`/tree` 在会话内移动（选中 user message ⇒ 文本回填编辑器 ⇒ 编辑提交建新分支）/ `/fork` **创建新会话** / `/clone` 复制 **active branch** 到新会话 | ❌ | **存储层已对齐**（`SessionManager` append-only JSONL 树 + `build_context_entries()` + `branch_summary` entry + `switch_branch_with_summary()`）⇒ 但**命令层三处语义不符**：`/tree` 只渲染 ANSI 树（`examples/pdk_chat_demo/tui/tree_renderer.cpp`）、带 id 时**只打印「switched to leaf」但并未切枝**（`commands/tree_command.cpp` 的 `(void)match;`）⇒ 且 `switch_branch_with_summary()` **无任何调用方** ⇒ 换枝路径**用户不可达**；`/fork` 走 `SessionManager::fork()` = **会话内新开分支**（Pi 是**新会话**）；`/clone` 是**整文件复制**（Pi 只拷 active branch）⇒ **2026-12-04 晚已 ship**（change `2026-12-04-phase4-session-tree-ux` 已归档）⇒ **本行现状 = ✅**：`/tree <id>` 真切枝（接 `switch_branch_with_summary()`）· `/tree <user msg>` 回填 + 下一轮首条 user 消息前 fork · `/fork` = 派生**新会话** · `/branch` = 会话内开分支（旧语义改名保留）· `/clone` = 只拷 **active branch**；**残余**：交互式选择器 + CLI `--fork` ⇒ `session-tree-tui`（Wave 2）（逐条现状与复算的**唯一权威**仍是 as-built §三，本行只作阶段换算注） |


### K. 命令与交互面（72–81，2026-12-04 追加）

> ⚠️ **本组为 2026-12-04 追加**（#71 之后的第二次「清单外」补录）：作者裁定重做一次**穷举式**
> 能力面复核（`docs/research/2026-12-04-pi-capability-resweep.md`）后，把此前**完全没有条目承载**的
> 命令 / CLI / 配置 / 交互面补为 #72–#81。**编号追加在末尾**（不重排 ⇒ 既有引用保持有效）。

| # | 机制 | HF | 证据 / 差距 |
|---|------|----|-------------|
| 72 | 斜杠命令面（Pi **26** 条内置命令，可发现 / 可补全） | ❌ | HF 8 条（`/help` `/compact` `/model` `/tree` `/fork` `/branch` `/clone` `/cancel`）；Pi 的 26 条里只覆盖 5 条（`/model` `/tree` `/fork` `/clone` `/compact`）⇒ **缺 21**：`/settings` `/thinking` `/scoped-models` `/login` `/logout` `/llama` `/new` `/resume` `/name` `/session` `/import` `/copy` `/export` `/share` `/bug` `/trust` `/mcp` `/reload` `/hotkeys` `/changelog` `/quit`；**无命令补全/搜索** |
| 73 | CLI 参数面（模型 / 思考 / 会话目录 / 资源开关 / 导出 / `@path`） | ❌ | HF 14 项（`--mock` `--session` `--print` `--provider` `--mode` `--fork` `--name` `--system-prompt` `--append-system-prompt` `--tools` `--no-tools` `--no-context-files` `--transcript` `--allow-training-capture`）；缺 `--model` `--thinking` `--models` `--list-models` `--session-id` `--session-dir` `--agent-dir` `--no-session` `-c/--continue` `-r/--resume` `-e/--extension` `-ne/--no-extensions` `--no-mcp` `--skill` `-ns/--no-skills` `--prompt-template` `-np/--no-prompt-templates` `--theme` `--use-theme` `--no-themes` `--tui-mode` `--verbose` `--export` `@path` `--`（选项终止）；**`--fork` 只校验节点存在、不执行 fork** |
| 74 | 会话管理命令（`/new` `/resume` `/name` `/session` `/import` `/delete`） | ❌ | RPC 有 `new_session` / `switch_session` / `set_session_name`；**缺** `/import`（Pi 保留 id + cwd）、**无删除入口**、**无会话版本迁移**（只有 legacy `.json` → `.jsonl` 的一次性迁移） |
| 75 | 导出 / 分享 / 复制（`/copy`、`/export` HTML\|JSONL、`/share`、`--export`、RPC `export_html`） | ❌ | **全库零命中**（`export_html` / `exportHtml` / `/share` 在 `src` `include` `pdk` `examples` 均无实现）；`#64` 的前提「先要有导出面」正是此处 |
| 76 | 用户 `!` bash（输出作为 `BashExecutionMessage` 进上下文 + `abort_bash` + shell aliases） | ❌ | 只有**模型侧** shell 工具；**无 `!` 前缀**、无对应 message 类型 / entry、无 `abort_bash` |
| 77 | agent 级重试 / 退避（`retry.*` 键 + `set_auto_retry` / `abort_retry` + 与 overflow 恢复的顺序） | ❌ | `cloud_adapter` 有 **provider 层** `retry_after` / 退避；**无 agent 级自动重试**、无 `abort_retry`、无 retry 设置项 |
| 78 | 设置面（`settings.json` **75** 键 + `/settings` + 作用域「agent dir vs 项目 `.pi`」+ `defaultTools` 的 `+name`/`-name` 语法） | ❌ | `config.json` 覆盖 provider / session / tools / 压缩阈值等少数键；**无设置 UI、无作用域概念、无 `+/-` 语法** |
| 79 | 键位面（**30** 个 action，含 `app.session.{tree,fork,resume,rename,delete}`、tree filter、double-escape） | ❌ | **无键位系统**（`grep keybind` 零命中）；交互 = 行编辑 + 命令 |
| 80 | 主题与终端显示面（主题系统 + truecolor / OSC 8 hyperlink / inline image / OSC 9;4 进度 / OSC 52 剪贴板 / fullscreen TUI） | ❌ | 无主题系统；`#56` 只覆盖「themes **路径**可扩展」且注明**未实现** |
| 81 | 扩展 UI / RPC 扩展 UI（`ctx.ui` 9 请求 + 4 类 renderer + `registerShortcut`/`registerFlag`） | ❌ | 扩展只能注册 tool / command / provider + 订阅事件；**无 UI API**（`ctx.ui` / `registerMessageRenderer` / `registerEntryRenderer` 零命中） |

---

## 三、统计

| 组 | 条目 | ✅ | 🟡 | ❌ | ⚠ |
|----|------|----|----|----|----|
| A turn/run | 6 | 0 | 4 | 2 | 0 |
| B 请求组装 | 7 | 0 | 3 | 4 | 0 |
| C 会话可编辑 | 5 | 2 | 1 | 2 | 0 |
| D 压缩 | 13 | 0 | 5 | 6 | 2 |
| E 工具 | 12 | 0 | 8 | 3 | 1 |
| F 模型 | 8 | 1 | 2 | 5 | 0 |
| G 扩展 | 8 | 0 | 4 | 4 | 0 |
| H 信任 | 5 | 0 | 1 | 3 | 1 |
| I 接口 | 6 | 0 | 3 | 3 | 0 |
| **合计** | **70** | **3** | **31** | **32** | **4** |

**覆盖率（✅ 计 1，🟡 计 0.5，⚠ 不计）= (3 + 31×0.5) / 70 = 18.5 / 70 = 26.4%**。

> ⚠️ **2026-12-04 口径变更（新增 #71 ⇒ 分母 70 → 71）**：上面的统计表**保持 2026-11-27 快照原样**
> （#71 不属于该快照）⇒ 分母 `70 → 71`（逐条现状与复算见 as-built §三 / §三.2）。
>
> ⚠️ **2026-12-04 第二次口径变更（新增 K 组 #72–#81 ⇒ 分母 71 → 81）**：作者裁定对 Pi 的
> **命令 / CLI / 配置 / 交互面**做穷举式复核（`docs/research/2026-12-04-pi-capability-resweep.md`）
> 后补录 10 条；同批把 5 条「部分达成却记 ✅」的条目订正为 🟡（#17 #33 #35 #52 #53，证据见 as-built §三）。
> ⇒ **本节的统计表与「26.4%」只描述 2026-11-27 快照**；**当前口径 = 81 条**，
> **数值以 as-built §三 为唯一权威**（本文件不复制会漂移的数字）。

> 口径说明：🟡 表示「有同类设施但语义/接线不满足」；这是最危险的一类——容易在汇报里被说成「已有」。路线图要求每个 🟡 在对应 Phase 转成 ✅ 时必须给出**行为测试**，不接受「代码存在」作为证据。

### 三.1 阶段归属与复算（路线图唯一换算表，2026-11-27 覆盖审计后修订）

> 以本节代替「在 9 张表里各加一列」（避免逐行漂移）。条目级承接提案见 `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §九.1。

| 阶段 | 条目 | 条数 |
|------|------|------|
| 基线已 ✅（无工作项） | 14、15、44 | 3 |
| Phase 1 | 1–6、18、32–35、37–40、43 | 16 |
| Phase 2 | 7–12、16、17、19–25、27、28、30、51、62 | 20 |
| Phase 3 | 36、52–58、65–70 | 14 |
| Phase 4 | 13、42、45–48、50、60、61、63、64、**71** | **12** |
| **不采用** | 26、49、59 | 3 |
| **⚠ 不计** | 29、31、41 | 3 |

> **2026-12-03 复审订正（#31 已转 ✅）**：上表「⚠ 不计 3 条」中的 **#31（压缩不删除原始 entry）**
> 已于 Phase 2.2（压缩 v2）达成并经 2026-12-03 复核确认（重写式 `SessionManager::compact()` **退役**，
> 压缩改为追加 `compaction` entry + 投影 ⇒ 原始 entry 永不改写）⇒ **⚠ 不计 ⇒ 2 条（29、41）**；
> **全库可计上限 64/70 = 91.4% → 65/70 = 92.9%**。
> ⚠️ **表里的「Phase 2 = 20 条」不重写**（历史排期口径不动）；#31 的实现落在 2.2 批内
> （见 as-built §二.4）⇒ 现状计数见 as-built §三 / §三.2。

- #62 原为 ⚠（无上下文文件读取）；2.1 实现 context files 后转为可计条目（要求「不受 trust 门控」）。
- #51（按物理模型算窗口）前移到 Phase 2（2.0），解除「压缩依赖模型目录」的倒置。
- #32 拆两半：声明集在 Phase 1（tool-protocol），活动集在 Phase 1（tool-discovery）。
- #42 拆两段：全局配置在 4.1，项目级配置在 4.4（依赖信任）。

**复算**（按上表，各阶段条目全部转 ✅）：

| 阶段 | 条目 | 当前得分 | 最大增量 | 累计加权 | 累计 ✅ |
|------|------|----------|----------|----------|---------|
| 基线 | — | 18.5 | — | 26.4% | 3 |
| Phase 1 | 16 | 5.5 | +10.5 | **41.4%** | 19 |
| Phase 2 | 20 | 4.5 | +15.5 | **63.6%** | 39 |
| Phase 3 | 14 | 4.0 | +10.0 | **77.9%** | 53 |
| Phase 4 | 12 | 2.0 | +10.0 | **91.5%** | **65** |

- 初版路线图的 45% / 62% / 78% / 86% 已作废（按「每条 +1」估算，与 🟡=0.5 口径不一致）。
- 全库可计上限 = 64/70 = 91.4%（不采用 3 条 + ⚠ 3 条）。
  ⚠️ **2026-12-04 订正**：#31 转 ✅（⚠ 不计 ⇒ 2 条）且**新增 #71** ⇒
  全库可计上限 = **66/71 = 93.0%**（不采用 3 + ⚠ 2）；Phase 4 的 12 条全 ✅ ⇒
  **O1 = 65 / 加权 65.5/71 = 92.3%**（#67 仍按作者裁定记 🟡）。
  ⚠️ **2026-12-04 二次口径变更**：+K 组（#72–#81）+ 5 条 ✅→🟡 ⇒ 分母 **81**，
  可计上限 **76/81 = 93.8%**；Phase 4 剩 11 条全 ✅ ⇒ O1 **60** / **65.5/81 = 80.9%**。
  **现状数值以 as-built §三 为准**。

**实测（阶段执行中，用于校准上表的「如果全部转 ✅」估算）**：

| 时点 | ✅ | 🟡 | ❌ | ⚠ | 加权 | 说明 |
|------|----|----|----|----|------|------|
| 2026-11-27（基线） | 3 | 31 | 32 | 4 | 18.5/70 = 26.4% | 本文件 §A–§I 的原始快照 |
| 2026-11-30（Phase 1 出口） | 18 | 21 | 27 | 4 | 28.5/70 = 40.7% | Phase 1 的 15 条全部 ✅；#18 ❌→🟡（账本真实值，但未落为可回放 entry） |
| 2026-12-01（Phase 2.0 后） | 19 | 21 | 26 | 4 | 29.5/70 = **42.1%** | #51 ❌→✅（最小模型目录） |
| 2026-12-01（Phase 2.1 后） | 24 | 19 | 24 | 3 | 33.5/70 = **47.9%** | #7 🟡→✅ / #8 ❌→✅ / #9 ❌→✅ / #10 🟡→✅ / #62 ⚠→✅（请求组装） |

> ⚠️ **§A–§I 的逐条状态是 2026-11-27 的冻结快照**（Phase 1 未回写）——
> **当前态以 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二/§二.1/§三 为准**。
> 本节只负责「阶段 → 条目」的映射与加权换算；改逐条状态会使上面两张表互相矛盾。

---

## 四、HydraForge 现状补充（不属于 70 条，但影响路线图）

> ⚠️ **2026-12-03 复核**：本节是**现状**陈述（不是快照），逐条复核后 **6 行已过期** ⇒ 已就地标注
> 「**已过期**」+ 新证据；未标注者仍成立。现状权威仍以 as-built §二/§三 为准。

| 事实 | 影响 | 2026-12-03 复核 |
|------|------|----------------|
| `react` DSL 是**单趟**，无回边 | P0 必须引入 harness 循环，否则无法多步工具调用 | **仍成立**（且已**转为设计决策**：ADR-0089 v1.4 软停用 C++ loop，turn 循环归 harness） |
| `--print` / `--offline` 解析后**零消费**（`main.cpp` 无引用） | 「已有 CLI 能力」是假象，接口工作流从零开始 | **已过期**：`--print` 已实装（Phase 3.1）；`--offline` **已删除**（`cli_args_parser.cpp:28` 注释：「无本地模型路径，保留只会误导」） |
| `loop/run` 返回 `tokens_used=0` / `cost_usd=0`（`pdk_entry.cpp:851-852`） | 预算与压缩都缺输入，P0 必须修 | **部分仍成立**：真实路径（`pdk_entry.cpp:837-838`）仍返回 0/0.0；chat 主路径已走 harness 的真实 usage 累加（`agent_harness.cpp:298-299`）⇒ **成本账本在 chat 路径可用，`loop/run` 路径仍缺** |
| chat 主路径绕过 `ToolCoordinator`（`registry->call_tool`，`chat_session.cpp:502`） | 审批/hook/审计对 chat 不生效，P0/P2 必接 | **已过期**：chat 主路径自 **#34**（2026-11-30，V2 接线）起经 `CoordinatorBackend` 走 Coordinator（`examples/pdk_chat_demo/main.cpp:687/724`）⇒ 校验 / coercion / hook 均生效 |
| `SecureToolRegistry` / `PathPolicy` / `ShellGuard` 只在 tests 实例化 | 安全设施闲置，P2 决定默认值 | **部分已过期**：`PathPolicy` 已进生产（`pdk/chat_session/src/chat_session.cpp` 落盘根约束 + `src/common/tools/tool_coordinator.cpp`）；`SecureToolRegistry` / `ShellGuard` 仍**未接入** chat 主路径 |
| DSL fork 分支**串行**（`topo_scheduler.cpp:397-398`） | fork-join 的并行只在 C++ 类里，DSL 路径名不副实 | **已过期**：DSL fork 现**真并行**（`topo_scheduler.cpp:301-319` `execute_parallel` + Taskflow；change `2026-10-10-fork-join-dsl-real-parallel` / `2026-10-12-fork-join-dsl-completion-feedback`） |
| `tools` 参数被 `loop/run` 忽略 | 模型不知道工具清单，是工具可靠性的根因 | **已过期**：`loop/run` 已读 `tools`（`pdk/loop_agent/src/pdk_entry.cpp:714`）+ 声明集下发（ADR-0091 V10） |
| 两套持久化：`ChatSession` JSON 与 `SessionManager` JSONL | 迁移与一致性风险，P1 处理 | **部分已过期**：chat 落盘改为 `SessionManager` JSONL（append-only）；`SessionWriter` 降级为**可选 transcript**（`chat_session.cpp:322-341`，`enable_transcript` 默认关）⇒ 双写不再是默认路径 |
| `SkillInterpreter` 无 seccomp/namespace | 只能声明「进程隔离」，不能声明「沙箱」 | **部分已过期**：**有** seccomp BPF + `NO_NEW_PRIVS`（`src/modules/skill_interpreter/skill_child_main.cpp:31-33,316,329` `apply_seccomp_filter()`）；**无** namespace 隔离 ⇒ 仍**不能**声明「沙箱」，但比本行原述强 |

---

## 五、Pi 明确不做的事（避免被当成差距）

| Pi 不做 | HydraForge 对应 |
|---------|-----------------|
| 内置 sub-agent / plan mode（只给扩展示例） | fork-join + plan_execute 是既有差异能力 |
| 内置权限系统 / 沙箱 | 我们有设施但未接线；目标是把设施接上，不是复制「无权限」 |
| 遥测上报（只有契约） | 已有 OTel exporter，反而领先 |
| MCP legacy SSE | 不做 |
| 图像生成（仅 OpenRouter） | 可选后置 |
| npm packages / themes | 非目标 |
