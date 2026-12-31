# e1-5-tls-whitelist-symbol-anchor Specification

## Purpose
TBD - created by archiving change e1-5-tls-whitelist-symbol-anchor. Update Purpose after archive.

## Requirements

### Requirement: E1.5 V1-e 白名单键 MUST 由绝对行号改为符号锚点（判据 = 命中行归属符号 ∈ 白名单符号集 且 每符号非重叠 occurrence ≤ 上界）

归属符号 ∈ 白名单符号集且每符号 occurrence ≤ 上界

#### Scenario: 行位移不假红

- **WHEN** 在 `pdk/loop_agent/src/pdk_entry.cpp` 增删注释或空行后重跑 `test_meta_loop_bridge`
- **THEN** 用例仍 PASS

### Requirement: 归属规则 MUST 覆盖匿名 namespace 内文件作用域声明 / 函数体 / `register_tool_function*` 的 lambda 范围，并剥离注释与字符串字面量

匹配 `register_tool_function("<name>", ...)` 与 `register_tool_function_contextual(...)` 等注册形态；文件作用域（匿名 `namespace {` 内、函数/lambda 外）归 `tls_parent_provider`；函数体归函数名；注册 lambda 体内归注册名；不可归属 ⇒ FAIL

#### Scenario: 归纳确定性

- **WHEN** 扫描当前代码命中（`pdk_entry.cpp` 9 行 / 10 occurrence）
- **THEN** 归入 5 个允许符号，occurrence 1/1/4/2/2

### Requirement: 判别力 MUST NOT 因行号锚改符号锚而削弱

非白名单符号新增引用、白名单符号 occurrence 超上界、不可归属命中均须 FAIL；同一行两次引用按 occurrence 计 2

#### Scenario: 负向消融

- **WHEN** 在非白名单函数插入一行 `tls_parent_provider` 引用 / 在白名单 handler 内增加第 5 处 occurrence 后跑用例
- **THEN** 用例 FAIL 且输出报出符号/行号/计数

### Requirement: 纯测试改动 MUST NOT 改生产代码或其它断言

`pdk_entry.cpp` 零 diff；不改 ADR-0096 判据句与 V 勾选；不改其它用例/断言

#### Scenario: 范围锁

- **WHEN** 对比 `<change-base>` 与最终 diff
- **THEN** 仅 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（+验收报告/台账）被改
