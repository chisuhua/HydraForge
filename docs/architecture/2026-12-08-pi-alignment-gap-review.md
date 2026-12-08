# Pi 对齐目标差距梳理（2026-12-08 收口后）

> **本文性质**：**一次现场核查的快照 + 剩余任务清单**，不是新的权威。
> **权威仍以** `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §三.2 / §四.1 为准
> （覆盖率）与 `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md`（排期）。
> 本文只做两件事：① 把**当前**位置说清；② 把**剩余任务**按「该不该做 / 什么时候做」重排。

---

## 一、当前位置（结论先行）

| 项 | 值 | 依据 |
|---|---|---|
| 分母 | **81** 条（70 基线 + #71 + K 组 #72–#81） | as-built §三.2 |
| **O1（✅ 条数）** | **60** | as-built §三.2 末段复算 |
| **加权覆盖率** | **65.5/81 = 80.9%** | 同上 |
| **Phase 4 出口** | ✅ **两门同时达线**（≥80% / O1 ≥60） | roadmap §六 Phase 4 出口 |
| 未达成条目 | **21**（🟡11 + ❌8 + ⚠2） | as-built §四.1 |

**一句话**：**Phase 0–4 全部完成**，O1 与加权都过线。剩下的 21 条**全部不在已排期的 Phase 内**
—— 它们是 Phase 5 候选（K 组）与 3 条明确不采用。

---

## 二、剩余 21 条逐条（**本次已实跑核验**，非抄文档）

### 2.1 明确不采用（3 条，**不要做**）

| # | 条目 | 为什么不做 |
|---|---|---|
| 26 | 超长单条双摘要合并 | baseline §三.1 / roadmap §9.2 已裁定不采用 |
| 49 | 缓存友好（continuation/retry 用缓存前缀） | 无 prompt-cache 协议接线；provider 侧能力，本仓不承载 |
| 59 | packages（npm/git 版本钉住） | objective §七 非目标 |

### 2.2 范式差异（2 条，**不计分、无需做**）

| # | 条目 | 说明 |
|---|---|---|
| 29 | 摘要关闭 prompt-cache | 本仓无 prompt cache ⇒ 约束**无对象** |
| 41 | codemode 脚本化调用层 | DSL 图是等价物（范式差异，不是缺失） |

### 2.3 🟡 部分具备（11 条，**真正可做的工作面**）

| # | 条目 | 缺什么（已实跑核验） | 规模 |
|---|---|---|---|
| **17** | 思考级别落 entry | ✅ **已闭合（2026-12-09，`2026-12-09-pi17-thinking-level-entry`）** | ⚠️ **本条的原描述有误，已订正**：不是「只差 append 一个 entry」—— 实测**今天没有任何运行期路径能改思考级别**（`TurnRequest` 无字段、adapter 只拷 `model`、`AgentConfig`/`HarnessConfig`/`SessionManager` 全无），⇒ 只加 entry 会是**无源之水**。真实范围 = **运行期 setter + 传播链 + entry**：`ChatSession::set_thinking_level` → `AgentConfig` → `HarnessConfig` → `TurnRequest::thinking_level` → `TurnProviderAdapter` → `params.thinking_level` → 落一条 `thinking_level` entry（可读名、不进上下文、已知类型）。守卫 3 binary / 6 例 | ✅ |
| **33** | 暴露度分层 | `ToolExposure` 只有 4 档（`kDirect/kDeferred/kHidden/kModelOnly`），**缺 `codemode`**。⚠️ 而 #41 codemode 记为「范式差异不计分」⇒ **这条的缺档与 #41 同源**，做它等于补一个不计分的范式 ⇒ **建议不做**（除非作者改判 #41） | — |
| **35** | 工具生命周期 start/**update**/end | `tool.execution.start`/`.end` 有；**`.update` 零命中**。Pi 用它承载流式部分输出 | ~1 天 |
| **52** | 扩展模型 4 面 | tool/command/provider 三面 ✅；**UI 面零实现**（`ctx.ui` 等零命中）⇒ 与 #81 是同一件事 | 见 #81 |
| **53** | 完整生命周期事件面 | 缺 `session_before_tree` / `session_tree` / `session_compact` / `session_compact_failed` / `session_info_changed` / `user_bash` / `agent_settled`（**逐条 grep 均为 0**）。⚠️ `tool_search` 是 #40 的**工具名**、不是事件主题 ⇒ as-built 口径正确 | ~2 天 |
| **67** | RPC 命令面 33 条 | **22 实做 / 5 无对象 / 6 未实现**。⚠️ 按 inventory §三.2 的权威拆分，那 6 条**各有归属**：`bash`/`abort_bash`→**#76**、`export_html`→**#75**、`set_auto_compaction`→**#78**、`set_auto_retry`/`abort_retry`→**#77** ⇒ **#67 有效分母 = 27，实做 22/27**，**没有独立可补的剩余命令** | 并入 K 组，不单列 |
| **72** | 斜杠命令面 | **实测 8 条**（`/help /compact /model /tree /fork /branch /clone /cancel`）；Pi 26 条覆盖 5 ⇒ 缺 21。`/trust` 与 `/mcp` 的依赖**已解除**（4.1/4.3 已 ship） | ~3 天 |
| **73** | CLI 参数面 | HF 14 项；缺 24 项。`--model`/`--thinking` 的依赖（4.2）**已解除** | ~2 天 |
| **74** | 会话管理命令 | RPC 有 3 条；缺 `/import`（保留 id+cwd）、删除入口、会话版本迁移 | ~1 天 |
| **77** | agent 级重试/退避 | `cloud_adapter` 有 provider 层退避；**`abort_retry` 零命中**、无 agent 级自动重试 | ~1 天 |
| **78** | 设置面 | `config.json` 少数键；无 `/settings`、无作用域、无 `+/-` 工具语法 | ~2 天 |

### 2.4 ❌ 缺失（8 条）

| # | 条目 | 现状（实跑核验） | 建议 |
|---|---|---|---|
| **75** | 导出 / 分享 / 复制 | **完全缺失**（`export_html` 零命中）。⚠️ 它同时是 #64 凭证告警的「导出面」前提 —— 但 #64 已按落点 **(a)** 关闭（只扫既有落盘面），⇒ **#64 不阻塞** | 做的话 ~2 天（`/export` + `--export` + `export_html`） |
| **76** | 用户 `!` bash | **零命中**（`abort_bash` / `BashExecutionMessage`）。需新 entry 类型 + `!` 前缀解析 | ~2 天 |
| **79** | 键位面 | **零命中**（`keybind`） | 依赖「组件模型」改造（当前是行编辑）⇒ **大工程，不建议单独做** |
| **80** | 主题 / 终端显示 | **零命中**（`truecolor` / 主题系统） | 同上 |
| **81** | 扩展 UI / RPC 扩展 UI | **零命中**（`ctx.ui` / `registerMessageRenderer` / `registerShortcut` / `registerFlag`） | 同上（= #52 的 UI 面） |

---

## 三、本次审查**新发现**的两件事（as-built 未记录）

### 3.1 ✅ PDK 独立仓已过期（**已于 2026-12-08 同步关闭**）

`src/common/policy/execution_policy.h` 在 `scripts/sync-pdk.sh` 的 **`PDK_HEADER_DEPS`**
（不是 `PDK_CONTRACT_DEPS`）里 ⇒ 它**会被同步**到独立仓
`/workspace/main/hydraforge-pdk/include/common/policy/execution_policy.h`。

`docs/architecture/2026-12-08-adr-0092-group-b-implementation-disposition.md` 之外，
我本轮给 `ToolMetadata::category` 加了 fail-safe 默认（`= ToolCategory::Execute`）——
**已发布副本仍是旧版**（实测 diff 确认）。

- **影响**：PDK 插件作者拿到的 `ToolMetadata` 语义与主仓不一致（未初始化 `category` 在
  主仓是 `Execute`、在独立仓是未定义值）。
- **修法**：`bash scripts/sync-pdk.sh`（需 SSH key）。⚠️ 独立仓是 `git add -A` 发布 ⇒
  跑之前确认该目录无本地改动。
- **判定**：不阻塞主仓，但**属于「发布面与源码不一致」**，应在本轮或下一轮清掉。

> **✅ 已清掉（2026-12-08）**：`PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh`
> ⇒ 跑前确认独立仓干净（`git status --short` 空）⇒ 同步 17/17 contract 头 +
> `execution_policy.h`（唯一变更文件）⇒ commit `e88e402` + **已 push**（`5fe116e..e88e402 main -> main`）
> ⇒ 独立仓 standalone 构建 + `ctest`（3/3，31 断言）+ 两个 example 全过
> ⇒ **实测 `diff` 发布副本 vs 主仓 = 完全一致** ⇒ 「发布面与源码不一致」这条缺口关闭。
> ⚠️ `git add -A` 本次只扫到 1 个变更文件 ⇒ **没有把无关内容发布出去**。

### 3.2 ✅ `--yolo` / `host_callback_` 的证据缺口已关闭（本轮已 ship）

Phase 4.3 遗留的「`host_callback_` 分支从未跑过真实 turn loop」已由
`2026-12-08-yolo-turn-loop-e2e` 关闭：`test_yolo_turn_loop_e2e`（6 cases / 35 断言，
`turns==2` + `gate_calls==0`）。⇒ **不在剩余任务里**。

### 3.3 ✅ ADR-0092 组 B 的 B1/B2/B7 已落地（本轮已 ship）

`7868cf99`：元数据改为**真查注册表**（命令侧 `lookup_tool_metadata()`、`node_executor`
`list_metadata()`），无策略路径按 D6 落地为 `FailClosedReadonlyPolicy`。组 B 现只剩 **B6**
（属 4.3 change 的文档面，未核）。

### 3.4 ✅ 一个**既有**缺陷（**已于 2026-12-08 修复**）

> **以下段落描述的是「修复前」的状态**（保留原文以便追溯当时的事实）。

**（修复前）** `dispatch_to_tool` **从不设 `tool_ctx.caller_layer`**（当时的 HEAD 版本 grep = 0），而
`ToolCoordinator::execute` 第一步就是 `parse_layer(ctx.caller_layer)` ⇒ 空串抛异常 ⇒
**DSL 路径走 coordinator 分支时恒失败**（返回 `ErrorCode::Unknown`，且在 layer check
就返回，到不了审批判定）。

- **影响面**：只有「DSL `tool_call` 节点 + 注入了 `ToolCoordinator`」的组合。
  `DSLEngine` 恒注入 `ApprovalHandler`（走另一分支，不受影响）⇒ **生产两处 host 都不踩**。
- **但**：这是「DSL 路径 + 裸 coordinator」的**功能不可用**，且会让该路径的审批守卫
  无法验证（那一轮的 B2 因此改用 `approval_handler` 分支）。

> **✅ 已修复（2026-12-08，`2026-12-08-fix-node-executor-caller-layer`）**：
> 生产侧补 `tool_ctx.caller_layer = "workflow"`（**不**放松 `parse_layer` —— 那是消费侧放松，
> 会丢掉 fail-closed）。⇒ 该路径从「恒失败」变回「按设计工作」；
> B2 的 **coordinator 分支守卫**已补上（`test_dispatch_metadata_from_registry` 新增用例
> + 专属守卫 `test_node_executor_caller_layer` 3 cases / 13 断言，含
> 「`caller_layer` 的值 = `workflow`」与「审批门真的被触达」两条断言）。
> ⚠️ **元数据来源**（`7868cf99`）与**`caller_layer`**（本批）是两件事，前者早于后者。

---

## 四、建议的下一步（按「价值 / 风险」排序，不是按编号）

### 优先级 1（**安全 / 正确性**，建议尽快）

| 序 | 项 | 规模 | 为什么排第一 |
|---|---|---|---|
| **A** | **`caller_layer` 缺失**（§3.4） | ~0.5 天 | 唯一让一条**执行路径完全不可用**的缺陷；且它让「DSL 路径的审批」无法被验证。修它之后 §3.3 的 B2 守卫可以补上 coordinator 分支的版本 |
| **B** | **PDK 双仓同步**（§3.1） | ~10 分钟 | 已发布面与源码不一致；拖越久越容易忘（本仓已有 `sync-pdk.sh`，成本极低） |
| **C** | **B6 核对**（ADR-0092 §D3 的 6 项取代 + 1 项登记） | ~0.2 天 | 纯文档核对；不核对则 ADR 组 B 永远有一项「部分/未核」 |

### 优先级 2（**低成本高收益**，补齐「已建能力但没接上」的缺口）

| 序 | 项 | 规模 | 说明 |
|---|---|---|---|
| **D** | **#17 思考级别落 entry** | ✅ **已闭合（2026-12-09）** | 见下（原估「~0.5 天 / 只差 append 一个 entry」**偏乐观**，实测真实范围见 D 段说明） |
| **E** | **#35 `tool.execution.update`** | ~1 天 | 已有 start/end 与事件设施，补中间态 |
| ~~F~~ | ~~#67 剩余 2 条~~ | — | **撤销**：那 2 条属 #78 / #77（inventory §三.2），#67 无独立剩余 |

### 优先级 3（**UX / 命令面，K 组**，可延后）

`#72` 斜杠命令（~3 天）> `#73` CLI 参数（~2 天）> `#78` 设置面（~2 天）> `#74` 会话命令（~1 天）
> `#77` agent 重试（~1 天）> `#53` 事件面（~2 天）。

`/trust` 与 `/mcp` 的依赖**已解除**，是 K 组里最容易先落地的两条。

### 不建议做（或需先改判）

| 项 | 理由 |
|---|---|
| **#33 codemode 档** | 它补的是 #41「codemode 范式」的一档，而 #41 明确记为**范式差异不计分** ⇒ 补了也不加分，且会引入一个只有 DSL 能消费的暴露度 |
| **#79 / #80 / #81（+ #52 的 UI 面）** | 都依赖「组件模型」级改造（当前是行编辑界面）⇒ 是一个**交互面重写**项目，不是零散任务。要做应整体立项 |
| **#26 / #49 / #59** | 已裁定不采用 |
| **#29 / #41** | 无机制 / 范式差异，不计分 |

---

## 五、诚实边界

1. **本文的口径来自现场 grep**，但**未跑覆盖率脚本**（仓里没有把「81 条 → 加权」自动化的工具）
   ⇒ 数字抄自 as-built §三.2 的 2026-12-08 复算，**逐条状态已抽查 12 条**（#17/#33/#35/#52/#53/#67/#72/#75/#76/#77/#79/#80/#81），
   未逐条全查 21 条。
2. **as-built 里 §四.1 的「21 条」与 §三.2 的「🟡11 + ❌8 + ⚠2」内部一致**，但与
   「❌8 中 3 条不采用」并读时，**实际「可做的」是 🟡11 + ❌5 = 16 条**（⚠2 不计、❌里 3 条不做）。
3. **K 组的规模估算沿用 roadmap §六 的粗估**，未重新评估。
4. 本文**不提出任何新决策** —— #33 的「建议不做」与 #79/#80/#81 的「应整体立项」都是**建议**，
   需作者裁定后才进 roadmap。
