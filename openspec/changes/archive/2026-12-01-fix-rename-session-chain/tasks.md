# Tasks — 修复 `rename_session` 破坏会话链与恢复（D17 P3）

> TDD 5 步；门禁 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`。

## Task 1 — RED：写出「改名后历史仍在」的失败用例

- [x] 1.1 在 `tests/test_session_manager_rename.cpp` 新增 3 例：
      - `rename_session keeps the message chain intact`（改名节点的 `parent_id` == 原叶；
        `build_context_entries(新叶)` 返回 `[n1, n2, 改名节点]`）
      - `rename_session after reload still yields the original messages`
        （新 `SessionManager` 打开同一 session ⇒ `build_context_entries(文件序最后一条)`
        的**前 2 条**仍是原消息）
      - `rename_session emits session.persisted`（订阅 `CapturingBus` ⇒ 收到含该 `node_id` 的事件）
- [x] 1.2 RED 校验：3 例 MUST 至少 2 例失败（现状：链被截断 ⇒ 前 2 条拿不到）

## Task 2 — GREEN：改名走 `flush_append` 且是链节点

- [x] 2.1 `src/core/session_manager.cpp::rename_session`：
      构造 `SessionNode{ id = next_node_id(), parent_id = get_branch_leaf(current_branch_),
      branch_id = current_branch_（空 ⇒ "main"）, content = {"type":"session_meta","name":name} }`
      ⇒ 调 `flush_append(node)`；**删除**旧的裸 `::open`/`::write`/`::fsync`/`::close` 段
      与外层 `write_mutex_`。
- [x] 2.2 校验：`ctest -R test_session_manager_rename` 全绿

## Task 3 — 回归 + 门禁

- [x] 3.1 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`
      ⇒ 全绿（284/284）
- [x] 3.2 5 守卫：`check-known-defects.py` / `gen-improvement-index.py --check` /
      `adr_lint.py` / `docs_drift_audit.py` / `check-httplib-macro.sh`
- [x] 3.3 `git status` 干净（除本 change 的文件）

## Task 4 — 归档 + 登记

- [ ] 4.1 `git mv openspec/changes/2026-12-01-fix-rename-session-chain openspec/changes/archive/`
      （archive 在 `.gitignore` 内 ⇒ `git add -f`）
- [x] 4.2 `docs/active-status.md` 登记
- [x] 4.3 ADR-0079 v1.3 的 §七 `rename_session()` 行追加「已修（change 名 + commit）」
- [x] 4.4 提交（`[Reverse Indicator]` 5 字段）
