# Proposal — 会话持久化统一（1.5）

## Why

**今天有两套持久化同时在写**：

1. **legacy JSON 快照**：`ChatSession::save_to_disk()` 每轮把整个会话写成 `<persist_dir>/<id>.json`
   （`chat_session.cpp:797`），退出时再写一次（`examples/pdk_chat_demo/main.cpp:700`）。
2. **JSONL 树**：`ChatSession::Impl::persist_turn()` 每轮经 `SessionManager::flush_append` 追加节点
   （`chat_session.cpp:1157`）。

⇒ **同一会话被两个写者写两份**：读路径（`--session <id>` 恢复）读的是 legacy JSON，
写路径同时写两份 ⇒ 两份内容会漂移；且 legacy JSON 是**整会话快照**（无分支、无 tool 结果、无 usage）。

**更严重的不一致**：JSONL 侧只写「user + assistant 合成对」，而内存里 harness 路径还有
**tool 结果消息**（`chat_session.cpp:565-575`）⇒ JSONL 树**丢 tool 结果**，
两侧 `build_context` 结果本就对不上。

## What Changes

1. **JSONL 单写者**：注入 `SessionManager` 时，`save_to_disk()` 不再写 legacy JSON 快照
   （会话已由 JSONL 树落盘，`flush_append` 内部 fsync）；未注入的嵌入方保留快照（向后兼容）。
2. **写入与内存同源**：`persist_turn`（合成对）→ `persist_messages`（**本轮新增的全部消息本体**）
   ⇒ `SessionManager::build_context_entries()` 与 `ChatSession::history()` 逐条一致。
3. **加载顺序**：`load_from_disk` = JSONL 直接恢复 → 否则（存在 legacy JSON）先
   `SessionManager::migrate_legacy_json` 迁移再恢复 → 都没有 ⇒ 返回 false（不抛）。
4. **迁移格式对齐**：`migrate_legacy_json` 原只认 `messages` 键，而 ChatSession 的 legacy 快照用的是
   `history` 键 ⇒ 迁移会导入 **0 条**。本批让两者都认。
5. **列举与清理**：`list_sessions` 主列 `.jsonl`（兼容列 legacy `.json`，同名去重）；
   `cleanup_stale` 覆盖两种扩展名，并新增 `keep_session_id` 排除项
   （否则「恢复一个旧会话」会把它自己的文件删掉）。

## Out of Scope

- **历史 legacy JSON 的批量迁移**：本批提供**按需**迁移（打开会话时自动迁移），不做目录级批处理。
- **压缩（compact）与 usage entry**：属 Pi 条目 #18 / #23，另案（见 as-built §四）。
- **会话树的 UI（TUI）**：Phase 3 / 4.3。

## Acceptance Criteria

- [ ] 注入 `SessionManager` 时，`save_to_disk()` **不产生** `<id>.json` 快照；未注入的宿主仍产生（兼容）。
- [ ] 一轮 chat 后，`SessionManager::build_context_entries(leaf)` 的 role/content 序列
      **等于** `ChatSession::history()` 的 role/content 序列。
- [ ] `load_from_disk` 能从 JSONL 树恢复 history（role/content 一致）。
- [ ] legacy JSON（`history` 键）能被迁移进 JSONL 树并恢复；迁移后 `.jsonl` 文件存在。
- [ ] `cleanup_stale` 覆盖 `.jsonl` 与 `.json`，且**不**删除 `keep_session_id` 指定的会话。
- [ ] 既有持久化测试（4 例，legacy 路径）零回归；core 树 ctest 不降。
