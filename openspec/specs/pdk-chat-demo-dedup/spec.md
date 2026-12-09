# pdk-chat-demo-dedup Specification

## Purpose
TBD - created by archiving change pdk-chat-demo-deduplicate. Update Purpose after archive.
## Requirements
### Requirement: no-dead-stub-tools-in-demo

`examples/pdk_chat_demo/tools/` 目录 MUST NOT 注册零调用方的工具桩（stub tools）。Stub 工具仅在真实 PDK 工具不可用且记录在案的过渡期保留，且 MUST 在 stub 注释里标明过期时间表。

#### Scenario: provider_switch_stub 已删除
- **WHEN** `ls examples/pdk_chat_demo/tools/provider_switch_stub.{h,cpp}`
- **THEN** No such file or directory

#### Scenario: 无 provider_switch_stub 引用
- **WHEN** `grep -rn "provider_switch_stub" examples/ tests/`
- **THEN** 返回 0 行

#### Scenario: main.cpp 无 stub 注册调用
- **WHEN** `grep -n "register_provider_switch_stub_tool" examples/pdk_chat_demo/main.cpp`
- **THEN** 返回 0 行

#### Scenario: 未来 stub 须标记过期
- **GIVEN** example 侧新增任何工具桩（注册工具名以 `_stub` 或 `_wip` 结尾）
- **WHEN** 工具 stub 注释未注明过期时间表（如 "remove after YYYY-MM-DD"）
- **THEN** Code review MUST 拒绝合并

### Requirement: no-direct-internal-member-access-from-demo

`examples/pdk_chat_demo/` 下的任何代码 MUST NOT 直接访问 `agenticdsl::SessionManager` 的私有或实现细节成员（`dir_` / `current_session_id_` / `current_path_` / `current_branch_`）。所有访问 MUST 经公开 API（getter 或 method）。

#### Scenario: session_clone.cpp 不访问 dir_ / current_session_id_
- **WHEN** `grep -nE "\\->dir_|\\->current_session_id_" examples/pdk_chat_demo/`
- **THEN** 返回 0 行

#### Scenario: session_clone.cpp 使用 getter
- **GIVEN** `g_session_manager` 非 nullptr
- **WHEN** `session/clone` 工具被调用
- **THEN** 经 `g_session_manager->dir()` + `g_session_manager->current_session_id()` 获取，且行为与原内部成员访问等价（jsonl 路径相同）

### Requirement: sessionmanager-public-readonly-getters

`agenticdsl::SessionManager` MUST 提供 `dir()` 与 `current_session_id()` 两个只读公开 getter，分别返回 `dir_` 与 `current_session_id_` 的值（by-value，返回 `std::filesystem::path` 与 `std::string`）。

#### Scenario: dir() 返回 dir_
- **GIVEN** `SessionManager(dir_)` 构造后调用 `open("alpha")`
- **WHEN** `sm.dir()`
- **THEN** 返回构造时的 `dir_` 路径（绝对或相对，by-construct）

#### Scenario: current_session_id() 返回 current_session_id_
- **GIVEN** `SessionManager` 构造后调用 `open("alpha")`
- **WHEN** `sm.current_session_id()`
- **THEN** 返回 `"alpha"`

#### Scenario: current_session_id() 空字符串若未 open
- **GIVEN** `SessionManager` 构造但未调 `open(...)`
- **WHEN** `sm.current_session_id()`
- **THEN** 返回空字符串 `""`

#### Scenario: dir() const 与 thread-safety
- **WHEN** `sm.dir()` 在 100 线程并发调用下
- **THEN** 每次返回相同的 `dir_` 拷贝（const 方法，零 data race，TSan clean）

### Requirement: compact-command-wired-to-real-compact

`/compact` 命令 MUST 真正执行 `agenticdsl::SessionManager::compact()`（已存在于 core），不再返回 "Compaction not yet wired" placeholder。

#### Scenario: /compact 正常路径
- **GIVEN** `g_session_manager` 非 nullptr 且 `current_session_id()` 非空
- **WHEN** 用户输入 `/compact`
- **THEN** 调用 `g_session_manager->compact()`，返回成功消息（如 "Compacted session alpha"），不再输出 "Compaction not yet wired"

#### Scenario: /compact session 未打开
- **GIVEN** `g_session_manager` 非 nullptr 但 `current_session_id()` 为空
- **WHEN** 用户输入 `/compact`
- **THEN** 返回 "no active session" 错误，不调 `compact()`（防止无操作假阳性）

#### Scenario: /compact g_session_manager 为空
- **GIVEN** `g_session_manager == nullptr`（命令 handler 默认初始状态）
- **WHEN** 用户输入 `/compact`
- **THEN** 返回 "SessionManager not injected" 错误（与 /fork /clone 同模式）

### Requirement: model-command-uses-shipped-request-model-switch

`/model` 命令 MUST 经 `hydraforge::pdk::ChatSession::request_model_switch()` 实现（Wave 3-A Phase C 已 ship），保持当前实现不变。MUST NOT 依赖未接入的 `pdk_provider_agent::factory_slot()`（`provider/switch` 工具在该 slot 未设置时返回 `factory-not-set`）。

#### Scenario: /model 调用 ChatSession API
- **WHEN** `grep -n "request_model_switch\|provider/switch" examples/pdk_chat_demo/commands/model_command.cpp`
- **THEN** 含 `request_model_switch` 调用；`provider/switch` 调用为 0 行

### Requirement: session-agent-dormancy-documented

`examples/pdk_chat_demo/config.json` 加载 `infra.session` 插件（`pdk/session_agent/libSessionAgent.so`），但 demo 生产代码从未调用其 SessionStore 工具（`session/persist` / `session/branch` / `session/compact`）。该 dormant 状态 MUST 在 DESIGN.md 显式记录，登记为 follow-up。

#### Scenario: demo 不调用 SessionStore 工具
- **WHEN** `grep -rn 'call_tool("session/' examples/pdk_chat_demo/main.cpp examples/pdk_chat_demo/commands/ examples/pdk_chat_demo/tools/`
- **THEN** 返回 0 行（排除 session_agent 插件自身的注册代码）

#### Scenario: DESIGN.md 标注 dormant 状态
- **WHEN** 读 `examples/pdk_chat_demo/DESIGN.md` §Plugin 构成 章节
- **THEN** 含 `infra.session` 的 dormant 状态说明 + SessionStore 与 SessionManager 双后端数据模型差异提示

