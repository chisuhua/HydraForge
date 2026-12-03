# 任务 — 扩展 handler 组合语义与失败策略（Pi #54）

## Phase 1：契约

- [x] T1.1 `ExtensionHandlerKind`（五类）+ `ExtensionFailurePolicy`（两类）入 contract 头
- [x] T1.2 `ExtensionEvent::chain_resolved`（链式认领位）
- [x] T1.3 四参订阅重载 `subscribe_extension_event(topic, kind, policy, handler)`
- [x] T1.4 `default_handler_kind` / `default_failure_policy`（缺省推导）

## Phase 2：实现

- [x] T2.1 参考实现：按订阅语义分派（通知回滚 / 变更累积 / 链式认领短路 / 门控保留 /
      覆盖取最后写入者）
- [x] T2.2 失败策略落地（fail-open 跳过；fail-closed 在门控类主题上拒绝事件；
      通知类主题上退化为无效果）
- [x] T2.3 R5：门控理由首条保留、其余进 `warnings`
- [x] T2.4 R6：失败 handler 已做的改写回滚

## Phase 3：文档

- [x] T3.1 新增 `docs/specs/extension-events.md`（两层模型 / R1–R6 / 五类语义表 /
      失败策略表 / 派发算法 / 点位表 / 与 hook 面正交 / 并发 / 扩展作者示例）

## Phase 4：守卫与门禁

- [x] T4.1 `tests/test_extension_registry.cpp` 增 8 例（通知回滚 / 变更累积 / 链式短路 /
      覆盖最后写入者 / 门控理由首条保留 / 逐订阅失败策略 / 通知类上的 fail-closed 退化 /
      缺省语义推导）
- [x] T4.2 **既有行为不变**：#53 的 12 个用例全绿（两参订阅入口逐字保持原语义）
- [x] T4.3 门禁 core **308/308** + examples **44/44**；
      `openspec validate --strict` 实跑通过
- [x] T4.4 `adr_lint` ✓ / `docs_drift_audit` 0 DRIFT / `gen-improvement-index --check` ✓

## 遗留（**不在本 change 范围**）

- 扩展可持久化自定义状态（append entry + 恢复读）⇒ **#55**。
- 统一注册对象（tool / command / provider / UI 四类注册面）⇒ **#52**。
- `session.before_fork` / `session.before_switch` 门控点未接线 ⇒ **未进目录**。
- hook / 扩展 handler 的**并发契约无 ADR 归属** ⇒ architect 待办（已登记）。
