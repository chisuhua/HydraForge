# Spec — 会话持久化统一（1.5）

## ADDED Requirements

### Requirement: JSONL 单写者

注入了 `SessionManager` 时，会话 MUST 由 JSONL 树持久化，MUST NOT 同时产生 legacy JSON 快照。

#### Scenario: 注入 SessionManager 后不再写快照

- **GIVEN** 一个注入了 `SessionManager` 的 `ChatSession`
- **WHEN** 调用 `save_to_disk()`
- **THEN** MUST NOT 产生 `<persist_dir>/<session_id>.json`
- **AND** MUST 返回 true（语义 = 会话已持久化）

#### Scenario: 未注入 SessionManager 的宿主保持快照行为

- **GIVEN** 一个**未**注入 `SessionManager` 的 `ChatSession`
- **WHEN** 调用 `save_to_disk()`
- **THEN** MUST 产生 `<persist_dir>/<session_id>.json`（向后兼容）

### Requirement: 写入与内存同源

JSONL 树写入的节点内容 MUST 是消息本体，MUST 与会话内存中的消息逐条一致。

#### Scenario: 一轮对话后两侧一致

- **GIVEN** 一次 chat（含 user 与 assistant 消息）
- **WHEN** 读取 `SessionManager::build_context_entries(leaf)`
- **THEN** 其 role/content 序列 MUST 等于 `ChatSession::history()` 的 role/content 序列

### Requirement: 加载顺序与迁移

`load_from_disk` MUST 先从 JSONL 树恢复；JSONL 为空但存在 legacy JSON 时，MUST 先迁移再恢复。

#### Scenario: 从 JSONL 树恢复

- **GIVEN** 一个含消息节点的 `<id>.jsonl`
- **WHEN** 调用 `load_from_disk(<id>)`
- **THEN** MUST 返回 true，且 `history()` 的 role/content 与写入一致

#### Scenario: legacy JSON 被迁移后恢复

- **GIVEN** 一个 legacy `<id>.json`（含 `history` 数组）且无对应 JSONL
- **WHEN** 调用 `load_from_disk(<id>)`
- **THEN** MUST 迁移进 JSONL 树并恢复 history（role/content 一致）
- **AND** MUST 产生 `<id>.jsonl`

### Requirement: 陈旧会话清理

`cleanup_stale` MUST 覆盖 JSONL 与 legacy 两种扩展名，且 MUST NOT 删除被显式排除的会话。

#### Scenario: 清理覆盖两种扩展名且保护当前会话

- **GIVEN** 一个陈旧的 `<id>.jsonl` 与一个陈旧的 `<legacy>.json`
- **WHEN** 调用 `cleanup_stale(dir, max_age, keep_id)`
- **THEN** 两个陈旧文件 MUST 被删除
- **AND** `keep_id` 对应的文件 MUST 仍然存在
