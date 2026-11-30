# Spec — 工具输出截断契约（#39）

## ADDED Requirements

### Requirement: 阈值与截断

工具输出 MUST 在超过 50KB 或 2000 行（先到者，可配）时被截断。

#### Scenario: 超字节截断

- **GIVEN** 一段 5000 字节的输出与 `max_bytes = 1024`
- **WHEN** 调用 `truncate_tool_output`
- **THEN** `truncated` MUST 为 true
- **AND** 保留字节数 MUST ≤ `max_bytes`
- **AND** 输出 MUST 以标记行结束（含 `original=` 与 `full=`）

#### Scenario: 超行截断

- **GIVEN** 10 行输出与 `max_lines = 3`
- **WHEN** 调用 `truncate_tool_output`
- **THEN** 保留行数 MUST 为 3

#### Scenario: 单行超长硬切

- **GIVEN** 一行 5000 字节（无换行）与 `max_bytes = 100`
- **WHEN** 调用 `truncate_tool_output`
- **THEN** 保留字节数 MUST 为 100

### Requirement: 落盘

完整输出 MUST 被落盘（当配置了 `dump_root`），且落盘路径 MUST 通过 `PathPolicy` 校验（若提供）。

#### Scenario: 落盘内容完整

- **GIVEN** 截断发生且 `dump_root` 已配置
- **WHEN** 读取 `dump_path` 指向的文件
- **THEN** 内容 MUST 等于**原始**（未截断）输出

#### Scenario: 文件名净化

- **GIVEN** `session_id = "../../etc"` 与 `tool_name = "../evil/tool"`
- **WHEN** 落盘
- **THEN** 落盘路径 MUST NOT 含 `..`
- **AND** MUST 位于 `dump_root` 之下

#### Scenario: PathPolicy 拒绝则不落盘

- **GIVEN** `PathPolicy` 不允许该路径
- **WHEN** 截断 + 落盘
- **THEN** `dump_path` MUST 为空
- **AND** `dump_skipped_reason` MUST 说明原因

### Requirement: 执行回路集成

回填给模型的工具消息 MUST 被截断，但 `ToolResult.data` MUST 保持完整。

#### Scenario: 60KB 工具输出

- **GIVEN** 一个返回 60KB 字符串的工具
- **WHEN** `execute_tool_calls`（默认阈值）
- **THEN** 回填消息长度 MUST < 60KB 且含标记行
- **AND** `result.meta["truncated"]` MUST 为 true
- **AND** `result.data` 的原始字符串长度 MUST 仍为 60KB
