# 设计 — Phase 4.3 子项：会话树 UX 对齐（#71）

> **裁定（作者 2026-12-04）**：`/fork` **对齐 Pi = 创建新会话**；HF 现有的「会话内新开分支」能力
> **保留并改名**（`/branch`）⇒ 同名不同义的隐患消除。
> **已核实事实**：`/tree` 只渲染不切（`commands/tree_command.cpp` 的 `(void)match;`）·
> `switch_branch_with_summary()` **零调用方**（`chat_session.cpp:1948`）·
> `SessionManager::switch_branch` 只被它调用（`chat_session.cpp:1994`）·
> `session/fork` 走 `SessionManager::fork()`（`tools/session_fork.cpp:38`）·
> `session/clone` 走 `fs::copy_file` 整文件复制（`tools/session_clone.cpp`）。

---

## D1. `/tree <id>`：真切枝（**先修「说谎的输出」**）

现状：`/tree <id>` 找到节点后打印「switched to leaf <id>」而**没有切**（`(void)match;`）。

⇒ **改为**：调 `ChatSession::switch_branch_with_summary(branch_id)`
（`chat_session.cpp:1948`）⇒ 它内部 = 写 `branch_summary` entry + `session_manager_->switch_branch(branch_id)`
（`:1994`）⇒ **换枝 + 摘要**一次完成，且**失败即抛**（不存在则 `switch_branch` 抛）⇒ **不会半切**。

⚠️ **输出必须与事实一致**：成功 ⇒ 打印「已切到分支 X（含摘要）」；失败 ⇒ 打印可读错误。
⇒ **不再允许**「打印已切但实际没切」。

⚠️ **无参 `/tree` 行为不变**（只渲染 ANSI 树）⇒ 零回归。

## D2. `/tree` 的 Pi 核心交互：user message **回填编辑器** ⇒ 编辑提交 ⇒ **建新分支**

Pi 的 `/tree` 选中一条 **user message** ⇒ 把它的**文本放回编辑器**；用户编辑后提交 ⇒ **创建另一条分支**
（`sessions.md:46`：*"select a user message to put its text back in the editor. Edit and submit it to
create another branch"*）。

**本仓的对应通道**：输入侧有**两个队列** —— `steering_queue_`（当前 run 内 turn 边界注入）与
`follow_up_queue_`（下一次 run）。回填「给用户编辑」的语义 ⇒ **不是** turn 内注入 ⇒
⇒ **回填到 follow-up 队列**（下一次 run 的首条 user 消息）⇒ 语义 = 「编辑器里已有草稿」。

**分支创建**：用户在回填文本上编辑后提交 ⇒ 这条新 user 消息应落在**新分支**上（而非当前分支）⇒
需要一个「**待建分支**」的暂存态：回填时记录 `pending_branch_from = <选中的 node_id>`；
下一条 user 消息提交时 ⇒ 先 `SessionManager::fork(pending_branch_from, "<新分支名>")`
⇒ 再把该消息挂到新分支 ⇒ **原分支不变**（Pi 语义）。

⚠️ **交互式选择器不做**（Pi 的 `/tree` 是 TUI 选择器）⇒ 本期用**参数式**
（`/tree <id>` 选中 + 回填）⇒ **如实记为降级**；选择器留后续（渲染器已有 ANSI 树 ⇒ 未来可接）。

## D3. `/fork` = 新会话；`/branch` = 会话内开分支（**两者分开**）

| 命令 | 语义 | 落点 |
|------|------|------|
| `/fork [node_id]` | 从较早的 user message 派生**新会话**（原会话文件**不变**） | 新增「导出 active/指定分支为新会话文件」能力（见 D4） |
| `/branch [node_id]` | 当前会话内**新开分支**（HF 现有 `session/fork` 工具的语义） | 现有 `SessionManager::fork()` ⇒ **命令改名**，工具名同步（`session/fork` → `session/branch`） |

⇒ **兼容性**：现有 `session/fork` **工具**被别的调用方使用（`rpc_handler.cpp:323` 的 RPC `fork` 方法）
⇒ 工具**改名**会波及 RPC ⇒ 决策：
- **工具改名 + RPC 保持 `fork` 语义 = 新会话**（RPC `fork` 也随之变成 Pi 语义）⇒ 语义一致但**破坏既有行为**；
- **工具新增 `session/branch`，保留 `session/fork` 作为别名** ⇒ 零破坏，但两个名字都留 ⇒ 歧义仍在。

⚠️ **决策**：**新增 `session/branch`（会话内开分支），把 `session/fork` 的语义改为「新会话」**，
并同步 RPC `fork` 方法为新会话语义；`/branch` 命令与 `session/branch` 工具提供会话内开分支。
⇒ 语义与 Pi 一致（`fork` = 新会话），**代价**：既有 `fork` 调用方的语义变化 ⇒ 在命令帮助与
RPC 文档里**显式标注**（⚠️ 这是**破坏性语义变更**，须在 change 的「影响」段写明）。

## D4. 「导出分支为新会话」的**唯一实现**（`/fork` 与 `/clone` 共用）

现状 `session/clone` = `fs::copy_file` **整文件**复制 ⇒ 含其它分支的 entry。

⇒ **新能力**：`SessionManager::export_branch_to_session(branch_id, new_session_id)`
⇒ 遍历**该分支的 entry 链**（叶 → 根，保留 parentId 关系）⇒ 写入**新会话文件**
⇒ **只含该分支的 entry**（其它分支不出现）⇒ `/clone`（Pi：拷 active branch）与
`/fork`（Pi：从较早 user message 派生新会话）**共用它**：
- `/clone` ⇒ 导出**当前 active branch**；
- `/fork <node_id>` ⇒ 从该 node **向后**（该节点之后的链）导出为新会话 —— ⚠️ Pi 的语义是
  「从较早的 user message **创建新会话**」，即**以该消息为起点的新分支** ⇒ 实现 = 在**新会话**里
  以该 node 为 parent 建一条新链。

⚠️ **不**用整文件复制（会把无关分支带过去）⇒ **不**做「复制文件再裁剪」（复杂 + 易错）⇒
**按链重写**（顺序 = 叶→根，parentId 保持）。

## D5. 失败与原子性

| 动作 | 失败模式 | 处置 |
|------|----------|------|
| 切枝 | 分支不存在 / 摘要失败 | **不切**（`switch_branch_with_summary` 内部先摘要后切 ⇒ 失败即抛）⇒ 可读错误 |
| 回填 | 无效 node id / 该 node 不是 user message | 拒绝 + 可读错误（**不**回填） |
| 建分支 | 提交时无 `pending_branch_from` | 正常提交到当前分支（**不**报错） |
| 导出新会话 | 目标文件已存在 / 写失败 | **不覆盖**既有会话（除显式 `--force`？）⇒ 可读错误；本期**不做** force |

## D6. 兼容与守卫纪律

| 纪律 | 落地 |
|------|------|
| 无参 `/tree` 行为不变 | 只渲染 ⇒ 既有守卫零回归 |
| 输出与事实一致 | 「已切」类文案 MUST 由**真实动作**产生（守卫：断言分支确实变了） |
| 存储层不动 | append-only 树 / entry 形态 / `context_edit` / `branch_summary` **不改** |
| 不新造输入通道 | 回填复用既有 **follow-up 队列**（`chat_session.cpp` 的 `follow_up_queue_`） |
| 提案状态订正 | `session-tree-commands` Status ⇒ 「🟡 PARTIAL（命令已 ship，语义未对齐）」+ 指向本 change |

## D7. 与其它 Phase 4 小节的关系

- **4.3 主体**（信任 / 审批 / UX）**依赖 D4 签批**（安全默认）；本子项**不依赖 D4**
  ⇒ **可与 4.3 主体并行**（但同属 4.3 ⇒ 建议排在 4.3 主体之后、4.4 之前）。
- **不**与 4.1 MCP / 4.2 模型元数据冲突（无共享改动面）。

## D8. 落地顺序（4 个 TDD 批次）

1. **切枝可达**：`/tree <id>` 真切 + 接 `switch_branch_with_summary()` + 输出与事实一致
2. **回填 + 建分支**：`/tree <user_msg_id>` ⇒ 文本进 follow-up 队列 + `pending_branch_from` 暂存
   ⇒ 下一条 user 消息落**新分支**（原分支不变）
3. **`/fork` = 新会话 + `/branch` = 会话内开分支** + 工具改名 + RPC 语义同步
4. **`/clone` 只拷 active branch**：`export_branch_to_session()` + 两者共用

⚠️ 顺序：1 ⇒ 2 ⇒ 3 ⇒ 4（3/4 都依赖 D4 的导出能力；2 依赖 1 的切枝语义）。
