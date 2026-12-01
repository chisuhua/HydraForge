# Tasks — Phase 2.1 尾巴

> TDD；门禁 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`。

## Task 1 — 技能注入（#11）

- [x] 1.1 `discover_skills()` / `render_skills_section()`（两级目录 + 项目覆盖 + frontmatter 解析）
- [x] 1.2 接进 `assemble_chat_system_prompt()`（`load_context_files` 门控）
- [x] 1.3 用例：发现 / 覆盖 / 只注入元数据 / 开关关闭不注入

## Task 2 — prompt 模板（#12）

- [x] 2.1 `discover_prompt_templates()` / `expand_prompt_template()`
- [x] 2.2 `ChatSession::chat()` 入口展开（user message 构造之前）
- [x] 2.3 demo：未知命令分支先试模板（命中则交给 chat）
- [x] 2.4 用例：展开 `$ARGUMENTS` / 无占位符追加 / 未命中 `nullopt`

## Task 3 — `context_edit`（#16）

- [x] 3.1 `SessionManager::project_context_entries()`（带 entry id 的投影）
- [x] 3.2 `ChatSession::history_entry_ids()` / `edit_context()`
- [x] 3.3 用例：改投影不改原始 entry / `nullopt` 丢弃 / 未知 id 拒绝

## Task 4 — 模型变更 entry（#17）

- [x] 4.1 `AgentHarness::set_model()` + `ChatSession::set_model()`
- [x] 4.2 用例：落 `model_change` entry / 下一轮请求用新模型 / 不进上下文

## Task 5 — 收口

- [x] 5.1 全量门禁 + 5 守卫
- [x] 5.2 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二.5 + 覆盖率表
- [x] 5.3 improvement `## Status` + `gen-improvement-index.py`
- [x] 5.4 commit（`[Reverse Indicator]`）+ 归档（`git add -f`）
- [x] 5.5 `docs/active-status.md` 登记
