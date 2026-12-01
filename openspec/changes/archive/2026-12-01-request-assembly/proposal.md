# Proposal — Phase 2.1 请求组装（Pi #7 / #8 / #9 / #10 / #62）

## Why

今天模型的「规则输入」只有一个字符串：`AgentConfig::system_prompt`（`include/agenticdsl/pdk/chat_session.h:127`），
由 `ChatSession` 原样塞成一条 `system` 消息（`chat_session.cpp:627-629`）。由此：

| 缺口 | 现状 | 后果 |
|------|------|------|
| **不读 `AGENTS.md`**（#9） | 全仓运行时零引用（`grep AGENTS.md` 只命中注释 / 测试锚点 / 本仓自己的文档） | 项目规则永远进不了上下文 ⇒ 「改文件前先看项目规则」这条 coding agent 的基本素养不存在 |
| **system prompt 不可分段 / 不可 patch**（#8） | 单一字符串 | 改一条规则要重建整串；无法按段追踪「这条规则是谁加的」 |
| **无 `SYSTEM.md` / `APPEND_SYSTEM.md` 约定**（#10） | 只有 CLI `--system-prompt` / `--append-system-prompt`（`cli_args_parser.cpp:16-17`） | 团队无法用文件（而非命令行）固化项目级 system 约定 |
| **请求四要素缺一环**（#7） | 工具声明已下发（1.2），但 system 段是「用户手填的裸串」 | 「组装」这一层不存在 |

roadmap §四 2.1 的验收判据是**行为可观测**的：*验收任务中，模型在改文件前先读项目规则
（先调用 `read AGENTS.md`，或其内容出现在首个请求的 system 段）*。本 change 交付这条。

## What Changes

1. **新增请求组装模块**（`pdk/chat_session/src/request_assembly.{h,cpp}`）：
   - `SystemPromptSections`：`preamble / tools / rules / docs / project_context / skills / cwd`；
   - `render_system_prompt()`：按**固定顺序**渲染，空段不产生空行；
   - `SystemPromptPatch` + `apply_patch()`：按名 patch（`nullopt` = 不动，空串 = 删除该段，有值 = 替换）。
2. **上下文文件发现**（#9）：`discover_context_files()` —— 工作目录 + **祖先链**，
   每目录按 `AGENTS.override.md → AGENTS.md → AGENTS.MD → CLAUDE.md` 取**首个**（同目录替换），
   多个目录的结果按「外层 → 内层」拼接；**祖先链上界 = 最近的含 `.git` 的目录**（找不到就只用工作目录）。
3. **`SYSTEM.md` 替换 / `APPEND_SYSTEM.md` 追加**（#10）：`load_system_files()` ——
   项目级（工作目录）优先，二者**不合并**（roadmap 原文）。
4. **接进 chat 路径**：`AgentConfig` 新增 `load_context_files`（默认 `false`）与
   `context_work_dir`（空 = 当前工作目录）；`ChatSession` 在 **harness 路径**用它组装 system 消息。
   既有 `system_prompt` 语义保留：非空 ⇒ 作为 `preamble`（`--system-prompt` 的「替换」语义不变）。
5. **CLI**：新增 `--no-context-files`（关掉读取）；**CLI 默认开启**（`main.cpp` 显式设 `true`），
   `--system-prompt` 仍覆盖 preamble。
6. **`docs/security.md`**（新建，落实 #62）：写明「上下文文件不受项目信任门控」及其理由/风险边界。

## Out of Scope（登记为后续批次，不在本 change）

| 条目 | 为什么不在本批 |
|------|----------------|
| **#11 技能注入**（name/description/path + `/skill:<name>` 全文） | 需要「资源发现目录约定」+ frontmatter 解析（与 Phase 3.2 的 #56/#57 同源）；本批先把 `skills` 段留成接口占位 |
| **#12 prompt 模板在变成 user message 前展开** | 属 Phase 3.2 的 #58（command 注册与模板展开 `$1`/`$@`） |
| **#16 `context_edit`** | 需要 `SessionManager` 的新 entry 类型 + 投影语义（与 2.2 的 compaction entry 同一层），单独成批 |
| **#17 会话内 model/thinking 变更落 entry** | 同上（entry 类型）；且 thinking level 本身归 Phase 4（#45/#46） |

> 这四项**不是遗漏**：`SystemPromptSections` 里已留 `project_context` / `skills` 两段（空串 ⇒ 不渲染），
> 后续批次填内容即可，不需要改接口。

## Acceptance Criteria

- [ ] `discover_context_files()` 在工作目录有 `AGENTS.md` 时能读到它；内容出现在
      `render_system_prompt()` 的 `rules` 段 ⇒ **首个请求的 system 消息含 AGENTS.md 内容**。
- [ ] `AGENTS.override.md` 存在时**替换**同目录的 `AGENTS.md`（不同时注入两者），且**不影响**父目录。
- [ ] 祖先链生效：父目录的 `AGENTS.md` 也进入 `rules`，顺序为「外层 → 内层」。
- [ ] 祖先链**不越界**：最近含 `.git` 的目录之上的 `AGENTS.md` 不被读取。
- [ ] `--no-context-files`（或 `AgentConfig::load_context_files=false`）⇒ `rules` 段为空。
- [ ] `SYSTEM.md` 存在 ⇒ 替换 `preamble`；`APPEND_SYSTEM.md` 存在 ⇒ 追加到末尾；两者**不合并**。
- [ ] 分段 patch：`nullopt` 不动 / 空串删除 / 有值替换；`render(apply_patch(base, patch))` 与
      直接构造等价（逐字节）。
- [ ] 未信任项目下 `AGENTS.md` **仍**注入（当前无 trust 门控 ⇒ 事实成立）并在 `docs/security.md` 写明。
- [ ] 全量 `ctest -LE must_realllm` 零退化（`AgentConfig::load_context_files` 默认 `false` ⇒ 既有测试行为不变）。
