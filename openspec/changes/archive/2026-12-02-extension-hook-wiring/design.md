# Design — Phase 3.2a（D3-B）：接通 hook 通路

## 判据来源

- ADR-0069 §决策 7 条件 6（三条腿，可机判）+ §决策 8（8.1 归属 / 8.2 分阶段 / 8.3 ABI）。
- `.rddf/improvements/coding-agent-extension-surface.md` 的 3.2a AC（含 metis 加固项）。
- `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §五 3.2a 六件套。

## 决策

### D1 — registry 归属：宿主注入，loader 只加载

`PluginLoader` 新增非拥有 setter：

```cpp
void set_hook_registry(::agenticdsl::IToolHookRegistry* registry);
bool any_loaded_plugin_exports_hooks() const;
```

`load_so` 在 `pdk_register_tools` 之后：

```cpp
using RegisterHooksFn = void (*)(::agenticdsl::IToolHookRegistry&);
auto* fn = reinterpret_cast<RegisterHooksFn>(dlsym(handle, "pdk_register_hooks"));
if (fn) {
  if (impl_->hook_registry_) fn(*impl_->hook_registry_);   // 宿主转发
  else log_warn("... no IToolHookRegistry injected — hooks not registered");
}
```

**被否方案**：loader 自建 registry（ADR-0069 §8.1 明文否决）；每插件私有 registry（priority 无法全局排序）。

### D2 — canonical ABI 声明落既有 contract 头

在 `include/agenticdsl/contract/itool_hook_registry.h` 的 `namespace agenticdsl` 之外补：

```cpp
extern "C" void pdk_register_hooks(::agenticdsl::IToolHookRegistry& registry);
```

插件 include 该头，不再各自 `extern "C"` 声明（`pdk/budget_agent/src/hooks.cpp` 的定义与声明兼容）。

### D3 — 多实例：同一个 registry 注入所有 coordinator

- `CoordinatorBackend` 增 `set_hook_registry()`，转发给内部自构的 `coordinator_`；
- demo 在装配点注入两处：`tool_backend`（chat 主路径）+ `engine->get_tool_coordinator()`（command/DSL）；
- 新增纯函数 `check_hook_wiring(HookWiringState)` 自检，两个触发条件：
  ① 有插件导出 `pdk_register_hooks` 而 registry 未注入；
  ② registry 已注入但 chat 路径无 backend / command 路径无 coordinator。
- **禁止**做进程级 Meyers 单例（「宿主拥有」= 寿命与所有权，不是全局唯一）。

### D4 — 失败语义与判据

Deny 走既有 `ToolResult::error(ErrorCode::PermissionDenied, ...)` 并 emit `tool.audit.denied`；
registry 把 `deny_reason` 前缀为 `[pre_hook_<seq>] `，payload `meta.reason` 因此可归因。
测试必须比较 `error_code`（Deny=PermissionDenied vs 未注册=Unknown），不能只比较「调用计数不变」。

### D5 — hook 寿命 × dlclose

`IToolHookRegistry` 增 **非纯虚** `virtual void clear() {}`（避免破坏既有 6 个测试 mock 实现），
`ToolHookRegistry` 覆盖为真正清空。契约：宿主在卸载插件（`dlclose`）前必须 `clear()`；
demo 在 `unload_all_plugins` 之前调用。

### D6 — manifest_validator 顺带修复

`entry_tool ∉ provided_tools` 时记 error 后**不提前返回**，继续校验后续可选字段；
函数末尾 `result.valid = result.errors.empty()`（原为无条件 true，仅在提前 return 之外可达）。

## 验证

- 单元：`test_hook_wiring`（纯函数两触发条件）、`test_pdk_manifest_validator`（entry_tool 继续校验）。
- 集成：`test_hook_wiring_e2e`（loader 真实加载 budget_agent + 两路径共享 registry + deny/未注册区分 + clear）。
- 协议：`test_pdk_chat_session_hook_result_rewrite`（AgentHarness + CoordinatorBackend + post-hook，
  断言下一轮 `role:"tool"` 消息内容为改写值）。
- 门禁：core `ctest -LE must_realllm` + examples 树全绿。
