# Spec — 修复 `rename_session` 破坏会话链与恢复（D17 P3）

## ADDED Requirements

### Requirement: 改名节点必须是链节点

会话改名 MUST 追加一条**链节点**：其 `parent_id` MUST 是当前分支的叶节点 id
（当前分支无节点时为空串 = 根）。改名 MUST NOT 产生独立根节点 ——
否则沿 `parent_id` 回溯的上下文重建 MUST 只能拿到改名节点本身。

#### Scenario: 改名后链仍然连通

- GIVEN 一个已含若干消息节点的会话（当前分支 `main`，叶为 `n2`）
- WHEN 调用 `rename_session("my-session")`
- THEN 新增节点的 `parent_id` MUST 等于 `n2`（MUST NOT 是空串）
- AND `build_context_entries(新叶)` MUST 返回 `[n1, n2, 改名节点]`（原有消息 MUST NOT 丢失）

#### Scenario: 空分支改名落在根上

- GIVEN 一个刚 `open()`、还没有任何节点的会话
- WHEN 调用 `rename_session("my-session")`
- THEN 新增节点的 `parent_id` MUST 为空串（根）
- AND MUST NOT 抛异常

### Requirement: 改名走统一的追加路径

改名 MUST 经 `flush_append()` 落盘 —— 与其它节点同一条路径。
改名 MUST NOT 使用绕过 `flush_append` 的独立写入路径。
`rename_session` MUST NOT 在调用 `flush_append` 时持有 `write_mutex_`
（`std::mutex` 不可重入 ⇒ 会自死锁）。

#### Scenario: 改名节点进入内存索引

- GIVEN 一个已 `open()` 的会话
- WHEN 调用 `rename_session("my-session")`
- THEN 该节点 MUST 出现在 `list_all_nodes()` 的结果里
- AND `flush_append` 的 `session.persisted` 事件 MUST 被发出（含该节点的 `node_id`）

#### Scenario: 改名不会自死锁

- GIVEN 一个已 `open()` 的会话
- WHEN 调用 `rename_session("my-session")`
- THEN 调用 MUST 正常返回（不得因锁重入而挂死）

### Requirement: 改名不得破坏会话恢复

改名之后重新打开会话并恢复，MUST 得到与改名前**等量**的消息。
恢复路径取「文件序最后一条」为叶 ⇒ 改名节点 MUST 位于链上（而非独立根），
否则恢复会只得到一条 `session_meta` 假消息并误判「恢复成功」。

#### Scenario: 改名后恢复的消息条数不变

- GIVEN 一个已写入 2 条消息的会话
- WHEN 调用 `rename_session("my-session")`，随后用新的 `SessionManager` 打开同一 session 并恢复
- THEN 恢复得到的消息条数 MUST 等于 2（改名节点 MUST NOT 挤掉消息）
- AND 恢复得到的第 1 条 MUST 是第 1 条原始消息（顺序不变）

#### Scenario: 改名节点不被当成消息

- GIVEN 一个已写入 2 条消息的会话
- WHEN 恢复该会话
- THEN 恢复结果 MUST NOT 含 `{"type":"session_meta", …}` 这样的非消息条目
- AND 改名节点的 `content` MUST 仍带 `type == "session_meta"` 标记（供 2.2 的投影层识别）

### Requirement: 既有行为不变

- 空名字 MUST 仍然是 no-op（不写任何节点、不抛异常）。
- 改名后的名字 MUST 仍然能从 JSONL 里读到（`content.name`）。

#### Scenario: 空名 no-op

- GIVEN 一个已 `open()` 的会话
- WHEN 调用 `rename_session("")`
- THEN MUST NOT 追加任何节点
- AND MUST NOT 抛异常

#### Scenario: 名字可从 JSONL 读回

- GIVEN 一个已 `open()` 的会话
- WHEN 调用 `rename_session("my-session")`
- THEN 该会话的 JSONL 文件 MUST 含一行，其 `content.name` 等于 `"my-session"`
