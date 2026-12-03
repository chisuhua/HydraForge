# 提案 — 统一注册对象（Pi #52 / 3.2b 第四段）

## Why

baseline #52「进程内扩展模型（注册 tool/command/provider/UI）」= **🟡**：
「`.so` 插件 + `DECLARE_TOOL` / `DECLARE_COMMAND`；**无统一 API 对象**」。

现状（#53/#54/#55 落地后）：

- 扩展面已经**统一**在「事件 + 状态」上了（`IExtensionRegistry` 一个对象），
  但**注册面**仍分散在各面各自的 ABI：
  - 工具：`pdk_register_tools(IToolRegistry&)`（另一个对象、另一套符号）；
  - 命令：**无 ABI**（`DECLARE_COMMAND` 只是产出 `CommandSpec`，没有注册通路）；
  - provider：`pdk_create_llm_provider(const void*)`（另一个符号，且**不**经 registry）；
- ⇒ 插件作者要记**三套**注册方式，且**命令面根本注册不了**；
- ⇒ 「进程内扩展模型」仍缺一个**统一 API 对象**。

## What Changes

1. **统一注册面**（`IExtensionRegistry` 新增 4 个方法，**默认实现**为「未注入 ⇒ 拒绝」
   ⇒ 不破坏既有实现）：
   - `register_extension_tool(name, metadata, handler)` ⇒ **转发**宿主的 `IToolRegistry`
     （与既有 `pdk_register_tools` **同一份存储** ⇒ 不是第二套工具表）；
   - `register_extension_command(spec)` ⇒ **转发**宿主的 `ICommandRegistry`
     （**命令面 ABI 由此诞生** —— 此前无规范、无通路）；
   - `register_extension_provider(name, factory)` ⇒ 按名存进注册对象；
   - `extension_provider_factory(name)` ⇒ 宿主按名取用。
2. **provider 的统一路径优先**（`PluginLoader::create_llm_provider`）：先查统一注册对象里
   注册的工厂；未注册 ⇒ 回落到既有 `pdk_create_llm_provider` 符号（**ABI 兼容**）。
   ⇒ 两条路径**同一份语义**（按插件名取工厂），**不是两套存储**。
3. **宿主注入**（`ExtensionRegistry::set_tool_registry` / `set_command_registry`）：
   转发目标由宿主注入（**非拥有**）⇒ 归属规则仍是「宿主拥有、loader 只转发」
   （ADR-0069 §8.1）。
4. **命令注册表必须早于插件加载**（demo 装配顺序修正）：插件在**加载期**注册命令 ⇒
   命令注册表必须在加载前存在 ⇒ demo 把 `CommandRegistry` 提前构造（coordinator 晚些
   经**新增**的 `CommandRegistry::set_coordinator()` 注入）。
5. **UI 面**：本仓**无 UI 扩展消费面**（`grep ui/panel/widget/status_line` 在
   contract / pdk / core 零命中）⇒ 按 #56（themes）同口径**不造死代码** ⇒
   **显式记 N/A**（理由随本 change 落库），机制保持「加一类只加一个方法」。

## Acceptance

- [x] 插件经**同一个对象**注册工具 / 命令 / provider ⇒ 三者都落到**宿主**的对应注册表
      （工具：`IToolRegistry.has_tool`；命令：`ICommandRegistry.resolve_command`；
      provider：`extension_provider_factory`）。
- [x] **工具与既有 `pdk_register_tools` 同一份存储**（不是第二套工具表）。
- [x] **命令面 ABI 诞生**：`register_extension_command` 转发宿主命令注册表
      ⇒ 插件在**加载期**就能注册 `/xxx` 命令。
- [x] provider：统一注册面注册的工厂被 `PluginLoader::create_llm_provider` **真的用上**
      （探针工厂计数 +1 ⇒ 证明走统一路径而非 legacy 符号）；未注册 ⇒ 回落到 legacy 符号。
- [x] 宿主未注入工具 / 命令注册表 ⇒ 注册**被拒**（返回 false，不静默丢）。
- [x] 守卫：`tests/test_extension_registry.cpp` 增 4 例（21→25 例）+
      `tests/test_extension_registry_e2e.cpp` 增 1 例（真实 `.so` ⇒ 3 类注册全部落到宿主）。
- [x] 门禁 core **309/309** + examples **44/44**。

## Capabilities

- agent-extensions：插件经**一个对象**注册全部扩展 ⇒ 「进程内扩展模型」有了统一 API。

## Impact

- 修改：`include/agenticdsl/contract/iextension_registry.h`（4 个统一注册方法 +
  `ExtensionProviderFactory`）、`src/common/extensions/extension_registry.{h,cpp}`
  （转发 + provider 工厂表）、`src/modules/plugin/plugin_loader.cpp`
  （`create_llm_provider` 统一路径优先）、`src/common/tools/command_registry.h`
  （**新增** `set_coordinator`）、`examples/pdk_chat_demo/main.cpp`（命令注册表提前 +
  宿主注入）、`tests/test_plugins/ext_probe/ext_probe.cpp`（探针注册三类）、
  2 个测试文件。
- **无 ABI 破坏**：新增方法都是**带默认实现**的虚函数（未注入 ⇒ 拒绝）；
  `pdk_register_tools` / `pdk_create_llm_provider` 两个既有符号保持可用。
- ⚠️ **agent 面不在本 change**：其签名归 **ADR-0053 §决策 3**（ADR-0069 §8.3 明文
  「不另写一份签名、不取代它」）⇒ 本 change **不动** agent 面。
