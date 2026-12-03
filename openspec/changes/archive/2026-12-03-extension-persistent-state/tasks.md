# 任务 — 扩展可持久化自定义状态（Pi #55）

## Phase 1：契约

- [x] T1.1 `IExtensionStateStore`（追加 / 按扩展 id 读 / 读全部）入 contract 头
- [x] T1.2 `IExtensionRegistry::extension_state()`（未注入 ⇒ nullptr）

## Phase 2：实现

- [x] T2.1 新增 `src/core/extension_state_store.{h,cpp}`（**core 层**，理由见 design D6）
- [x] T2.2 写侧：`SessionManager::append_typed_entry("custom", {extension_id, payload})`
- [x] T2.3 读侧：`build_context_entries(last_entry_id())` 过滤 + 按扩展 id 聚合（追加顺序）
- [x] T2.4 写失败 / 空扩展 id ⇒ 返回 false（不静默丢）
- [x] T2.5 `ExtensionRegistry::set_extension_state_store()` 注入点（common 层只见接口）

## Phase 3：投影对齐

- [x] T3.1 `project_path` 把 `custom` / `custom_message` 认作**已知**类型（静默跳过，
      不走「未知 type ⇒ WARN」分支）—— 对齐 ADR-0079 v1.3 D18 的 entry 类型清单

## Phase 4：宿主接线

- [x] T4.1 demo：会话就绪后创建 `ExtensionStateStore` 并注入扩展注册对象

## Phase 5：守卫与门禁

- [x] T5.1 `tests/test_extension_state_store.cpp`（5 例 / 16 断言）：写成 custom entry /
      **重启后读回**（`open` + `load_jsonl`）/ 不进模型上下文 / 隔离 / 拒绝路径 /
      registry 暴露读写器
- [x] T5.2 门禁 core **309/309** + examples **44/44**；`openspec validate --strict` 实跑通过
- [x] T5.3 `adr_lint` ✓ / `docs_drift_audit` 0 DRIFT / `gen-improvement-index --check` ✓

## 遗留（**不在本 change 范围**）

- 统一注册对象（tool / command / provider / UI 四类注册面）⇒ **#52**。
- `session.before_fork` / `session.before_switch` 门控点未接线 ⇒ **未进目录**。
- hook / 扩展 handler 的**并发契约无 ADR 归属** ⇒ architect 待办（已登记）。
- 扩展状态**不跨会话**（与会话同生命周期）—— 若要「跨会话的扩展全局状态」，
  需另立设计（当前明确不做）。
