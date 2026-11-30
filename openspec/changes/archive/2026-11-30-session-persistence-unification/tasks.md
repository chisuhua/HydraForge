# Tasks — 会话持久化统一（1.5）

- [x] **T1** `SessionManager::migrate_legacy_json` 兼容 `history` 键（ChatSession legacy 形态）。
- [x] **T2** `ChatSession::Impl::persist_messages`：写入本轮新增消息**本体**（替代 `persist_turn` 合成对）。
- [x] **T3** `ChatSession::Impl::restore_from_jsonl`：open + load_jsonl + build_context_entries 恢复。
- [x] **T4** `load_from_disk`：JSONL 优先 → legacy 迁移 → JSONL；无 SessionManager 时保留 legacy 直读。
- [x] **T5** `save_to_disk`：注入了 SessionManager ⇒ 不写 legacy 快照（单写者）。
- [x] **T6** `list_sessions`：`.jsonl` 主 + legacy `.json` 兼容（同名去重）。
- [x] **T7** `cleanup_stale`：覆盖两种扩展名 + `keep_session_id` 排除项。
- [x] **T8** demo 宿主接线：`cleanup_stale` 传 keep id；退出时不再写 legacy 快照。
- [x] **T9** 测试：+4 例（单写者 / JSONL 恢复 / legacy 迁移 / 两侧一致验收）；
      既有 5 例零回归；core 树 275/275 PASS。
