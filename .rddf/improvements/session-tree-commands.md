# session-tree-commands

**优先级**: P2 | **来源**: layer-based-missing-capabilities-analysis.md §八 L4-6（Wave 1 拆分 — slash 命令主体）
**阶段**: wave-1 | **分类**: demo-chat-v2
**类型**: feature
**主题**: PlanExecute循环

> **Wave 拆分说明**: 本提案是原 `session-tree-tui`（improvements/session-tree-tui.md）的 Wave 1 拆分。
> 原提案拆分为：(Wave 1) 本提案 slash 命令主体 + (Wave 2) `session-tree-cli-flags` CLI flag 子集。
> 拆分理由：session-manager-jsonl ✅ ship（2026-08-04 + v2 2026-08-05）+ adr-0070 ✅ ship（2026-08-04）已解锁 slash 命令主体；CLI flag 子集仍依赖 cli-args-cxxopts（延迟中）。

## Status: ✅ SHIPPED（2026-12-04，change `2026-12-04-phase4-session-tree-ux` 归档）

> **2026-12-04 收口**：Wave 1 主体（`/tree` / `/fork` / `/clone`）的**语义已对齐 Pi** ⇒ 本提案关闭。
> - `/tree <id>` **真切枝**（接 `ChatSession::switch_branch_with_summary()`；此前 `(void)match;` ⇒ 该方法零调用方）；
>   `/tree <user msg>` **回填 follow-up**，并由下一轮首条 user 消息触发建分支
> - `/fork` = **派生新会话**（Pi 语义，`SessionManager::export_branch_from`）；
>   会话内开分支改名 **`/branch`**（`session/new_branch` 工具，旧能力保留）
> - `/clone` = **只拷 active branch**（`SessionManager::export_branch_to_session`，此前整文件复制）
> - RPC 面同步：`fork` = 新会话 + 新增 `branch` 方法
> - 守卫：`test_session_tree_commands`（16 例 / 80 断言，含 5 次负向探针）
> **残余（不属本提案）**：交互式**选择器** 与 CLI `--fork` ⇒ `session-tree-tui`（Wave 2，仍 OPEN）。

> **2026-12-04 订正（Pattern #10 hygiene）**：本 Status 原写「🔴 OPEN（2026-10-15 audit，真待 ship）」，
> 但**代码已落地**（commit `251a2b1`「feat(session-tree): /tree /fork /clone DECLARE_COMMAND +
> SessionManager read-only APIs + ANSI tree renderer」）：三个命令已注册
> （`examples/pdk_chat_demo/main.cpp:812-814`）+ 两个工具（`tools/session_fork.cpp` /
> `tools/session_clone.cpp`）+ ANSI 渲染器（`examples/pdk_chat_demo/tui/tree_renderer.cpp`）
> + 守卫（`examples/pdk_chat_demo/tests/test_session_tree_commands.cpp`）。
> **但语义与 Pi 不对齐** ⇒ 状态由 🔴 OPEN 改记 **🟡 PARTIAL**：
> `/tree <id>` 只打印「switched to leaf」**但未切枝**（`commands/tree_command.cpp` 的 `(void)match;`）
> ⇒ `switch_branch_with_summary()` **零调用方** ⇒ 换枝**用户不可达**；
> `/fork` = 会话内新开分支（Pi = **新会话**）；`/clone` = 整文件复制（Pi = 只拷 **active branch**）。
> ⇒ 差距与计划见新 change **`2026-12-04-phase4-session-tree-ux`**（Phase 4.3 子项，
> **作者 2026-12-04 裁定**：`/fork` 对齐 Pi = 新会话，HF 的会话内开分支改名 `/branch` 保留）；
> 该差距同时登记为 **baseline #71「会话树 UX」**（口径分母 70 → 71）。

**Status 段补全** (per Pattern #10 hygiene):

**5-维判定**:
- 维度 1 self-declared: header 无 SUPERSEDED, 无 status
- 维度 2 archive: ❌ (本提案为 Wave 1 拆分, 历史 plan, 未 ship)
- 维度 3 commit: ✅ commit `d141e0e` 2026-10-15 (chore(cleanup): close stuck rddf-session + annotate historical session-tree-commands plan) — 是治理 cleanup, 不是 ship
- 维度 4 ADR: 关联 ADR-0033 (session 层次) ✅ Approved + ADR-0070 (DECLARE_COMMAND) ✅ Approved
- 维度 5 fallback: Wave 1 主体依赖 session-manager-jsonl + adr-0070 已 ship, 但本提案仍待 ship

**判定依据**:
- 本提案是 Wave 1 拆分 (slash 命令主体: /tree + /fork + /clone 三个 UI/治理命令)
- Wave 2 子集 (CLI flags) 依赖 cli-args-cxxopts, 当前仍在延迟
- effort 估: 2-3 day (3 命令 + DECLARE_COMMAND 注册 + 测试 + 集成)
- 历史 session-tree-commands plan 已 stuck, 需 rdd-arch 重新激活

**判定结论**: 🔴 OPEN (真待 ship, 依赖 cli-args-cxxopts 或先 ship Wave 1 主体)

**Pattern 沉淀**: session-tree-commands 与 session-tree-tui 是 Wave 1 / Wave 2 拆分对, 头注已说明拆分逻辑. cli-args-cxxopts 阻塞 Wave 2, Wave 1 可独立 ship.

## 架构依据

- ADR-0033 三层 Session 执行模型已 ship，session-manager-jsonl (v1+v2) 提供完整树状存储与 fork / switch_branch / append_to_branch / build_context API。
- pi-agent 会话树导航（§三 P0.1/P0.3）的核心闭环：存储（session-manager-jsonl）→ 命令层（adr-0070 DECLARE_COMMAND）→ 用户交互（本提案）。
- adr-0070 已 ship ICommandRegistry + DECLARE_COMMAND + `/compact` 委托治理路径示范，本提案扩展 `/tree` `/fork` `/clone` 三个纯 UI / 治理命令。

## 范围

- **In Scope**:
  - `/tree` 会话树 TUI 渲染（branch 缩进树 + 当前 leaf 高亮，从 SessionManager 只读构建）
  - `/fork` slash 命令：从当前节点 fork 新 branch 并切换（调用 SessionManager::fork）
  - `/clone` slash 命令：从指定 branch 节点克隆整个会话（深拷贝 + 新 session_id）
  - 树节点导航（用户输入 `/tree <id>` 切换当前 leaf 指针至指定节点）
  - 全部命令经 DECLARE_COMMAND 注册，main.cpp 零 hardcode
- **Out of Scope**:
  - `--fork <id>` / `--name` 启动 CLI flag（→ session-tree-cli-flags，Wave 2）
  - SessionManager 存储实现（已 ship）
  - 树合并/变基（无需求）
  - Web UI

## 关键场景

- GIVEN 含 3 个 branch 的会话，WHEN 用户输入 `/tree`，THEN 渲染缩进树（当前 leaf 高亮），数据来自 SessionManager 内存索引（O(1) 查询）。
- GIVEN 会话任意节点（当前 leaf 或历史节点），WHEN `/fork [node_id]`，THEN 从指定节点 fork 新 branch 并切换到新 branch；新 branch JSONL 持久化可恢复。
- GIVEN 当前会话，WHEN `/clone [branch_id]`，THEN 深拷贝整个 branch 至新 session_id，原 session 不受影响。
- GIVEN 树中某节点，WHEN `/tree <node_id>`，THEN 切换当前 leaf 指针至该节点，后续 LLM 调用从该节点上下文重建。
- GIVEN 输入 `/fork`（无参数），WHEN 当前 leaf 节点，THEN 从该节点 fork 并自动切换。

## 技术约束

- MUST slash 命令经 DECLARE_COMMAND/CommandRegistry（adr-0070）注册，禁止 main.cpp hardcode。
- MUST 树渲染只读 SessionManager（渲染与存储解耦，SessionManager 不感知 TUI）。
- MUST `/fork` `/clone` 调用经 ToolCoordinator 治理路径（layer check + ApprovalHandler，参考 adr-0070 `/compact` 模式）。
- SHOULD TUI 输出宽度自适应（窄终端降级为列表，避免折行）。
- SHOULD `/tree` 命令无破坏性副作用（只读查询）。
- MUST NOT 修改 SessionManager 公开 API 签名（v1 24 cases 已 ship 验证契约稳定）。

## 验收标准

- `/tree` `/fork` `/clone` `/tree <id>` 四条命令 E2E 测试通过（mock 模式 + 重启恢复）。
- `grep -n '"/tree\|"/fork\|"/clone' examples/pdk_chat_demo/main.cpp` 无 hardcode 分支。
- 命令经 ToolCoordinator 治理路径（test 含 layer check 验证）。
- TUI 窄终端降级测试（终端宽度 40 列 vs 120 列）。
- ctest 全量零回归（除 pre-existing `test_cost_tracking_decorator`）。
- 公开 API 签名零变化（grep `SessionManager::fork` 签名一致）。