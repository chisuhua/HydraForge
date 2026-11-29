# Design — 会话持久化统一（1.5）

## D1 — 「单写者」按**注入**判定，不按全局删除

`ChatSession` 不持有 `SessionManager`（观察者指针，由宿主注入）⇒ 宿主可以：
- 注入 ⇒ JSONL 树是唯一写者（demo、harness 主路径）；
- 不注入 ⇒ legacy JSON 快照是该宿主唯一的持久化来源（嵌入方兼容）。

⇒ **不删除** legacy API，只在「注入了 SessionManager」时改变行为。避免 BREAKING。

## D2 — 写入与内存**同源**（不做字段重映射）

旧实现写「user + assistant 合成对」（`content` 里还塞了 `session_id`）⇒ 与内存消息不同构，
恢复时需要猜字段。新实现把**消息本体**直接作为 `node.content` ⇒
`build_context_entries()` 的结果可**逐条**还原成 `history()`，无需任何字段猜测。

## D3 — 叶节点取「本次读入的末节点」而不是全局索引的叶

`SessionManager::load_jsonl()` 返回**本文件刚读入**的节点（文件序）；append-only ⇒ 末节点即叶。
若改用 `get_branch_leaf(current_branch())`，它扫的是**全局索引** —— 宿主若此前 open 过别的会话，
索引里混着别的会话的节点 ⇒ 可能取到错误的叶。

## D4 — 迁移的键名兼容

`migrate_legacy_json` 原契约是 `messages`（线性 JSON）；ChatSession 的 legacy 快照是 `history`。
两者元素都是「消息本体」⇒ 同一段导入逻辑，**键名二选一**。

## D5 — `cleanup_stale` 必须能排除「正在使用的会话」

扩展到 `.jsonl` 后引入新风险：宿主 `open()` 一个旧会话后再 `cleanup_stale()`，
会把**正在写的那个文件**删掉（fd 仍有效，但进程退出后数据丢失）⇒
新增 `keep_session_id` 参数（默认空 = 不排除），demo 传入 `resolved_session_id`。

## D6 — `list_sessions` 的去重口径

同名 `<id>.jsonl`（主）与 `<id>.json`（legacy）可能并存 ⇒ 列举时按 id 去重（`.jsonl` 优先）。
