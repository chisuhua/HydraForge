# code-review-run-skill Specification

## Purpose
TBD - created by archiving change code-review-run-skill-integration. Update Purpose after archive.
## Requirements
### Requirement: code-review-run skill 可由 SkillInterpreter 加载

系统 SHALL 提供 C++ 集成入口，使用 `SkillInterpreter::run()` 加载 `examples/pdk_chat_demo/skills/code-review-run.skill.md`，并使用既有 `default_skill_capability()`。skill 文件 SHALL 使用 V1 解释器支持的语法（顶层 `call_tool(...)` 语句；不依赖赋值式 RHS 工具调用与 args 注入）。

#### Scenario: skill 文件成功加载并返回结果
- **WHEN** 在 mock-only ToolRegistry 中注册 `fs.read` 与 `code_review/run`，然后调用 `run(skill_path, default_skill_capability())`
- **THEN** SkillResult SHALL 成功，output SHALL 等于最后一次 `call_tool("code_review/run", ...)` 的 mock 返回值，且 child_exit_status 为正常退出；mock registry SHALL 记录到恰好两次工具调用

#### Scenario: skill 文件缺失
- **WHEN** 调用 `run()` 时传入不存在的 `.skill.md` 路径
- **THEN** SkillResult SHALL `success=false` 且 `error_code=InvalidArg`，stderr_content SHALL 非空；不得 Crash

### Requirement: 工具 capability 边界保持 fail-closed（父进程拒绝非致命）

系统 SHALL 通过既有 capability 白名单限制 skill 工具调用，只允许 `fs.read` 与 `code_review/run`，不得在本 change 扩大默认白名单。父进程拒绝为**非致命**：子进程记录 `<tool>_error` 后继续，SkillResult.success 仍为 true；测试 SHALL 断言"未授权工具实现未被执行"（mock registry.calls 中不包含该工具）而非断言 SkillResult.success=false。

#### Scenario: 未授权工具被拒绝（顶层 call_tool 形式）
- **WHEN** 测试自写的临时 fixture skill 文件包含顶层 `call_tool("shell/exec", {"cmd": "ls"})`（该工具不在 `default_skill_capability().allowed_tools` 白白中）
- **THEN** SkillResult.success 为 true（拒绝非致命），stderr_content SHALL 含诊断信息，且 mock ToolRegistry 中 `shell/exec` 的调用计数为 0（未被实际执行）

### Requirement: 集成示例和回归测试可构建

系统 SHALL 在启用 examples 构建选项时注册 C++ demo 和 Catch2 集成测试。测试与 demo 二进制 MUST 在 main 入口分发 `--skill-child` 给 `skill_child_main`（参照 `examples/pdk_chat_demo/main.cpp:108` 与 `tests/main_skill_test_runner.cpp`），否则 `run()` 的 posix_spawn 子进程无法进入解释器主循环。

#### Scenario: examples 模式构建
- **WHEN** 执行 `cmake -S . -B build-u2 -DAGENTICDSL_BUILD_EXAMPLES=ON -DAGENTICDSL_BUILD_TESTS=ON` 并构建 U2 target
- **THEN** `code_review_run_demo` 与 `test_code_review_skill` SHALL 成功编译

#### Scenario: 集成测试通过
- **WHEN** 执行 `ctest --test-dir build-u2 -R test_code_review_skill --output-on-failure`
- **THEN** 所有 U2 集成场景 SHALL PASS（含成功路径、缺失文件、capability 拒绝）

#### Scenario: 非 Linux 平台降级
- **WHEN** `CMAKE_SYSTEM_NAME` 非 `Linux`，或运行 `test_code_review_skill` 时 `uname` 非 Linux
- **THEN** `SkillInterpreter::run()` SHALL 返回 `ErrorCode::UnsupportedPlatform`，测试 SHALL 断言该结果而非伪造 PASS

### Requirement: 文档提供可复制的使用入口

系统 SHALL 更新 `docs/skills/README.md`，记录 skill 文件（V1 顶层 call_tool 语法）、C++ 集成入口、mock-only 约束、构建和测试命令。

#### Scenario: 文档路径和命令一致
- **WHEN** 用户按照 README 中的路径和命令操作
- **THEN** 文档 SHALL 指向实际存在的 skill（`examples/pdk_chat_demo/skills/code-review-run.skill.md`）、demo 与 test target，不得引用不存在的 `skills/code-review/` 实现路径作为强制依赖

