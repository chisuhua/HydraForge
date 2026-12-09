# pdk-chat-demo-runtime-fix Specification

## Purpose
TBD - created by archiving change 2026-07-17-pdk-chat-demo-runtime-fix. Update Purpose after archive.
## Requirements
### Requirement: PluginLoader 白名单接受 demo plugin 路径

`pdk_chat_demo` SHALL 在调用 `PluginLoader::load_so()` 之前设置 `HYDRAFORGE_PLUGIN_PATH` 环境变量，指向 plugin 所在的 build/pdk 目录。`pdk_chat_demo` SHALL 检查 `load_so()` 的返回值，并在加载失败时打印明确错误日志。

#### Scenario: Plugin 路径在 HYDRAFORGE_PLUGIN_PATH 下

- **WHEN** `HYDRAFORGE_PLUGIN_PATH` 包含 plugin 路径
- **THEN** `PluginLoader::load_so()` 返回 `true`
- **AND** `main.cpp` 打印 `[main] Loaded plugin: <id> from <path>`
- **AND** 无 `[WARN] path not in whitelist` 日志

#### Scenario: Plugin 路径不在白名单（环境变量未设置）

- **WHEN** `HYDRAFORGE_PLUGIN_PATH` 未设置或不含 plugin 路径
- **THEN** `PluginLoader::load_so()` 返回 `false`
- **AND** `main.cpp` 打印 `[main] FAILED to load plugin: <id>` 替代虚假的 "Loaded plugin"

### Requirement: MockLLMProvider 配置响应

`pdk_chat_demo` SHALL 在 `engine->set_llm_provider(MockLLMProvider)` 之后，调用 `MockLLMProvider::enqueue_response()` 注入至少 1 条 mock 响应文本。

#### Scenario: MockLLMProvider 已配置响应

- **WHEN** `engine->get_llm_provider()` 返回 `MockLLMProvider*` 且已 enqueue ≥1 条响应
- **THEN** 后续 `generate()` 调用返回非空 `GenerationResult{text=...}`
- **AND** Loop Agent 的 `react.agent.md` 中 `generate` 节点的 `{{llm_response.content}}` 包含 mock 文本

### Requirement: Loop Agent sub-engine provider 配置

`pdk/loop_agent/src/pdk_entry.cpp` SHALL 在创建 sub-engine（`DSLEngine::from_markdown()`）之后，对 sub-engine 的 MockLLMProvider 应用相同的 `enqueue_response()` 配置。

#### Scenario: Sub-engine MockLLMProvider 已配置

- **WHEN** loop_agent plugin 的 `loop/run` handler 被调用
- **AND** sub-engine 的 `get_llm_provider()` 返回 `MockLLMProvider*`
- **THEN** `enqueue_response()` 已被调用
- **AND** `react.agent.md` 的 `generate` 节点产出非空内容
- **AND** 最终 `result.final_context["response"]` 非空字符串

### Requirement: 端到端 mock 模式可工作

`pdk_chat_demo --mock` SHALL 在用户输入 "Write a hello world in C++" 后产出非空 Assistant 响应。

#### Scenario: 端到端 mock 模式成功

- **WHEN** 用户运行 `printf 'Write a hello world in C++\nexit\n' | ./pdk_chat_demo --mock`
- **THEN** stdout 包含 6 个 `[main] Loaded plugin: ...` 行
- **AND** stdout **无** `[WARN] path not in whitelist` 或 `[ERROR] path rejected by whitelist`
- **AND** stdout 包含非空 `Assistant:` 行（含 C++ 代码或 mock 文本）
- **AND** `[steps=0, tokens=0, cost=$0]` 不出现（即至少执行了 1 个 loop step）

### Requirement: 零回归

所有现有测试 SHALL 继续通过。

#### Scenario: ctest 全量通过

- **WHEN** 运行 `ctest -j$(nproc) --output-on-failure`
- **THEN** 80/80 测试 PASS
- **AND** `test_chat_session`、`test_e2e_mock`、`test_plugin_loader`、`test_plugin_loader_v2` 全部通过
- **AND** `test_itoolregistry_json_args` 10/10 PASS

### Requirement: pdk_chat_demo runs in single-reader mode

`pdk_chat_demo` main loop SHALL consume input exclusively through `ChatSession::pop_next_input()` and SHALL NOT call `std::getline(std::cin, ...)` directly. The `ChatSession` input thread SHALL be the sole reader of stdin.

This single-reader pattern eliminates the race condition where main loop and input thread both call `std::getline` and one of them captures only a partial line (e.g., user types `what can you do?` but main loop receives only `hat can you do?`).

The `SessionConfig::enable_input_thread` field SHALL default to `true` (no `isatty()` check, no `<unistd.h>` include in `main.cpp`).

This requirement supersedes the partial fix from commit `c30b2b3` (`isatty(STDIN_FILENO) != 0`), which only addressed pipe mode but left TTY mode still racy.

#### Scenario: Mock mode end-to-end without race

- **WHEN** user runs `printf 'what can you do?\nexit\n' | ./pdk_chat_demo --mock`
- **THEN** the entire string `what can you do?` SHALL appear in the `user.input` event payload (no character loss)
- **AND THEN** `Assistant:` line SHALL appear with non-empty mock response
- **AND THEN** `[steps=0, tokens=0, cost=$0]` SHALL NOT appear (at least 1 loop step executed)
- **AND THEN** the demo SHALL exit cleanly after processing the single input

#### Scenario: TTY mode end-to-end without race

- **WHEN** user runs `./pdk_chat_demo --mock` in a TTY
- **AND WHEN** user types `Write a hello world in C++` followed by Enter
- **THEN** the entire string `Write a hello world in C++` SHALL appear in the `user.input` event payload
- **AND THEN** `Assistant:` line SHALL appear with mock C++ code response
- **AND THEN** `loop.done` event SHALL report `total_steps >= 1` and `total_tokens > 0`

#### Scenario: Sequential user inputs are all processed in TTY

- **WHEN** user runs `./pdk_chat_demo --mock` in a TTY
- **AND WHEN** user types `first message` then waits for response then types `second message`
- **THEN** both messages SHALL be processed in order
- **AND THEN** no message SHALL have characters lost (each `user.input` event has complete input)

### Requirement: pdk_chat_demo removes isatty guard from main.cpp

`examples/pdk_chat_demo/main.cpp` line ~442 SHALL set `config.session.enable_input_thread = true;` directly, without `isatty(STDIN_FILENO)` check.

The `#include <unistd.h>` line SHALL be removed if it was added solely for the isatty check (keep only if used elsewhere in `main.cpp`).

Both TTY mode and pipe/redirect mode SHALL use the same single-reader code path (no branching).

#### Scenario: main.cpp has no isatty call

- **WHEN** `examples/pdk_chat_demo/main.cpp` is read
- **THEN** the string `isatty` SHALL NOT appear in the file
- **AND THEN** the string `STDIN_FILENO` SHALL NOT appear in the file
- **AND THEN** `config.session.enable_input_thread` SHALL be assigned `true` directly

#### Scenario: Same code path handles TTY and pipe modes

- **WHEN** the demo runs in TTY
- **AND WHEN** the demo runs with stdin redirected (e.g., `echo "hi" | ./pdk_chat_demo`)
- **THEN** both modes SHALL execute the same `pop_next_input()` loop in main
- **AND THEN** the only difference SHALL be that pipe mode triggers EOF → shutdown, TTY mode continues reading

