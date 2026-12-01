# Tasks — Phase 2.1 请求组装

> TDD 5 步；门禁 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`。

## Task 1 — 分段 + 渲染 + patch（RED → GREEN）

- [x] 1.1 RED：用例 1–2（渲染顺序 / 空段跳过 / patch 三态 / 渲染等价）
- [x] 1.2 GREEN：`pdk/chat_session/src/request_assembly.{h,cpp}` 的
      `SystemPromptSections` / `render_system_prompt` / `SystemPromptPatch` / `apply_patch`
- [x] 1.3 校验：`ctest -R test_pdk_chat_session_request_assembly`

## Task 2 — 上下文文件发现

- [x] 2.1 RED：用例 3–7（单目录 / override 替换 / 祖先链顺序 / git-root 上界 / 关掉）
- [x] 2.2 GREEN：`discover_context_files()`（每目录首个 + 外层→内层 + `.git` 上界 + 读不到就跳过）
- [x] 2.3 校验：同上

## Task 3 — SYSTEM.md / APPEND_SYSTEM.md + 一站式组装

- [x] 3.1 RED：用例 8–9（替换 / 追加 / 同时生效；`assemble_chat_system_prompt` 端到端）
- [x] 3.2 GREEN：`load_system_files()` + `assemble_chat_system_prompt()`
- [x] 3.3 校验：同上

## Task 4 — 接进 chat 路径 + CLI

- [x] 4.1 RED：用例 10（`AgentConfig::load_context_files` 默认 `false`）
- [x] 4.2 GREEN：`AgentConfig` 加 `load_context_files` / `context_work_dir`；
      `ChatSession` 的 harness 分支用 `assemble_chat_system_prompt` 组装 system 消息
- [x] 4.3 `cli_args_parser.{h,cpp}` 加 `--no-context-files`（flag）+ `main.cpp` 默认开启
- [x] 4.4 校验：`ctest -R "test_pdk_chat_session|test_cli_flags|test_agent_harness"`

## Task 5 — 文档 + 全量门禁 + 归档

- [x] 5.1 新建 `docs/security.md`：上下文文件不受信任门控（#62）+ 风险边界
- [x] 5.2 全量 `ctest -LE must_realllm -j2 -E test_skill_interpreter --timeout 200` 全绿
- [x] 5.3 5 个守卫全绿
- [x] 5.4 文档同步：as-built §二.2 / §三 覆盖率 / §四；baseline §三.1 实测表；roadmap §四 2.1 + §十；
      improvement `coding-agent-context-assembly` 的 `## Status`
- [x] 5.5 commit（带 `[Reverse Indicator]`）
- [x] 5.6 归档（`git mv` + `git add -f`）+ `docs/active-status.md` 登记
