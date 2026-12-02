# Proposal — Phase 3.2a（D3-B）：接通 hook 通路

## Why

`ToolCoordinator` 的 pre/post hook 中间件（ADR-0069）自 2026-08-04 起就存在，但**生产链路上从未执行过**：

- `src/modules/plugin/plugin_loader.cpp` 的 dlsym 清单只含 5 个符号，**不含 `pdk_register_hooks`**；
- `ToolCoordinator::set_hook_registry` 在 `src/` `pdk/` `examples/` **零调用方** ⇒ `hook_registry_` 恒 `nullptr`；
- `pdk/budget_agent/src/hooks.cpp` 已导出 `pdk_register_hooks`，但没人加载它；
- 唯一覆盖该符号的 `tests/test_budget_agent_hooks.cpp` 是**自备 registry + 直接 dlopen** 的私有接线，
  不构成生产通路证据。

根因不是实现质量，而是 ADR 只定义了「hook 怎么注册」，没有定义「谁加载注册符号、谁拥有 registry」。
ADR-0069 §决策 8（2026-12-02 签批）已裁定：**registry 由宿主注入，loader 只负责 dlsym 并调用**。
本 change 是该决策的首片（D3-B）实施。

Pi 条目 **#36**（调用前 block/改参 + 结果可改）的本体就是 hook 面 ⇒ 不做本 change，#36 不可能转 ✅。

## What Changes

1. **PluginLoader 接收宿主 hook registry**（新增 setter，node 0）：`set_hook_registry()` +
   `any_loaded_plugin_exports_hooks()`；`load_so` 在 `pdk_register_tools` 之后 dlsym
   `pdk_register_hooks` 并用**宿主转发**的 registry 调用它。未注入 ⇒ 不注册（零行为变化）。
2. **canonical ABI 声明落 contract 头**（node 1）：补进**既有**
   `include/agenticdsl/contract/itool_hook_registry.h`（不新建头）。
3. **loader dlsym 并调用**（node 2）：`dlsym(handle, "pdk_register_hooks")`，实参来自宿主。
4. **`CoordinatorBackend` hook registry 透传**（node 3）：其内部 `coordinator_` 当前外部不可达，
   不补这件则 chat 主路径永远没 hook（治理倒置）。
5. **宿主把同一个 `IToolHookRegistry` 注入两处 `ToolCoordinator`**（node 4）：
   `CoordinatorBackend`（chat 主路径）+ `DSLEngine` 持有的 coordinator（command/DSL 路径），
   并在装配点自检（两个触发条件：① registry 未注入；② 已注入但某路径无 coordinator）。
6. **E2E 与行为判据**（node 5）：经 PluginLoader 真实加载 `budget_agent` → 超限 Deny →
   `tool.audit.denied` 且 payload 可归因到 hook 名 + `deny_reason`；同一宿主 registry 令 chat 与
   command 两条路径各触发一次 Deny；Deny 与「工具未注册」用 `error_code` 区分。
7. **hook 寿命 × 插件卸载**（node 6）：`IToolHookRegistry` 增 `clear()`（非纯虚，默认 no-op）；
   `ToolHookRegistry` 实现清空；demo 在 `dlclose` 前清空，避免悬垂函数指针。
8. **顺带缺陷修复**：`manifest_validator.cpp` 在 `entry_tool` 校验失败后提前 return，
   吞掉后续可选字段校验 ⇒ 记 error 后继续走完。

## Acceptance Criteria

- [ ] **loader 腿**：`grep -c 'dlsym(handle, "pdk_register_hooks")' src/modules/plugin/plugin_loader.cpp` ≥ 1，
      且实参来自宿主转发（`set_hook_registry` 注入的 registry，不是 loader 自建）。
- [ ] **宿主腿**：`grep -c 'set_hook_registry(' examples/pdk_chat_demo/main.cpp` ≥ 1（带左括号，
      注释不计）；同一 registry 注入 chat 后端与 engine coordinator 两处。
- [ ] **E2E 腿**：经 `PluginLoader` 真实加载 `budget_agent` → 超预算调用被 pre-hook Deny →
      `ok=false` + `error_code==PermissionDenied` + 发出 `tool.audit.denied`，且 payload 的 `reason`
      可归因到 hook 名（`pre_hook_<seq>`）与 `deny_reason`（`budget exceeded`）。
- [ ] **同一 registry 的行为证明**：一个 hook 令同一次运行内 chat 路径（`CoordinatorBackend`）与
      command/DSL 路径（engine `ToolCoordinator`）**各触发一次** Deny。
- [ ] **区分 deny 与未注册**：未注册工具的 `error_code` ≠ `PermissionDenied`，且不产生 deny 事件。
- [ ] **post-hook 改写对模型可见**：`role:"tool"` 回填消息的内容是 post-hook 改写后的值
      （断言下一轮请求的消息内容，不是只断言 hook 返回值）。
- [ ] **未注入 ⇒ 零行为变化**：loader 不注入 registry 时插件加载成功、hook 不注册、调用不被拦截。
- [ ] **卸载安全**：`clear()` 后 hook 不再触发；demo 在 `dlclose` 前清空；无悬垂调用。
- [ ] **WARN 自检**：两个触发条件均有确定性断言（纯函数 `check_hook_wiring` 的返回消息）。
- [ ] `manifest_validator` 在 `entry_tool` 非法时仍继续校验后续可选字段。
- [ ] 门禁零回归：core `ctest -LE must_realllm` + examples 树全绿；新增测试已注册。

## Impact

- **改动面**：`include/agenticdsl/contract/itool_hook_registry.h`、`include/agenticdsl/plugin/plugin_loader.h`、
  `src/modules/plugin/plugin_loader.cpp`、`src/common/tools/{tool_hook_registry,coordinator_backend,hook_wiring}.*`、
  `examples/pdk_chat_demo/main.cpp`、`src/modules/pdk/manifest_validator.cpp` + 测试。
- **兼容性**：全部为 additive（新 setter / 新非纯虚方法 / 新查询）；未注入 registry 时行为与今天完全一致。
- **风险**：治理面 —— 禁止 loader 自建 registry（ADR-0069 §8.1 明文否决）；host 必须注入**同一个**
  registry 到所有 coordinator 实例，否则出现「chat 有 hook / command 没有」的静默倒置。
- **估时**：≈2 人日（六件套 + 测试）。
