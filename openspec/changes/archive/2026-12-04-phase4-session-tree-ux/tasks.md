# 任务 — Phase 4.3 子项：会话树 UX 对齐（#71）

> **TDD 5 步**：每批次 = ① 写失败用例（RED）② 最小实现（GREEN）③ 回归 ④ 守卫补齐 ⑤ commit。
> **裁定**：`/fork` = 新会话（Pi 语义）；HF 的「会话内开分支」= `/branch`（**改名保留**）。
> **批次顺序不可换**：1 ⇒ 2 ⇒ 3 ⇒ 4（3/4 依赖 D4 的导出能力；2 依赖 1 的切枝语义）。

## Phase 1：切枝可达（**先修「说谎的输出」**）—— ✅ **2026-12-04 已实施**

- [x] T1.1 `/tree <id>` 调 `ChatSession::switch_branch_with_summary(branch_id)`
      （`pdk/chat_session/src/chat_session.cpp:1948`）⇒ **真切**（含分支摘要）
- [x] T1.2 输出与事实一致：成功 ⇒ 「switched to branch X (branch summary written, N bytes)」；
      失败 ⇒ 可读错误 ⇒ **不再出现**「声称已切但未切」
- [x] T1.3 失败原子性：分支不存在（抛异常 ⇒ catch ⇒ 可读错误）/ 摘要失败（返回 0 ⇒ **不切**）
- [x] T1.4 无参 `/tree` 行为**不变**（只渲染）
- [x] T1.5 守卫：`examples/pdk_chat_demo/tests/test_session_tree_commands.cpp` 增 5 例 ——
      ① `/tree <branch>` 后**当前分支确实改变** ② 按**节点 id** 切到「以它为祖先」的分支
      ③ 切换后**出现** `branch_summary` entry ④ 不存在的 id ⇒ 可读失败且**分支未变**
      ⑤ 当前分支 ⇒ 如实说「already on branch」⇒ 既有 2 例不回归（**7 例 / 24 断言全绿**）
- [x] T1.6 **负向探针**（临时让命令回到「只打印不切」）⇒ 新增 3 例**必失败** ⇒ 守卫承重

> **实施中发现的语义事实（已回写 design D1）**：节点 → 分支**不是** `node.branch_id`：
> ① fork 出的分支初始**没有自己的 entry** ⇒ 叶为空；② 一个 entry 可能被**多条分支**共享
> （它是它们的共同祖先）⇒ 「节点 ⇒ 分支」**可能多义**。
> ⇒ **实现改为**：**分支 id 优先**（确定性，可前缀匹配）⇒ 再按节点解析（沿叶→根链找「包含它的分支」，
> **多义时报错并列出候选分支**）⇒ 歧义时用户可用分支 id 精确指定。
> ⚠️ 该行为**比 Pi 的交互式选择器窄**（Pi 可在树里选具体分支）⇒ **如实记为降级**（批次 2 的回填
> 交互会再收窄）。

## Phase 2：回填编辑器 + 建新分支（Pi 核心交互）—— ✅ **2026-12-04 已实施**

- [x] T2.1 `/tree <user_message_id>` ⇒ 把该 user message 的文本放进**输入侧**
      （复用既有 **follow-up 队列** ⇒ `ChatSession::push_follow_up()` ⇒ **不新造通道**）
- [x] T2.2 记录 `pending_branch_from = <选中的 node_id>`（暂存态 ⇒ `ChatSession::prepare_branch_from()`）
- [x] T2.3 下一条 user 消息落盘时 ⇒ `persist_messages()` 先 `SessionManager::fork(起点)` ⇒
      该消息挂到**新分支**（`last_node_id_` 回到**分支点**）⇒ **原分支 entry 链不变**；
      轮末按投影重建上下文（被弃路径不再在上下文里）
- [x] T2.4 选中的条目**不是** user message ⇒ 不走回填（改为「切到以它为祖先的分支」）；
      `prepare_branch_from()` 对非 user 节点返回可读错误 ⇒ **零状态改动**
- [x] T2.5 守卫：① 文本出现在输入侧（follow-up 队列 = 1）+ 预备态生效 + **未提交 ⇒ 分支未变**
      ② assistant 节点**不**回填（输入侧为空、无预备态）③ 提交后**新分支出现**且
      **原分支 entry 链逐条不变** ⇒ 既有 7 例不回归（**10 例 / 37 断言全绿**）
- [x] T2.6 **负向探针**（临时让 `persist_messages` 不真的 fork）⇒ 「新分支出现」断言**必红**
      ⇒ 守卫承重（已还原）

> **实施中确定的两处语义（已回写 design D2）**：
> ① **两种动作按节点内容判定**：user 消息 ⇒ **回填 + 预备建分支**；其它 entry ⇒ **切到以它为祖先的分支**
>    （批次 1 的「按节点切」语义相应收窄为「非 user 节点」）。
> ② 树里有**两种**消息内容形态：生产路径（`persist_messages`）写 `{"role":"user","content":…}`；
>    `SessionManager::append_to_branch` 写 `{"message":…}`（**无 role**）⇒ 判定与取文本**两种都认**
>    （无 role ⇒ 视为用户输入）。

## Phase 3：`/fork` = 新会话 / `/branch` = 会话内开分支

- [x] T3.1 新增 `session/new_branch` 工具（= 现有 `SessionManager::fork()` 语义）
      ⇒ **`/branch` 命令**注册（`commands/branch_command.cpp`）
      - ⚠️ 工具名**不能**用 `session/branch`：该名已被 legacy `infra.session` 插件
        （`pdk/session_agent/src/pdk_entry.cpp:103`，操作它自己的 `SessionStore`）占用
        ⇒ `ToolRegistry::register_tool_function` 抛 `already registered` ⇒ demo 启动即 terminate
        （2026-12-04 实测：`test_pdk_chat_demo_modes` / `test_pdk_chat_demo_cli_args` 红）
- [x] T3.2 `session/fork` 工具语义**改为「新会话」**（**破坏性语义变更** ⇒ 命令帮助 + RPC 文档显式标注）
      - 新增 `SessionManager::export_branch_from(branch_id, from_node_id, new_session_id)`
        （`O_EXCL` 不覆盖；导出集根节点 parent 置空 ⇒ 新会话自洽）+ `make_exported_session_id()`
- [x] T3.3 RPC `fork` 方法同步为新会话语义 + 新增 `branch` 方法（`rpc_handler.cpp`，`is_queued_method` 同步）
- [x] T3.4 守卫：① `/fork` ⇒ **新会话 id** + 原会话文件不变 ② `/branch` ⇒ 同会话新分支 + **无新会话文件**
      ③ 两个命令**名字不同**（`/fork` 与 `/branch` 并存）
      ④ 工具名与 legacy 插件**不冲突**（先注册 `session/branch` 再注册我们的工具 ⇒ `REQUIRE_NOTHROW`）
      ⑤ RPC 面 `fork` / `branch` **都被路由**（未装配 coordinator ⇒ `not_initialized`，
         而 `no_such_method` ⇒ `unknown_method` 反证）
- [x] T3.5 **负向探针**（3 次，全部必红）：① `/fork` 退回会话内 `fork()` ⇒ 原会话文件被改（红）
      ② `/branch` 换成 `export_branch_from` ⇒ 多出新会话文件（红）③ 摘掉 RPC `branch` 路由 ⇒ `unknown_method`（红）

> **实施记录（2026-12-04）**：`test_session_tree_commands` 10 → **14 例 / 58 断言**；
> `test_pdk_chat_demo_rpc_commands` +1 例。命令/工具/RPC 三层语义落地。
> **显式超出本阶段**：CLI flag `--fork`（`cli_args_parser.cpp:32` 的描述仍是旧语义
> 「fork a new branch」，且**该 flag 当前只校验节点存在、并不真的 fork**）⇒ 归
> `session-tree-tui` Wave 2（仍 OPEN，见下方「不做」段）；本阶段不修，避免 CLI 行为变更混入。

## Phase 4：`/clone` 只拷 active branch

- [x] T4.1 `SessionManager::export_branch_to_session(branch_id, new_session_id)`
      ⇒ 按**链重写**（叶→根，保留 parentId）⇒ **只含该分支**的 entry
      ⇒ **不用**整文件复制（= `export_branch_from(branch_id, "" /*from*/, id)` 的薄封装）
- [x] T4.2 `/clone` ⇒ 导出**当前 active branch**（`branch_id` 参数可覆盖）；`/fork`（新会话）复用同一能力
- [x] T4.3 导出失败（目标已存在 / 写失败）⇒ **不覆盖**既有会话 + 可读错误（本期**不做** force）
- [x] T4.4 守卫：① 克隆后新会话**只含** active branch 的 entry（另一分支的 entry 不在）
      ② 父子关系保持 ③ 目标已存在 ⇒ 不覆盖 + 可读错误
      - ② 的口径：**不能靠「parent 全清空」蒙混** ⇒ 显式断言「链存在」+
        assistant entry 的 parent == fork 节点 id
- [x] T4.5 **负向探针**（2 次，全部必红）：① `/clone` 退回整文件复制 ⇒ 「只含 active branch」红
      ② 导出改 `O_TRUNC`（覆盖写）⇒ 「目标已存在不覆盖」红

> **实施记录（2026-12-04）**：`test_session_tree_commands` 14 → **16 例 / 80 断言**。
> **顺带修的真缺陷**：`ToolCoordinator::execute` 返回的 `r.data` 是**整个工具返回体**
> （`{"ok":true,"data":{…}}`）⇒ `/fork`/`/branch`/`/clone` 此前从**顶层**读
> `session_id`/`branch_id`/`entries`，**永远拿到空串/0**（`/fork` 早就打印过空 id，
> 只是没有断言）。三处命令统一改为先取 `data` 子对象 ⇒ 守卫断言真实 id（`Cloned branch branch_1 (2 entries)`）。

## Phase 5：收口

- [x] T5.1 门禁：core `ctest -LE must_realllm -j1 -E test_skill_interpreter`（**既有 310 不回归**）
      + examples `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm`（44/44）
- [x] T5.2 `openspec validate 2026-12-04-phase4-session-tree-ux --strict` **实跑** ⇒ 归档（`git add -f`）
- [x] T5.3 as-built **§三.2 逐条矩阵**更新（#71 🟡→✅ + 证据）+ §三 复算（分母 71）+ §四.1 缺口归属
- [x] T5.4 improvement `session-tree-commands` 的 Status 订正（Pattern #10：🔴 OPEN → 🟡 PARTIAL
      「命令已 ship，语义未对齐」+ 指向本 change）⇒ `gen-improvement-index.py` + `docs/active-status.md`
      + roadmap §六/§十
- [x] T5.5 commit（带 `[Reverse Indicator]`）⇒ **push 等作者确认**

## 遗留（**不在本 change 范围**）

- **交互式 TUI 选择器**（Pi 的 `/tree` 是选择器）⇒ 本期用**参数式**（`/tree <id>` + 文本渲染）
  ⇒ **降级**，选择器留后续（ANSI 渲染器已有 ⇒ 未来可接）。
- **CLI flag**（Pi 的 `--fork` / `--session`）⇒ 属 `session-tree-tui` Wave 2（CLI flag 子集），仍 OPEN。
- **`session-tree-tui` 的错误阻塞**：其 blocked-by 已订正为单依赖（`cli-args-cxxopts`）⇒ 属 Wave 2。
- **存储层**：append-only 树 / entry 形态 / `context_edit` / `branch_summary` **不改**（已对齐）。
- **`/fork` 的破坏性语义变更**对既有调用方（RPC `fork`）的影响 ⇒ **不提供**旧语义别名
  （旧语义由 `/branch` 承担）⇒ 变更说明写进命令帮助与 RPC 文档。

> **收口记录（2026-12-04）**：4 个批次全部 ship（`84c52c2` 批次 1 / `1be6a14` 批次 2 /
> `547a867` 批次 3 / `77d3182` 批次 4）。守卫 `test_session_tree_commands` 2 → **16 例 / 80 断言**，
> 负向探针 **5 次**全部验证（`/tree` 不切枝 · `persist_messages` 不 fork · `/fork` 退回会话内 ·
> `/clone` 整文件复制 · 导出覆盖写）。基线：core **310/310**、examples **44/44**、`adr_lint` ✓、
> `docs_drift_audit` **0 DRIFT**、`gen-improvement-index --check` ✓。
> **现状影响**：baseline #71 🟡 → **✅** ⇒ as-built §三 复算 **54 ✅ / 5 🟡 / 10 ❌ / 2 ⚠ = 56.5/71 = 79.6%**、
> **O1 = 54**（Phase 3 出口判定不变）。
