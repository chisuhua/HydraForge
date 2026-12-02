# Spec — Phase 3.2a（D3-B）：接通 hook 通路

## ADDED Requirements

### Requirement: PluginLoader 必须转发宿主注入的 hook registry

`PluginLoader` MUST 提供非拥有的 hook registry 注入入口（`set_hook_registry`）。
`load_so` MUST 在调用插件的 `pdk_register_tools` 之后 dlsym `pdk_register_hooks`，
并以**宿主注入的 registry** 作为实参调用它。

未注入 registry 时，loader MUST NOT 自建 registry，MUST NOT 调用 `pdk_register_hooks`，
加载行为 MUST 与改动前一致（零行为变化）。

loader MUST 能报告「已加载插件中是否有导出 `pdk_register_hooks` 的插件」。

#### Scenario: 注入 registry 后插件 hook 被注册

- GIVEN 宿主构造一个 `IToolHookRegistry` 并注入 loader
- WHEN `load_so` 加载导出 `pdk_register_hooks` 的 `budget_agent`
- THEN 该插件的 pre-hook MUST 出现在 registry 中
- AND 超预算调用 MUST 被该 hook 拒绝

#### Scenario: 未注入 registry 时 hook 不注册且加载照旧

- GIVEN 宿主未注入 hook registry
- WHEN `load_so` 加载导出 `pdk_register_hooks` 的插件
- THEN 加载 MUST 成功
- AND MUST NOT 注册任何 hook（后续调用不被拦截）

### Requirement: canonical hook ABI 声明必须位于 contract 头

`pdk_register_hooks` 的规范声明 MUST 位于既有 contract 头
`include/agenticdsl/contract/itool_hook_registry.h`，插件 MUST include 该头而 MUST NOT 各自重复声明。

#### Scenario: 插件使用契约层声明

- GIVEN `pdk/budget_agent/src/hooks.cpp` include contract 头
- WHEN 编译该插件
- THEN 其 `pdk_register_hooks` 定义 MUST 与契约层声明签名一致
- AND loader 经 dlsym 调用 MUST 成功

### Requirement: 宿主必须把同一个 registry 注入所有 ToolCoordinator 实例

宿主 MUST 将**同一个** `IToolHookRegistry` 注入其拥有的每一个 `ToolCoordinator`
（含 `CoordinatorBackend` 内部自构的 coordinator 与 engine 持有的 coordinator）。
`CoordinatorBackend` MUST 提供透传入口。

#### Scenario: chat 与 command 两条路径各触发一次 Deny

- GIVEN 宿主向 `CoordinatorBackend` 与 engine `ToolCoordinator` 注入了同一个 registry
- AND 该 registry 中注册了一个拒绝某工具的 pre-hook
- WHEN 同一次运行内 chat 路径与 command/DSL 路径各调用该工具一次
- THEN 两次调用 MUST 都被拒绝
- AND MUST 产生两条 `tool.audit.denied` 事件

### Requirement: Deny 必须可归因且可与「工具未注册」区分

pre-hook Deny 时，协调器 MUST 返回 `ok=false` 且 `error_code == PermissionDenied`，
并 MUST 发出 `tool.audit.denied`，其 payload MUST 可归因到 hook 名与 `deny_reason`。

「工具未注册」MUST NOT 被当作 hook Deny：其 `error_code` MUST 不同于 `PermissionDenied`。

#### Scenario: 超预算 Deny 的 payload 可归因

- GIVEN 经 PluginLoader 加载的 `budget_agent` pre-hook 已注册
- AND 预算被设为 0
- WHEN 执行一次工具调用
- THEN 结果 `error_code` MUST 为 `PermissionDenied`
- AND `tool.audit.denied` 的 `reason` MUST 同时含 hook 名（`pre_hook_`）与 `budget exceeded`

#### Scenario: 未注册工具不是 hook Deny

- GIVEN hook 已注册但预算充足
- WHEN 调用一个未注册的工具
- THEN 结果 MUST 失败
- AND `error_code` MUST NOT 为 `PermissionDenied`
- AND MUST NOT 产生该次调用的 `tool.audit.denied`

### Requirement: post-hook 改写必须对模型的下一轮可见

当 post-hook 修改工具结果时，`role:"tool"` 回填消息 MUST 携带改写后的结果，
使模型下一轮看到的是改写值而不是原始值。

#### Scenario: 下一轮请求包含改写后的工具结果

- GIVEN harness 已注入带 post-hook 的工具执行后端
- AND 第一轮 provider 响应请求调用某工具
- WHEN harness 执行该调用并进入第二轮
- THEN 第二轮请求中对应 `role:"tool"` 消息的内容 MUST 含改写值
- AND MUST NOT 含被改写的原始值

### Requirement: 卸载插件前必须清空 hook registry

`IToolHookRegistry` MUST 提供清空能力（默认实现可为 no-op），`ToolHookRegistry` MUST 真正清空。
宿主 MUST 在 `dlclose` 插件前清空 registry，使 hook 函数指针不再被调用。

#### Scenario: 清空后 hook 不再触发

- GIVEN registry 中有来自插件的 pre-hook
- WHEN 宿主调用 `clear()`
- THEN 同一工具的调用 MUST NOT 再被该 hook 拒绝
- AND 随后卸载插件 MUST NOT 触发悬垂调用

### Requirement: 装配自检必须覆盖两种治理倒置

宿主装配后 MUST 自检并向 stderr 告警（MUST NOT 失败启动），覆盖：
① 有插件导出 `pdk_register_hooks` 而 registry 未注入；
② registry 已注入但 chat 路径无工具执行后端，或 command/DSL 路径无 coordinator。

#### Scenario: 两个触发条件都产生告警

- GIVEN 自检输入分别为「未注入 registry」与「已注入但 chat 无 backend」
- WHEN 调用自检
- THEN 两种情况 MUST 各自返回一条可断言的告警消息
- AND 装配完整时 MUST 返回空

### Requirement: manifest 校验在 entry_tool 非法时必须继续校验后续字段

`entry_tool` 不在 `provided_tools` 中时，校验器 MUST 记录该错误并继续校验后续可选字段
（`capabilities` / `interface_versions` / schemas 等），MUST NOT 提前返回。

#### Scenario: entry_tool 非法不掩盖后续字段错误

- GIVEN manifest 的 `entry_tool` 不在 `provided_tools` 中，且 `trust_level` 为非法值
- WHEN 校验
- THEN 结果 MUST 无效
- AND 错误集合 MUST 同时含 `entry_tool` 与 `trust_level` 两条

#### Scenario: 仅 entry_tool 非法也判定无效

- GIVEN manifest 的 `entry_tool` 不在 `provided_tools` 中，其余字段全部合法
- WHEN 校验
- THEN 结果 MUST 无效（不得因继续校验而误判有效）
