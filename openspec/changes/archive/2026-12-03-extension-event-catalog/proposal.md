# 提案 — 扩展事件目录与门控面（Pi #53 / 3.2b 第一段）

## Why

baseline #53「完整生命周期事件面（~35）」= **🟡（部分）**。

现状（3.2a 接通 hook 之后）：

- `IInteractionBus` 有主题，但它是**单向广播**（`emit` / `subscribe`，回调返回 `void`）
  ⇒ **订阅方没有任何办法影响执行**（不能拒绝、不能改写、不能修剪上下文）；
- 事件主题散落在**各发射点**（ADR-0068 附录 A 登记了 40+ 主题，但没有一份
  「插件能订阅哪些主题」的**机器可读目录**）⇒ 插件作者只能靠读源码猜主题名；
- `transform_context`（请求前修剪上下文）**完全不存在**。

⇒ 插件只能「旁观」，不能「参与」⇒ Pi 的扩展模型里最关键的一类（**可阻断 / 可改写的
生命周期挂钩**）在本仓不可用。

## What Changes

1. **公共契约头**（新增 `include/agenticdsl/contract/iextension_registry.h`，
   **contract 层 ⇒ 进 `PDK_CONTRACT_DEPS`（16 → 17 头）**）：
   - `extension_event_catalog()`：**目录单一真源**（15 个已接线主题 × 7 个类别 ×
     通知/门控两类语义）。⚠️ 目录**只列已接线的主题** ⇒ 插件不会订阅到沉默主题；
   - `IExtensionRegistry`：宿主拥有的**扩展注册对象**，含
     `subscribe_extension_event` / `unsubscribe_extension_event` / `dispatch_extension_event` /
     `subscribe_context_transform` / `transform_context`；
   - canonical ABI：`extern "C" void pdk_register_extension(IExtensionRegistry&)`
     （ADR-0069 §8.3「新增扩展面符号的 canonical 声明 MUST 落 contract 头」）。
2. **参考实现**（新增 `src/common/extensions/extension_registry.{h,cpp}`）：
   订阅表加锁；handler 在**锁外**调用；通知类异常 ⇒ fail-open、门控类异常 ⇒ fail-closed。
3. **loader 接线**（`plugin_loader.{h,cpp}`）：`set_extension_registry()` +
   `dlsym("pdk_register_extension")` + 转发（**不自建 registry**，ADR-0069 §8.1）
   + `any_loaded_plugin_exports_extension()` 自检。
4. **harness 接线**（`pdk/chat_session/src/agent_harness.{h,cpp}`）：
   `HarnessConfig::extension_registry`（宿主注入，non-owning）；派发点位 =
   `session.start` / `input.received` / `turn.start` / `message.assembled`（门控）/
   `model.selected` / `model.response` / `turn.decision`（门控）/
   `tool.before_call`（门控，逐调用）/ `tool.after_call` / `session.end`。
5. **两条能力**（都可在插件侧使用）：
   - `transform_context`：请求发出前**就地**修剪消息列表（剔除指定消息）；
   - `tool.before_call` 门控：**阻断一次工具调用**（被拒调用不进执行回路，但仍回填
     一条错误结果 ⇒ 模型的每个 `tool_call` 都有回填，协议不断裂）。
6. **宿主接线**（`examples/pdk_chat_demo/main.cpp`）：创建**一个**扩展注册对象，
   同时注入 loader（插件订阅）与 chat 会话（派发点）⇒ 两侧是同一张表。

## Acceptance

- [x] 目录是**单一真源**：主题唯一、7 个类别齐备、通知/门控两类语义齐备；
      按名查找命中/落空可判。
- [x] 订阅**不在目录里**的主题 MUST 被拒（返回 token 0）⇒ 插件不会订阅沉默主题。
- [x] 门控类 handler 可**拒绝**事件（`cancelled` + `cancel_reason`）；
      通知类 handler 的取消请求 MUST 被忽略。
- [x] 失败策略：通知类异常 ⇒ **fail-open**（记 warning，agent 不中断）；
      门控类异常 ⇒ **fail-closed**（事件被拒）⇒ 门控点不存在「插件抛异常就放行」的窗口。
- [x] `.so` 插件经 canonical ABI 订阅 **5 类事件**（session / turn / message / tool / model）
      ⇒ 派发后**插件侧命中计数**各 +1（真实加载 + 真实派发，不只是「注册成功」）。
- [x] `transform_context` 能**剔除指定消息** ⇒ 该消息**不出现在发给 provider 的请求里**
      （断言 provider 收到的请求，而非「变换器被调用过」）。
- [x] 门控可**阻断一次工具调用** ⇒ 工具未执行 + 回填错误结果 + 调用计数仍为 1。
- [x] 未注入扩展注册对象 ⇒ **零行为变化**（既有路径逐字不动）。
- [x] 守卫：`tests/test_extension_registry.cpp`（12 例）+ `tests/test_extension_registry_e2e.cpp`
      （2 例，真实 `.so`）+ `tests/test_pdk_chat_session_extension_events.cpp`（4 例）。
- [x] 门禁 core **308/308** + examples **44/44**。

## Capabilities

- agent-extensions：插件从「旁观者」变成「参与者」—— 能订阅生命周期事件、
  能修剪上下文、能阻断一次工具调用。

## Impact

- 新增：`include/agenticdsl/contract/iextension_registry.h`（**contract 头**）、
  `src/common/extensions/extension_registry.{h,cpp}`、
  `tests/test_plugins/ext_probe/ext_probe.cpp`（测试专用探针插件）、
  3 个测试文件。
- 修改：`include/agenticdsl/plugin/plugin_loader.h` + `src/modules/plugin/plugin_loader.cpp`、
  `pdk/chat_session/src/agent_harness.{h,cpp}`、`pdk/chat_session/src/chat_session.{h,cpp}`、
  `include/agenticdsl/pdk/chat_session.h`、`examples/pdk_chat_demo/main.cpp`、
  `scripts/sync-pdk.sh`（`PDK_CONTRACT_DEPS` 16 → 17）、
  `tests/test_sync_pdk_contract.sh`（期望值 16 → 17）、`tests/CMakeLists.txt`、
  根 `CMakeLists.txt`。
- **ABI 纪律**：新增 contract 头 ⇒ 同步 `PDK_CONTRACT_DEPS` + drift-guard 期望值
  （ADR-0069 §8.3）。
