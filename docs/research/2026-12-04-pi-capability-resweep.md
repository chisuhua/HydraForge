# Pi 能力面复核（resweep）：为什么 #71 是「被提醒才发现」，以及还漏了什么

**日期**：2026-12-04　**角色**：builder（只调研、不改覆盖率口径）
**输入快照**：Pi `e4f642449`（2026-11-27），`packages/coding-agent/docs/` **42 篇**
**结论去向**：本文件是**提案**；覆盖率口径的唯一权威仍是
`docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §三 / §三.2。
**本文件不改任何数字**——口径订正与新增条目需作者裁定（见 §5）。

---

## 0. 为什么需要重做一次

`#71 会话树 UX` 是**作者提出后**才进来的（2026-12-04 补进 baseline，分母 70 → 71）。
这说明既有 71 条清单的**抽取方法**有系统性偏斜：

- 71 条是**机制面**（turn loop / 压缩 / 工具协议 / 扩展 / MCP / 信任…）的抽取；
- 而 `/tree` `/fork` `/clone` 是**命令语义面**——同一批文档（`slash-commands.md`、
  `sessions.md`、`settings.md`）里的另一半内容，**此前没有任何条目承载**。

⇒ 本次换方法：不再靠回忆/引用旧清单，而是**以 Pi 仓库的穷举底**逐面拉平（§1），
再逐条回看 HF。这样「漏没漏」可就地复算，不依赖谁的记性。

---

## 1. 方法：穷举底与判据

**穷举底（全部来自 Pi 仓库，不依赖 HF 侧记忆）**：

| 面 | 穷举来源 | 规模 |
|---|---|---|
| 文档页 | `packages/coding-agent/docs/*.md` 的标题树 | 42 篇 |
| 斜杠命令 | `docs/slash-commands.md` 全表 | **26** 条 |
| CLI 参数/子命令 | `docs/cli.md` 的 invocation + 各节选项表 | ~35 项 + 6 个子命令族 |
| RPC 方法 | `docs/rpc-commands.md` | **33** 条 |
| 扩展事件 | `docs/extensions.md` 的 Events 各组 | ~24 个事件名 |
| 扩展 API | `docs/extensions.md` 的 ExtensionAPI Methods | ~40 个方法 |
| RPC 扩展 UI | `docs/rpc-extension-ui.md` | 9 个请求 |
| 键位动作 | `docs/keybindings.md` | **30** 个 action |
| 设置键 | `docs/settings.md` | **75** 键 |
| 会话 entry 类型 | `docs/session-format.md` | 12 种 |
| 消息/content 类型 | `docs/message-types.md` | 4 content + 8 message |
| 内置工具 | `docs/cli.md` 工具表 | 10 个 |

**判据**：某「面」若要算**已对齐**，必须同时有 ①命令/参数/协议形态 ②落到 HF 的可执行路径
③守卫（测试或可机判证据）。只有 ② 没有 ① = 能力有但**用户不可达**（#71 的 `/tree` 原本就是这种）。

**HF 侧取证**：`examples/pdk_chat_demo/`（命令/CLI/RPC 面）、`src/core/session_manager.*`、
`include/agenticdsl/contract/*`、`src/common/tools/*`、`pdk/chat_session/src/*`。

---

## 2. 结论摘要（一页）

1. **清单外还有 10 个「面」**（§3，K1–K10）。其中 **HF 完全为零**的有 6 个：
   导出/分享、用户 `!` bash、重试/退避、设置面、键位面、主题/终端面；**扩展 UI 面**接近零。
2. **既有 71 条里有 5 条口径夸大**（§4）：`#17`、`#33`、`#35`、`#52`、`#53` —— 都是
   「Pi 的一条机制有 N 个组成部分，HF 只做了 M（M<N），却按整条记 ✅」。
   按「✅=1 / 🟡=0.5」重算：**加权 −2.5、O1 −5**（作者已裁定执行，见 §5）。
3. **`#67` 的 11 条 N/A 混了两类**（§4.6）：「Pi 侧无对象」与「HF 未实现」被同等记为 N/A ⇒
   覆盖率**系统性偏高**。建议拆分口径。
4. 与 tree UX 同源的根因：**「机制 ✅」不等于「用户可达」**。本次 §3 的每一条都按
   「形态 + 可执行路径 + 守卫」三件套判定，而不是「代码里有没有类似东西」。

---

## 3. 清单外能力面（K1–K10）

> 每条给出：Pi 证据 → HF 现状（实测）→ 判定。判定只用三种：
> **缺**（无形态）/ **有形态无守卫** / **有**（形态+路径+守卫）。

### K1 斜杠命令面（Pi 26 条 vs HF 8 条；Pi 侧 HF 只覆盖 5 条 ⇒ **缺 21 条**）

Pi（`slash-commands.md` 全表）：
`/settings` `/model` `/thinking` `/scoped-models` `/login` `/logout` `/llama` ·
`/new` `/resume` `/name` `/session` `/tree` `/fork` `/clone` `/compact` `/import` ·
`/copy` `/export` `/share` `/bug` · `/trust` `/mcp` `/reload` `/hotkeys` `/changelog` `/quit`

HF 已注册（`main.cpp` 的 `register_command`）：`/help` `/compact` `/model` `/tree` `/fork`
`/branch`（HF 自有，承载旧 fork 语义）`/clone` `/cancel`（HF 自有）。

**缺 21 条**（可归并到别的面，但**命令形态本身**当前无条目承载）：`/settings` `/thinking`
`/scoped-models` `/login` `/logout` `/llama` `/new` `/resume` `/name` `/session` `/import`
`/copy` `/export` `/share` `/bug` `/trust` `/mcp` `/reload` `/hotkeys` `/changelog` `/quit`。

判定：**缺**（能力层部分具备：`new_session`/`set_session_name` 有 RPC，但无命令）。

### K2 CLI 参数面 — **缺一半**

| Pi 选项 | HF | 证据 |
|---|---|---|
| `-p/--print`、`--mode json\|rpc` | ✅ | `cli_args_parser.cpp` |
| `--mode text` | **缺** | HF 只有 interactive/print/json/rpc |
| `--provider`、`-n/--name`、`-t/--tools`、`-nt/--no-tools`、`-nc/--no-context-files`、`--system-prompt`、`--append-system-prompt` | ✅ | 同上 |
| `--session` | ✅ | 同上 |
| `--fork` | **有形态无守卫** | 只校验节点存在，**不真的 fork**（`main.cpp:826-834`）|
| `--model`、`--thinking`、`--models`、`--list-models`、`--api-key` | **缺** | 无对应 destination |
| `--session-id`、`--session-dir`、`--agent-dir`、`--no-session`、`-c/--continue`、`-r/--resume` | **缺** | 无 |
| `-e/--extension`、`-ne/--no-extensions`、`--no-mcp`、`--skill`、`-ns/--no-skills` | **缺** | 资源只走 `config.json` |
| `--prompt-template`、`-np/--no-prompt-templates`、`--theme`、`--use-theme`、`--no-themes` | **缺** | 资源只走目录发现 |
| `--tui-mode`、`--verbose`、`--export`、`@path`、`--`（选项终止） | **缺** | 无 |

判定：**缺**（`--fork` 是「有形态无守卫」，且帮助文本仍是旧语义）。

### K3 会话管理面（new / resume / name / session / import / delete）

Pi：`/new` `/resume` `/name` `/session` `/import <path>`（导入 JSONL、**保留 id 与 cwd**）+
键位 `app.session.delete` + `session-format.md` 的 **Session Version** 与迁移。
HF：`new_session` / `switch_session` / `set_session_name`（RPC）+ `reset_session`；
**无** `/import`、**无** 删除入口、**无** 会话版本迁移（只有 legacy `.json` → `.jsonl` 的一次性迁移）。

判定：**缺**（会话命令面；#14/#15 只覆盖存储机制）。

### K4 导出 / 分享 / 复制面 — **HF 为零**

Pi：`/copy`（最后一条 assistant）、`/export [path]`（**HTML 或 JSONL**）、`/share`（gist / radius
+ viewer 链接）、`--export <in> [out]`、RPC `export_html`、`sessionShareDestination` 设置、
以及「导出前提示会话可能含凭据」（`#64` 只覆盖**警告**这一半）。
HF 实测：`grep export_html|share|/copy` **零命中** ⇒ 无导出面。

判定：**缺**（`#64` 的前提「先要有导出面」正是此面）。

### K5 用户 `!` bash 面 — **HF 为零**

Pi：`!` 前缀跑 shell、输出作为 **`BashExecutionMessage` 进上下文**、`abort_bash`（RPC + 键位）、
shell aliases / setup 命令（`shell-aliases.md`）、`SHELL` / `PI_SHELL` 环境。
HF：只有**工具侧** shell（模型调 `shell/run` 之类），**无用户侧 `!`**（`grep 'starts_with("!")'` 零命中）。

判定：**缺**。

### K6 重试 / 退避面 — **HF 部分（provider 层），无 agent 层**

Pi settings：`retry.enabled` / `retry.maxRetries=3` / `retry.baseDelayMs=2000` /
`retry.maxAgentDelayMs` / `retry.provider.timeoutMs` / `retry.provider.maxRetries`；
RPC `set_auto_retry` / `abort_retry`；`compaction.md` 还规定 **overflow/length 恢复与重试的顺序**。
HF：`cloud_adapter` 有 `retry_after` / backoff 处理（provider 层）；**无 agent 级自动重试**、
**无 `/abort_retry`**、**无 retry 设置项**。

判定：**有形态无守卫以外的一半**（provider 层有，agent 层缺）。

### K7 设置面 — **HF 零（只有 config.json 的少数键）**

Pi：`settings.md` **75 键**（模型/思考/交互/工具/会话与上下文/压缩/分支摘要/终端与显示/网络与重试/
shell/资源/更新提示），`/settings` UI，**作用域**（agent dir vs 项目 `.pi`），`defaultTools`
的 `+name` / `-name` 语法。
HF：`config.json`（provider、session.persist_dir、tools、compaction 阈值等，键集远小于 Pi），
**无设置 UI、无作用域概念、无 `+/-` 语法**。

判定：**缺**（#19–#24 覆盖压缩算法，不覆盖配置面）。

### K8 键位 / 交互面 — **HF 零**

Pi：`keybindings.md` **30 个 action**（`tui.*` / `app.interrupt` / `app.session.{new,tree,fork,resume,rename,delete}`
/ `app.thinking.*` / `app.message.{copy,dequeue}` / `app.tree.filter.{default,all}`），
`/hotkeys`，`doubleEscapeAction`（`tree|fork|none`），`treeFilterMode`（5 档），external editor。
HF：交互是行编辑 + 命令，**无键位系统**（`grep keybind` 零命中）。

判定：**缺**。

### K9 主题 / 终端显示面 — **HF 零**

Pi：`themes.md`（内置/自定义/项目主题、颜色查找）、终端能力（truecolor / OSC 8 hyperlinks /
inline images / OSC 9;4 进度 / OSC 52 剪贴板）、`tuiMode regular|fullscreen`、mouse、
`terminal-setup` / `tmux` / `termux` / `windows` 适配页。
HF：`#56` 只提到「themes 路径可扩展」且注明**未实现**；无主题系统、无 TUI 组件模型。

判定：**缺**。

### K10 扩展 UI / RPC 扩展 UI 面 — **HF 近零**

Pi：`ctx.ui`（`select` / `confirm` / `input` / `editor` / `notify` / `setStatus` / `setWidget` /
`setTitle` / `set_editor_text`）+ `rpc-extension-ui.md` 的 9 个请求 + `pi.registerMessageRenderer` /
`registerEntryRenderer` / `registerMarkdownTransformer` / `registerToolRenderer` / `registerShortcut` /
`registerFlag` / `registerCommand` + 自定义组件/编辑器/autocomplete provider。
HF：`grep 'ctx.ui|registerMessageRenderer|registerEntryRenderer|registerWidget'` **零命中**
⇒ 扩展**只能**注册 tool / command / provider（+ 事件订阅），**无任何 UI 面**。

判定：**缺**（注意：`#52` 把 "UI" 记成 ✅，见 §4.4）。

---

## 4. 既有 71 条的口径复核（5 处夸大 + 1 处口径混记）

> 这些不是「实现退步」，而是**判据覆盖面**问题：Pi 的一条机制含 N 个部分，HF 做了 M<N，
> 条目仍按整条记 ✅。按「✅=1 / 🟡=0.5」，每处 −0.5。

| 条目 | 现记 | 实测证据 | 建议 |
|---|---|---|---|
| **#17** 模型/思考级别变更落 entry | ✅ | 全库 `thinking_level` **零命中**；只有 `model_change`（`session_manager.cpp`）。Pi 有 `ModelChangeEntry` **与** `ThinkingLevelChangeEntry` 两种 | **🟡**（模型 ✅ / 思考级别无） |
| **#33** 暴露度分层 direct/model-only/**codemode**/deferred/hidden | ✅ | HF 枚举只有 4 档：`kDirect` `kDeferred` `kHidden` `kModelOnly`（`execution_policy.h:81`）；**无 codemode 档**（且 #41 codemode 记 ⚠） | **🟡** 或改写判据为「4/5 档」 |
| **#35** 工具生命周期 start/**update**/end | ✅ | 事件只有 `tool.execution.start` / `tool.execution.end`（各 4 处发射点）；**无 update**。Pi 的 `tool_execution_update` 承载流式部分输出 | **🟡** |
| **#52** 扩展模型（tool / command / provider / **UI**） | ✅ | tool/command/provider 有（`IExtensionRegistry`）；**UI 面零命中** | **🟡**（3/4 面） |
| **#53** 「完整」生命周期事件面 | ✅ | HF 目录 15 主题；Pi 还有 `session_before_tree` / `session_tree` / `session_compact` / `session_compact_failed` / `session_info_changed` / `tool_search` / `user_bash` / `agent_settled` / `models` / `resources_discover` 等 | **🟡**（或把「完整」改为「已接线主题目录」） |
| **#67** 22/33 + 11 条 N/A | 🟡 | 22/33 **算术自洽**（逐条比对通过）。但 11 条 N/A 里：`set_auto_compaction` / `set_auto_retry` / `abort_retry` / `bash` / `abort_bash` / `export_html` = **HF 未实现**，不是「Pi 无对象」；只有 `thinking_*` 3 条与 `set_steering_mode`/`set_follow_up_mode` 是「无数据模型/模式」 | **口径拆分**：N/A 分「未实现」与「无对象」两类，别混记 |

**复核通过的（有实现 + 有守卫）**：#37（`ToolResult` 有 `details` / `usage` / `metadata`）、
#40（`agent_harness.cpp` 内建 `tool_search`）、#39（截断契约）、#30（`session.before_compact`
门控）、#63（`docs/security.md` 已有「无内置沙箱」+ SkillInterpreter 非沙箱说明）。

**按上述 5 条订正后的算术（分母仍 71 时）**：
`54 ✅ / 5 🟡 / 10 ❌ / 2 ⚠` → `49 ✅ / 10 🟡 / 10 ❌ / 2 ⚠` = **54.0/71 = 76.1%**，O1 **49**。
（作者裁定同时**补入 K 组** ⇒ 最终口径见 §5：分母 **81**、**56.5/81 = 69.8%**、O1 **49**。）

---

## 5. 裁定结果（2026-12-04，作者已决）

| 问题 | 裁定 | 落地 |
|---|---|---|
| Q1 K1–K10 是否进覆盖率 | **进**（分母 71 → 81） | baseline 新增 **组 K / #72–#81**；as-built §三.2 新增 10 行；roadmap §六 新增「Phase 4 之后的 UX 面（未排期）」 |
| Q2 5 条 ✅→🟡 | **执行** | #17 / #33 / #35 / #52 / #53 改 🟡（证据见 §4），as-built §四.1a 逐条列出 |
| Q3 #67 N/A 拆分 | **拆分** | 22 实做 / **5 无对象** / **6 未实现**（未实现者与 #75/#76 同源） |
| 连带 | **阈值下调已决** | Phase 4 的 11 条全 ✅ 只能到 **80.9% / O1 60** ⇒ 原 ≥88% 不可达 ⇒ 作者裁定**Phase 4 出口改为 ≥80% / O1 ≥60**；K 组留在覆盖率分母内但**不计入 Phase 4 出口**（作 Phase 5 候选） |

**裁定后现状（as-built §三 为唯一权威）**：
`49 ✅ / 15 🟡 / 15 ❌ / 2 ⚠` = **56.5/81 = 69.8%**，**O1 = 49**；可计上限 **76/81 = 93.8%**。

> 下面 §5.1 保留裁定前的原始建议，便于对照。

## 5.1 建议（裁定前原文）

### Q1 是否新增基线组 K「命令与交互面」？

候选 10 条（与 §3 一一对应）：K1 斜杠命令面 / K2 CLI 参数面 / K3 会话管理命令 / K4 导出分享 /
K5 用户 bash / K6 重试退避 / K7 设置面 / K8 键位面 / K9 主题与终端显示 / K10 扩展 UI。

- **影响**：分母 71 → **81**；`#71` 的先例说明「命令面」是可裁定补入的。
- **替代方案**：不补条目，只把 K1–K10 写进 roadmap Phase 4 的「UX 面」工作项（不参与覆盖率）。
  代价：**覆盖率继续看不见这块**——正是 #71 之前的状态。

### Q2 是否执行 §4 的 5 处口径订正（✅ → 🟡）？

- 影响：加权 −2.5、O1 −5（Phase 3 出口已由作者确认，**不影响既成历史判定**，但影响
  「现状」与 Phase 4 起点口径）。

### Q3 是否拆分 `#67` 的 N/A 语义（「未实现」vs「无对象」）？

- 建议记法：`22 实做 / 5 无对象 / 6 未实现` ⇒ 覆盖率按 `22 + 5×0.5`？还是按 22/27？
  需一声明，否则「22/33 + 11 N/A」会继续被读成「33 条里 11 条不算缺口」。

### Q4 Phase 4 的顺序是否要改？

当前 roadmap §六 是 12 条**机制面**（模型元数据 / MCP / 信任）。若采纳 K 组，
建议把 **K4 导出**、**K6 重试**、**K7 设置**、**K8/K9 键位与主题** 排到 **4.3 之后**（它们都依赖
D4 或交互面改造），**K1/K2/K3/K5** 可与 4.2 并行（互不冲突文件面：命令/CLI vs provider）。

---

## 6. 复现命令（本次结论全部可重跑）

```bash
# 1) Pi 侧穷举底
ls /workspace/main/pi/packages/coding-agent/docs | wc -l                      # 42
grep -c '^| `/' /workspace/main/pi/packages/coding-agent/docs/slash-commands.md  # 26
grep -cE '^\| `[a-z]+\.[a-z.]+`' /workspace/main/pi/packages/coding-agent/docs/keybindings.md  # 30
grep -cE '^\| `[a-zA-Z]' /workspace/main/pi/packages/coding-agent/docs/settings.md            # 75
grep -cE '^### [a-z_]+$' /workspace/main/pi/packages/coding-agent/docs/rpc-commands.md        # 33
grep -E '^\| `[a-z].*`' /workspace/main/pi/packages/coding-agent/docs/settings.md | wc -l

# 2) HF 侧现状
grep -c 'register_command' /workspace/main/HydraForge/examples/pdk_chat_demo/main.cpp
grep -oE 'method == "[a-z_]+"' /workspace/main/HydraForge/examples/pdk_chat_demo/rpc_handler.cpp | sort -u | wc -l
grep -rn 'thinking_level' /workspace/main/HydraForge/src /workspace/main/HydraForge/include | wc -l   # 0
grep -rn 'tool.execution.update' /workspace/main/HydraForge/src /workspace/main/HydraForge/pdk | wc -l  # 0
grep -rn 'export_html\|/share\|registerMessageRenderer' /workspace/main/HydraForge/src \
  /workspace/main/HydraForge/examples /workspace/main/HydraForge/pdk | wc -l                          # 0
```

---

## 7. 边界声明

- 本文件**只**覆盖 `packages/coding-agent`（Pi 的 coding agent 面）。`packages/{agent,tui,mcp,
  codemode,durable,env,evals,telemetry,schema,chord}` 与 `apps/{p2,p3}` 是**库/应用**面，
  不在 baseline 口径内（与既有 71 条同界）。
- 未逐字核对 42 篇中的**环境适配页**（`terminal-setup` / `tmux` / `termux` / `windows` /
  `nvidia-rtx-llama-cpp` / `containerization`）：它们属部署面，本次只按「主题/终端面」记一条 K9。
- HF 的 `#63` / `#64` 判据未改：`docs/security.md` 的第三句仍是缺口。
