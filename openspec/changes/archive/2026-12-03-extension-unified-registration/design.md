# 设计 — 统一注册对象（Pi #52）

## D1. 统一对象 = `IExtensionRegistry`（**不新建第四个 registry**）

#53 起，扩展面已经有了一个宿主拥有的对象（`IExtensionRegistry`：事件 + 状态）。
⇒ **统一注册面**在**同一个对象**上扩展，而不是再造一个「注册 registry」。

**为什么不再造一个**：仓库里已有 4 个名字带 registry 的类型（`IToolRegistry` /
`ICommandRegistry` / `IAgentRegistry` / `IExtensionRegistry`）⇒ 再加一个 = 第 5 个
⇒ 混淆源（metis 在 3.2a 已指出过这一点）。

## D2. 工具注册：**转发**，不复制

`register_extension_tool` ⇒ 转发给宿主的 `IToolRegistry`。

⚠️ 这与既有 `pdk_register_tools(IToolRegistry&)` **写的是同一份存储** ⇒
「两套工具表」的风险为零（工具表始终只有一份）。

**被否的替代方案**：让统一对象**自己**存一份工具表，再由宿主同步 ⇒ 两份真相 +
同步时序问题（且工具的治理路径在 `IToolRegistry` 侧 ⇒ 绕过治理）。

## D3. 命令注册：**命令面 ABI 由此诞生**

此前 `DECLARE_COMMAND` 只产出 `CommandSpec`（值类型），**没有注册通路**
（roadmap 3.2b：「command 面 ABI：`pdk_register_commands(ICommandRegistry&)`（无规范，D3-A 定）」）。

⇒ 本 change 用**统一对象的注册方法**承载命令面：
`register_extension_command(spec)` ⇒ 转发宿主的 `ICommandRegistry`。

**为什么不用独立的 `pdk_register_commands` 符号**：那会多一套符号 + 一套实参转发，
而统一对象已经承载了插件的注册入口 ⇒ 再加一个符号 = 插件要记两套注册方式
（正是 #52 要消灭的东西）。

⚠️ **签名归属**：ADR-0069 §8.3 规定「新增扩展面符号的 canonical 声明必须在 contract 头」
⇒ 本 change 的注册方法声明在 `include/agenticdsl/contract/iextension_registry.h` ✓；
而 **agent 面不在此列**（其签名归 ADR-0053 §决策 3 ⇒ 不另定、不取代）。

## D4. provider：**统一路径优先**，legacy 回退

`PluginLoader::create_llm_provider(plugin_name, config)`：

1. 先查**统一注册对象**里注册的工厂（插件经 `pdk_register_extension` 注册的）；
2. 未注册 ⇒ 回落到既有 `pdk_create_llm_provider` 符号（**ABI 兼容**）。

⇒ **两条路径同一份语义**（按插件名取工厂）⇒ **不是两套存储**；
且新插件只需统一对象一条路。

⚠️ `ExtensionProviderFactory` 的形态与 legacy 符号**刻意一致**
（吃不透明配置指针、返回 provider 实例）⇒ 插件从 legacy 迁到统一路径时**只改调用点**。

## D5. 装配顺序：命令注册表必须早于插件加载

插件在**加载期**（`pdk_register_extension` 被 loader 调用时）注册命令 ⇒
宿主的 `ICommandRegistry` 必须**已经存在**。

demo 的现状：`CommandRegistry` 在**插件加载之后**构造（因为它的 ctor 要一个
`ToolCoordinator`，而 coordinator 要 session id ⇒ 晚）。

⇒ **修正**：demo 把 `CommandRegistry` **提前**构造（coordinator 为 null），
coordinator 就绪后经**新增**的 `CommandRegistry::set_coordinator()` 注入。

**为什么用 setter 而不是改 ctor**：ctor 传 coordinator 是既有形态（多处调用）；
`set_coordinator` 是**增量**且语义清晰（命令是**调用时**才取 coordinator ⇒
换 coordinator 不影响已注册命令的 spec）。

## D6. UI 面：显式 N/A（不造死代码）

baseline #52 列了 4 类（tool / command / provider / **UI**）。
本仓**没有 UI 扩展消费面**：`grep -riE "\bui\b|panel|status_line|widget"` 在
`include/agenticdsl/contract/` + `include/agenticdsl/pdk/` + `src/core/` **零命中**
⇒ 按 #56（themes）同口径：**该类别不存在 ⇒ 不造死代码 ⇒ 显式记 N/A**。

机制保持可扩展：将来加 UI 面 = 在统一对象上**加一个方法** + 在宿主实现里转发
（不涉及插件 ABI 的形状变更）。

## D7. 失败策略：未注入 ⇒ **拒绝**（不静默丢）

宿主未注入工具 / 命令注册表时，注册返回 `false` ⇒ 插件能知道「没注册上」
（静默丢 = 插件以为注册成功 ⇒ 运行时才炸）。

provider 注册不依赖宿主注入（存在注册对象里）⇒ 只在「名为空 / 工厂为空」时拒绝。
