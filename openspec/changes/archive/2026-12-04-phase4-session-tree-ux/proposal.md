# 提案 — Phase 4.3 子项：会话树 UX 对齐（baseline **#71**）

## Why

**机制层已对齐，交互层（命令语义）没对齐。** 复审（`docs/research/2026-12-03-pi-gap-reaudit.md` 的后续
专项检查）发现 Pi 的 **tree UX** 此前**不在 baseline 70 条里** ⇒ 覆盖率口径**看不到**这块缺口；
作者 2026-12-04 裁定**补 1 条（#71）** 并**立本 change**。

**存储层 ✅（已对齐）**：`SessionManager` 的 append-only JSONL 树（#14）+ active branch 重建上下文（#15）
+ `context_edit`（#16）+ `branch_summary` entry 与 `switch_branch_with_summary()`（#28）。

**命令层 ❌ 三处语义不符（Pi 语义 → HF 现状）**：

| Pi 语义 | HF 现状 | 证据 |
|---------|---------|------|
| `/tree` 在**当前会话文件内**移动；选中一条 **user message** ⇒ 把它的文本**放回编辑器**；编辑并提交 ⇒ **创建另一条分支** | `/tree`（无参）只**渲染 ANSI 树**；`/tree <id>` 打印「switched to leaf <id>」但 `(void)match;` ⇒ **并未切枝** | `examples/pdk_chat_demo/commands/tree_command.cpp`（commit `251a2b1`，标题即「**read-only** APIs」） |
| （隐含）换枝 MUST 真的换枝（并可附分支摘要） | `switch_branch_with_summary()` **零调用方**；`SessionManager::switch_branch` 只被它调用 ⇒ **换枝路径用户不可达** | `pdk/chat_session/src/chat_session.cpp:1948,1994` |
| `/fork` = 从较早的 user message **创建一个新会话** | `/fork` → `session/fork` → `SessionManager::fork()` = **当前会话内新开分支** | `examples/pdk_chat_demo/tools/session_fork.cpp:38` |
| `/clone` = 复制 **active branch** 到新会话 | `session/clone` → `fs::copy_file` **整文件复制**（含其它分支） | `examples/pdk_chat_demo/tools/session_clone.cpp` |

**另外**：`session-tree-commands` 提案的 Status 仍写「🔴 OPEN（真待 ship）」（2026-10-15 的判定），
而代码已在 `251a2b1` 落地 ⇒ **提案状态与事实不同步**（Pattern #10 漂移），本 change 一并订正。

## What Changes

1. **`/tree <id>` 必须真切枝**：调用 `ChatSession::switch_branch_with_summary()`（换枝 + 分支摘要）
   ⇒ 换枝从**不可达**变**可达**；**输出必须与事实一致**（不得再出现「声称已切但没切」）。
2. **`/tree` 的 Pi 核心交互**：选中一条 **user message** ⇒ 把它的文本**放回编辑器**（输入侧），
   用户编辑并提交 ⇒ **创建另一条分支**（不破坏原分支）。
   ⚠️ 本仓已有「把文本放进输入侧」的通道（`steering_queue_` / follow-up 队列）⇒ 复用，不新造。
3. **`/fork` 对齐 Pi = 创建新会话**（**作者 2026-12-04 裁定**）：从较早的 user message 派生一个**新会话**
   （原会话不变）。HF 现有的「会话内新开分支」能力**保留但改名**（如 `/branch`）⇒ 两者语义不再混淆。
4. **`/clone` 只拷 active branch**（Pi 语义）：新会话文件**只含**当前 active branch 的 entry 链
   （不是整文件复制）。
5. **提案状态订正**（Pattern #10 hygiene）：`session-tree-commands` 的 Status 改为「🟡 PARTIAL
   （命令已 ship，但语义差距未对齐）」并指向本 change。

## Non-goals

- **不做** CLI flag（Pi 的 `--fork` / `--session`）⇒ 属 `session-tree-tui` Wave 2（CLI flag 子集），仍 OPEN。
- **不改**存储层（append-only 树 / 分支 / entry 形态）⇒ 已对齐，不动。
- **不做**交互式 TUI 选择器（Pi 的 `/tree` 是选择器）⇒ 本期用**参数式**（`/tree <id>`）+ 文本渲染，
  选择器留后续（**如实记为降级**）。
- **不改** ADR-0033（会话层次）/ ADR-0070（`DECLARE_COMMAND`）。

## Acceptance

- `/tree <id>` 之后**当前分支确实改变**（可机判：切后再渲染树，路径不同）⇒ 不再有「声称已切未切」；
- 换枝时**分支摘要**被写入（`branch_summary` entry 出现）⇒ `switch_branch_with_summary()` 有真实调用方；
- `/tree <user_message_id>` 把该 user message 的文本**放进输入侧**（可机判：输入队列可见），
  提交后**新分支**出现且**原分支不变**；
- `/fork` 产生**新会话 id**（原会话文件不变）；`/branch`（改名后）产生**同会话内的新分支**；
- `/clone` 的新会话**只含** active branch 的 entry（不含其它分支的 entry）；
- 既有 `/tree`（无参）渲染行为**不变**；既有守卫零回归。

## Capabilities

- 会话树可真正操作（切枝 / 回填编辑 / 分支派生）；命令语义与 Pi 一致（避免同名不同义）。

## Impact

- **改动面**：`examples/pdk_chat_demo/commands/{tree,fork,clone}_command.{h,cpp}` ·
  `examples/pdk_chat_demo/tools/session_{fork,clone}.cpp` · `pdk/chat_session/src/chat_session.cpp`
  （暴露「切枝 + 回填输入」入口）· `src/core/session_manager.{h,cpp}`（只拷 active branch 的新会话导出）。
- **风险**：① 切枝会**改写当前上下文**（active branch 变）⇒ 必须与摘要写入同事务语义，
  失败时不得半切；② 「回填编辑器」要接**输入侧队列**（steering / follow-up）⇒ 语义区别要说清；
  ③ `/fork` 改语义后**旧脚本的预期会变** ⇒ 改名保留旧能力（`/branch`）并写进命令帮助。
- **估时**：≈2 天（roadmap 4.3 子项），分 4 个 TDD 批次。
- **依赖**：无（存储层已 ship）。⚠️ **不**依赖 4.3 的 D4（安全默认）—— 但 4.3 整体仍受其约束。
