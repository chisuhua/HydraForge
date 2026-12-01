# Proposal — 修复 `SessionManager::rename_session` 破坏会话链与恢复（D17 P3）

## Why

`SessionManager::rename_session()`（`src/core/session_manager.cpp:617-643`，**公开 API**）
给会话改名时，追加了一条**独立根**节点：

```cpp
meta_node.parent_id = "";                                    // :625  ← 独立根，不是链上的子节点
meta_node.content = nlohmann::json{{"type", "session_meta"}, {"name", name}};  // :627
const auto line = meta_node.to_json().dump() + "\n";
int fd = ::open(current_path_.c_str(), O_WRONLY | O_APPEND | O_CREAT, 0644);   // :629
const ssize_t n = ::write(fd, line.data(), line.size());    // :635  ← 裸 write，绕过 flush_append
```

三个后果：

| # | 后果 | 证据链 |
|---|------|--------|
| **1（Critical）** | **整段历史在恢复时消失**。`restore_from_jsonl` 取 `loaded.back().id`（文件序最后一条 = 这条改名节点），`build_context_entries()` 沿 `parent_id` 回溯只能拿到它自己 ⇒ `messages` 只剩一条 `{"type":"session_meta","name":…}` 假消息；`messages.empty()` 为假 ⇒ **判定「恢复成功」** | `chat_session.cpp:1372-1382` + `session_manager.cpp:494-512` |
| **2** | 绕过 `flush_append` ⇒ 该节点**不进内存索引的 `children_`**、**不发 `session.persisted` 事件** ⇒ 订阅方看不到这次落盘 | `session_manager.cpp:160-172`（`flush_append` 是唯一的 emit 点） |
| **3** | `rename_session` 自己持 `write_mutex_`（`:622`）⇒ 任何把它改成「调 `flush_append`」的重构都会**自死锁**（`std::mutex` 不可重入） | `session_manager.h:125` 的锁序约定 |

**现状没有生产调用方**（`grep rename_session` 只命中 `tests/test_session_manager_rename.cpp`）⇒
这是**潜伏** Critical：一旦 demo 或嵌入方开始用 `/rename` 改名，用户会**静默丢掉整段会话历史**，
而且没有任何报错。

本 change 是 [ADR-0079 v1.3 amendment](../../docs/adr/adr-0079-v1-3-amendment-append-only-compaction.md)
**D17 P3** 的实现（作者 2026-12-01 裁决：P3 单独立项立即修，P1/P2 随 2.2）。

## What Changes

1. **改名节点变成链节点**：`parent_id` = 当前分支的叶（`get_branch_leaf(current_branch_)`；
   分支为空时为空串 = 根）⇒ 链不再被截断。
2. **改走 `flush_append()`** ⇒ 该节点进内存索引（`nodes_` / `children_`）、发 `session.persisted`、
   文件保持 append-only（不再有独立的裸 `::write` 路径）。
3. **不在 `rename_session` 里持 `write_mutex_`**（否则与 `flush_append` 的锁自死锁）。
4. `content` 保持 `{"type":"session_meta","name":…}`（**content 级**标记）——
   顶层 `type` 字段由 2.2 的 change（ADR-0079 v1.3 D11）引入并迁移；
   在那之前，**投影层必须把 `content.type == "session_meta"` 的 entry 视为「不进上下文」**
   （登记在 2.2 的 D12 类型表里）。

## Out of Scope

| 条目 | 归属 |
|------|------|
| 顶层 `type` / `meta` 字段与投影表 | 2.2 的 change（ADR-0079 v1.3 D11/D12） |
| P1（entry id 跨进程唯一）、P2（分支叶确定性） | 2.2 的 change（ADR-0079 v1.3 D17） |
| `compact()` 退役 / 压缩语义 | 2.2 的 change |

## 影响面

- 源码：`src/core/session_manager.cpp`（`rename_session`，约 20 行）
- 测试：`tests/test_session_manager_rename.cpp`（新增 3 例）
- 公开 API：**不变**（签名与语义只被「修正」，不改名/不改返回值）
