# 提案 — 扩展可持久化自定义状态（Pi #55 / 3.2b 第三段）

## Why

baseline #55「扩展可持久化自定义状态」= **❌（无）**。

现状：扩展面（#53/#54 落地后）已经能订阅事件、改写上下文、阻断工具调用，
但扩展**没有任何自己的持久化** ⇒ 扩展每次运行都从零开始（想记个 todo / 计数 /
上次看到的游标都做不到）⇒ 插件只能是「无状态反应器」。

**已有的地基**：ADR-0079 v1.3 D18 的 **append-only entry + 表驱动投影**已 ship
（`SessionManager::append_typed_entry` / `project_context`），且 `custom` 类型在
entry 类型清单内 ⇒ **不需要新造持久化**。

## What Changes

1. **契约**（`include/agenticdsl/contract/iextension_registry.h`）：
   - `IExtensionStateStore`：`append_extension_state(extension_id, payload)` /
     `read_extension_state(extension_id)` / `read_all_extension_state()`；
   - `IExtensionRegistry::extension_state()`：**未注入 ⇒ nullptr**（扩展面无状态能力）。
2. **实现**（**新增** `src/core/extension_state_store.{h,cpp}`）：
   - 写：追加一条 `type: "custom"` 的 entry（`meta` = `{extension_id, payload}`）
     ⇒ 复用 ADR-0079 v1.3 D18 的 entry 形状层，**不新造持久化格式**；
   - 读：沿当前分支的 entry 链（`build_context_entries(last_entry_id())`）过滤
     `type == "custom"` 且 `meta["extension_id"]` 匹配 ⇒ **重启后读回**；
   - **不进模型上下文**：表驱动投影只放行消息类 entry ⇒ 扩展状态不污染模型对话。
3. **投影对齐**（`src/core/session_manager.cpp`）：`custom` / `custom_message` 属
   ADR-0079 v1.3 D18 的**已知** entry 类型 ⇒ 投影**静默跳过**（此前落进
   「未知 type ⇒ 跳过 + WARN」分支 ⇒ 每写一条扩展状态就产生一条假告警）。
4. **宿主接线**（`examples/pdk_chat_demo/main.cpp`）：会话就绪后把
   `ExtensionStateStore` 注入扩展注册对象 ⇒ 插件经 `registry.extension_state()` 读写。

## Acceptance

- [x] 扩展状态落成**会话 entry**（`type: "custom"`，`meta` = `{extension_id, payload}`）
      ⇒ 与会话同生命周期（会话文件里真的有这条 entry）。
- [x] **重启后读回**：换一个 `SessionManager` 打开**同一个会话**（`open` + `load_jsonl`）
      ⇒ 之前写的状态仍能按扩展 id 读回，且**保持追加顺序**。
- [x] **不进模型上下文**：`project_context` 的投影里没有扩展状态。
- [x] 隔离：不同扩展 id 的状态互不串；`read_all_extension_state()` 按扩展 id 聚合。
- [x] 拒绝：无存储（未注入会话）/ 空扩展 id ⇒ 写入返回 false（不静默丢）。
- [x] `IExtensionRegistry::extension_state()` 未注入 ⇒ nullptr（扩展面无状态能力）。
- [x] 守卫：`tests/test_extension_state_store.cpp`（5 例 / 16 断言）。
- [x] 门禁 core **309/309** + examples **44/44**。

## Capabilities

- agent-extensions：扩展可以有**自己的持久状态**（跨重启读回）⇒ 插件从「无状态反应器」
  变成「有记忆的扩展」。

## Impact

- 新增：`src/core/extension_state_store.{h,cpp}`、`tests/test_extension_state_store.cpp`。
- 修改：`include/agenticdsl/contract/iextension_registry.h`（`IExtensionStateStore` +
  `extension_state()`）、`src/common/extensions/extension_registry.{h,cpp}`（注入点）、
  `src/core/session_manager.cpp`（投影把 `custom` 认作已知类型）、
  `examples/pdk_chat_demo/main.cpp`（宿主接线）、根 `CMakeLists.txt`（新增源文件）。
- **落点纪律**：实现放在 `src/core/`（不是 `src/common/`）—— 它依赖 `SessionManager`
  （core 层符号）⇒ 放 common 会让链接 `agenticdsl_common` 的 PDK .so 出现未定义符号。
