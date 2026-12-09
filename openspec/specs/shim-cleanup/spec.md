# shim-cleanup Specification

## Purpose
TBD - created by archiving change pdk-chat-session-shim-cleanup. Update Purpose after archive.
## Requirements
### Requirement: cancellation-globals-in-pdk

`hydraforge::pdk::g_cancellation_registry` 全局 MUST 定义于 `pdk/chat_session/src/cancellation_globals.cpp`，通过 `pdk_chat_session` STATIC 库 PUBLIC 链接接口传播到 `LoopAgent.so` 与 `pdk_chat_demo` 主可执行。`examples/pdk_chat_demo/commands/cancellation_globals.{h,cpp}` MUST NOT 存在（已迁移到 PDK）。

#### Scenario: global symbol 在 PDK namespace

- **WHEN** `nm build/pdk/loop_agent/libLoopAgent.so` | grep cancellation_registry
- **THEN** 含 `hydraforge::pdk::g_cancellation_registry` (BSS weak definition)

#### Scenario: examples cancellation_globals 已删除

- **WHEN** `ls examples/pdk_chat_demo/commands/cancellation_globals.{h,cpp}`
- **THEN** No such file or directory

### Requirement: chat-session-shim-headers-deleted

`examples/pdk_chat_demo/chat_session.h` 与 `examples/pdk_chat_demo/cancellation_registry.h` 两个 1-Sprint 兼容 shim MUST NOT 存在。原别名 `pdk_chat_demo::{ChatSession, CancellationRegistry, QueueKind, AgentConfig, ChatConfig, ...}` MUST 全部解析为 `hydraforge::pdk::*` (迁移到 PDK) 或 examples-app-specific 命名空间（保留 `pdk_chat_demo::`）。

#### Scenario: shim headers 已删

- **WHEN** `ls examples/pdk_chat_demo/chat_session.h examples/pdk_chat_demo/cancellation_registry.h`
- **THEN** No such file or directory

#### Scenario: PDK 迁移类型全限定

- **GIVEN** 所有 examples + pdk/loop_agent consumers
- **WHEN** grep `pdk_chat_demo::ChatSession\|pdk_chat_demo::CancellationRegistry\|pdk_chat_demo::QueueKind\|pdk_chat_demo::AgentConfig\|pdk_chat_demo::ChatConfig\|pdk_chat_demo::SessionConfig\|pdk_chat_demo::PluginConfig\|pdk_chat_demo::InputMessage\|pdk_chat_demo::ChatResult\|pdk_chat_demo::ObservabilityConfig`
- **THEN** 返回 0 行

#### Scenario: examples-app types 保留 pdk_chat_demo namespace

- **GIVEN** examples 仍引用 app-specific 类型如 `DslValidator`/`EventHandler`/`parse_cli_args`/`make_*_command_spec`
- **WHEN** 这些类型被引用
- **THEN** 仍在 `pdk_chat_demo::` namespace 解析（未迁到 PDK）

### Requirement: pdk-loop-agent-no-examples-dependency

`pdk/loop_agent/` MUST NOT 通过 `${PROJECT_SOURCE_DIR}/examples/...` include 路径访问 examples 树代码。所有跨树依赖 MUST 通过 PDK public link 接口（`pdk_chat_session` 等）解决。

#### Scenario: loop_agent CMakeLists 无 examples 路径

- **WHEN** `grep "examples" pdk/loop_agent/CMakeLists.txt`
- **THEN** 返回 0 行

#### Scenario: loop_agent 链接 pdk_chat_session

- **WHEN** 检查 `pdk/loop_agent/CMakeLists.txt` target_link_libraries
- **THEN** 含 `pdk_chat_session`

### Requirement: in-memory-input-source-wip

MUST establish the IInputSource 5-method contract (`read_line`/`has_input`/`at_eof`/`wake`/`close`) in `include/agenticdsl/contract/iinput_source.h` plus StdinInputSource self-pipe+`poll(2)` implementation in `src/common/io/stdin_input_source.{h,cpp}` plus in-memory test double in `tests/test_helpers/in_memory_input_source.h`. (Code change recorded in commit `1c758ae` — chat-session-pdk-lift Change 1 WIP carry-forward.) This is WIP from the original Change 1 work, finalized as part of the shim-cleanup's audit trail. Future changes (chat-session-static-logger-injection, pdk-chat-session-shim-cleanup tests) depend on this contract.

#### Scenario: IInputSource 5-method contract

- **GIVEN** `include/agenticdsl/contract/iinput_source.h`
- **WHEN** grep `virtual.*\b(read_line|has_input|at_eof|wake|close)\b`
- **THEN** 返回 5 个虚方法

#### Scenario: StdinInputSource self-pipe

- **GIVEN** `src/common/io/stdin_input_source.cpp`
- **WHEN** grep `pipe2\|poll(2)`
- **THEN** 含 `pipe2(O_CLOEXEC|O_NONBLOCK)` + `poll([STDIN_FILENO, pipe_read_fd_], ...)`

