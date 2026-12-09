# session-manager-lock-order Specification

## Purpose
TBD - created by archiving change fix-session-manager-lock-order-inversion. Update Purpose after archive.
## Requirements
### Requirement: migrate-legacy-json-branch-meta-snapshot (code modification)

`migrate_legacy_json` 末段写 main branch meta MUST 在 `index_mutex_` 下先快照 `BranchMeta`, 再在锁外调 `flush_append_internal(main_meta)`。MUST NOT 在持 `index_mutex_` 时调 `flush_append_internal` (后者取 `write_mutex_`, 构成 index→write 倒置)。

#### Scenario: migrate 后 main branch meta 已持久化

- **WHEN** `migrate_legacy_json(p)` 完成
- **THEN** `<dir>/<session_id>.jsonl` 含 `{"type":"branch","branch_id":"main",...}` 行
- **AND** `branches_.count("main") == 1`
- **AND** `current_branch_ == "main"`

### Requirement: open-single-arg-signature (breaking API change)

`SessionManager::open` MUST 接受单参 `open(const std::string& session_id)`。旧版 `legacy_path` 参数已删除 — 迁移由调用方显式两步完成 (`open()` 后调 `migrate_legacy_json()`)。`migrate_legacy_json` 保持公开 API 不变。

#### Scenario: 一参 open() 行为不变

- **WHEN** `mgr.open("s")` (jsonl 不存在)
- **THEN** 创建 `<dir>/s.jsonl` + 初始化 main branch
- **AND** 返回 `SessionHandle{session_id="s", jsonl_path=<dir>/s.jsonl}`

#### Scenario: 显式 migrate 仍可用

- **WHEN** 用户 `mgr.open("s")` 后调 `mgr.migrate_legacy_json(legacy_path)`
- **THEN** 迁移成功, 等价于旧两参行为
- **AND** `.backup` 文件创建于 legacy_path 同目录

### Requirement: open-legacy-path-parameter-removed

`open()` MUST NOT 包含 `legacy_path` 参数 —— 构造性消除 `open(id, legacy_path) → migrate_legacy_json → open(id)` 的 write→write 递归自死锁路径。零调用方使用该参数 (2026-09-15 grep 验证), 无迁移成本。

#### Scenario: legacy_path 参数不存在

- **WHEN** grep `legacy_path` 在 `session_manager.h` 的 `open` 声明附近
- **THEN** 仅出现于注释 (参数文档/迁移指引), 无参数签名
- **AND** 编译期 `static_assert` 防止参数回归

