# 任务 — 扩展事件目录与门控面（Pi #53）

## Phase 1：契约与实现

- [x] T1.1 新增 contract 头 `include/agenticdsl/contract/iextension_registry.h`
      （目录 + `IExtensionRegistry` + canonical ABI 声明）
- [x] T1.2 新增参考实现 `src/common/extensions/extension_registry.{h,cpp}`
      （订阅表加锁 / handler 锁外调用 / fail-open vs fail-closed）
- [x] T1.3 根 `CMakeLists.txt` 把 `extension_registry.cpp` 加进 `agenticdsl_common`

## Phase 2：接线

- [x] T2.1 `plugin_loader.h/.cpp`：`set_extension_registry` + `dlsym("pdk_register_extension")`
      + 转发 + `any_loaded_plugin_exports_extension()`（含非 Linux stub）
- [x] T2.2 `agent_harness.h/.cpp`：`HarnessConfig::extension_registry` + 10 个派发点位
- [x] T2.3 `chat_session.h/.cpp`：`ChatSession::set_extension_registry` 转发
- [x] T2.4 `examples/pdk_chat_demo/main.cpp`：创建**一个** registry，注入 loader + 会话；
      卸载前 `clear()`

## Phase 3：守卫

- [x] T3.1 `tests/test_extension_registry.cpp`（12 例）：目录 / 订阅 / 门控 / 失败策略 /
      transform / 退订 / 顺序
- [x] T3.2 `tests/test_plugins/ext_probe/ext_probe.cpp` + `tests/CMakeLists.txt`：
      测试专用探针插件（SHARED）
- [x] T3.3 `tests/test_extension_registry_e2e.cpp`（2 例）：真实 `.so` 加载 + 5 类事件命中
      + transform 剔除消息 + 未注入时零订阅
- [x] T3.4 `tests/test_pdk_chat_session_extension_events.cpp`（4 例）：harness 派发 5 类事件 /
      transform 作用在 provider 请求 / 门控阻断工具调用 / 未注入零行为变化

## Phase 4：门禁与同步

- [x] T4.1 `scripts/sync-pdk.sh`：`PDK_CONTRACT_DEPS` 16 → 17 头
- [x] T4.2 `tests/test_sync_pdk_contract.sh`：期望值 16 → 17（含正则枚举）
- [x] T4.3 门禁：core **308/308** + examples **44/44**
- [x] T4.4 `openspec validate 2026-12-03-extension-event-catalog --strict` 实跑通过

## 遗留（**不在本 change 范围**，已登记）

- 五类组合语义 + per-subscription 失败策略 + 语义文档 ⇒ **#54**（下一 change）。
- 扩展可持久化自定义状态（append entry + 恢复读）⇒ **#55**。
- 统一注册对象（tool / command / provider / UI 四类注册面）⇒ **#52**。
- `session.before_fork` / `session.before_switch` 门控点（fork / switch 路径未接线）
  ⇒ **未进目录**（目录只列已接线主题）⇒ 留给后续 change。
- hook / 扩展 handler 的**并发契约无 ADR 归属** ⇒ architect 待办
  （已登记在 `coding-agent-extension-surface` 提案）。
