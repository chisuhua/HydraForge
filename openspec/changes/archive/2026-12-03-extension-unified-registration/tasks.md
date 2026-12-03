# 任务 — 统一注册对象（Pi #52）

## Phase 1：契约

- [x] T1.1 `ExtensionProviderFactory`（与 legacy `pdk_create_llm_provider` 同形态）
- [x] T1.2 `IExtensionRegistry` 新增 4 个统一注册方法（**带默认实现** ⇒ 无 ABI 破坏）：
      `register_extension_tool` / `register_extension_command` /
      `register_extension_provider` / `extension_provider_factory`
- [x] T1.3 contract 头 include `icommand_registry.h`（CommandSpec）+ `itool_registry.h`
      （ToolFunc / ToolMetadata）

## Phase 2：实现

- [x] T2.1 `ExtensionRegistry::set_tool_registry` / `set_command_registry`（宿主注入，非拥有）
- [x] T2.2 工具注册**转发**宿主 `IToolRegistry`（与既有 `pdk_register_tools` 同一份存储）
- [x] T2.3 命令注册**转发**宿主 `ICommandRegistry`（**命令面 ABI 由此诞生**）
- [x] T2.4 provider 工厂按名存储 + 按名取回
- [x] T2.5 未注入 ⇒ 注册**被拒**（false，不静默丢）
- [x] T2.6 `PluginLoader::create_llm_provider`：**统一路径优先**，未注册 ⇒ 回退 legacy 符号

## Phase 3：装配顺序修正

- [x] T3.1 `CommandRegistry::set_coordinator()`（**新增**，additive）
- [x] T3.2 demo：命令注册表**提前**构造（插件加载前）+ coordinator 晚些注入；
      工具 / 命令注册表注入扩展注册对象

## Phase 4：守卫

- [x] T4.1 `tests/test_extension_registry.cpp` 增 4 例（工具转发 / 未注入拒绝 /
      命令转发 / provider 工厂表）⇒ 25 例
- [x] T4.2 `tests/test_extension_registry_e2e.cpp` 增 1 例（真实 `.so` ⇒ 工具 / 命令 /
      provider 三类注册**全部落到宿主**；provider 探针计数 +1 证明走统一路径）
- [x] T4.3 探针插件 `tests/test_plugins/ext_probe/ext_probe.cpp` 注册三类扩展
- [x] T4.4 门禁 core **309/309** + examples **44/44**；`openspec validate --strict` 实跑

## Phase 5：收口

- [x] T5.1 as-built §二.22 + §三 覆盖率复算
- [x] T5.2 improvement AC 更新 + `gen-improvement-index.py`
- [x] T5.3 `adr_lint` ✓ / `docs_drift_audit` 0 DRIFT / `gen-improvement-index --check` ✓

## 遗留（**不在本 change 范围**）

- **agent 面**：签名归 **ADR-0053 §决策 3**（ADR-0069 §8.3 明文「不另写一份签名、
  不取代它」）⇒ 本 change **不动** agent 面。
- **UI 面**：本仓无 UI 扩展消费面 ⇒ **显式 N/A**（理由见 design D6）⇒ 不造死代码。
- `session.before_fork` / `session.before_switch` 门控点未接线 ⇒ **未进目录**。
- hook / 扩展 handler 的**并发契约无 ADR 归属** ⇒ architect 待办（已登记）。
