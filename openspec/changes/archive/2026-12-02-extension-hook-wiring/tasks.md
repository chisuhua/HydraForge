# Tasks — Phase 3.2a（D3-B）：接通 hook 通路

> TDD 顺序：先写失败用例（预期红），再实现，最后全量门禁。
> 六件套编号沿用 roadmap §五 3.2a（0-6）。

## 1. RED：先落用例

- [x] 1.1 `tests/test_hook_wiring.cpp`：纯函数 `check_hook_wiring` 两触发条件 + 装配完整为空。
- [x] 1.2 `tests/test_hook_wiring_e2e.cpp`：
      loader 真实加载 `budget_agent` → 超预算 Deny（error_code + payload 归因）/
      同一 registry 在 chat 与 command 两条路径各 Deny 一次 / 未注入 registry 零行为变化 /
      未注册工具 ≠ PermissionDenied / `clear()` 后不再拦截。
- [x] 1.3 `tests/test_pdk_chat_session_hook_result_rewrite.cpp`：AgentHarness + CoordinatorBackend +
      post-hook 改写，断言第二轮 `role:"tool"` 消息内容为改写值。
- [x] 1.4 `tests/test_pdk_manifest_validator.cpp` 增两例：entry_tool 非法 + trust_level 非法（双错误）；
      仅 entry_tool 非法（valid=false）。
- [x] 1.5 `tests/CMakeLists.txt`：为 `test_hook_wiring_e2e` 复用 budget_agent .so 路径宏（+ `dl`）。
- [x] 1.6 跑上述用例确认**红**（记录失败形态）。

## 2. GREEN：实现

- [x] 2.0 `PluginLoader::set_hook_registry` + `any_loaded_plugin_exports_hooks`；
      `ItoolHookRegistry*` 进 Impl；`load_so` dlsym + 调用（宿主转发）；未注入不调用。
- [x] 2.1 `itool_hook_registry.h` 补 `extern "C" void pdk_register_hooks(IToolHookRegistry&)` 声明。
- [x] 2.2 `load_so` 调用点（同 2.0 实现的一部分，单独勾选以便复核）。
- [x] 2.3 `CoordinatorBackend::set_hook_registry` 透传给内部 coordinator。
- [x] 2.4 `main.cpp`：宿主构造 `ToolHookRegistry` → 注入 loader / backend / engine coordinator；
      装配后自检 WARN（走 `check_hook_wiring`）；卸载前 `clear()`。
- [x] 2.5 `HookWiringState` + `check_hook_wiring` 实现（`src/common/tools/hook_wiring.*`）。
- [x] 2.6 `IToolHookRegistry::clear()`（非纯虚默认 no-op）+ `ToolHookRegistry::clear()` 覆盖。
- [x] 2.7 `manifest_validator.cpp`：entry_tool 错误后继续；末尾 `valid = errors.empty()`。
- [x] 2.8 全量构建 `cmake -S . -B build-test && cmake --build build-test -j4`（0 error）。

## 3. 验证

- [x] 3.1 新用例全绿；`ctest -R "hook_wiring|hook_result_rewrite|pdk_manifest_validator"`。
- [x] 3.2 门禁：`ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`。
- [x] 3.3 examples 树：`ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm`。
- [x] 3.4 三腿 grep 取证（loader / 宿主 / E2E）写入结论。
- [x] 3.5 `python3 tools/adr_lint.py`、`python3 tools/docs_drift_audit.py`、`python3 tools/gen-improvement-index.py --check`。

## 4. 收口

- [x] 4.1 ADR-0069 §决策 7 条件 6 勾选 + 证据（事实登记）。
- [x] 4.2 `.rddf/improvements/coding-agent-extension-surface.md` 3.2a 段状态更新。
- [x] 4.3 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` 与覆盖率复算（#36 → ✅，O1 45）。
- [x] 4.4 `openspec validate 2026-12-02-extension-hook-wiring --strict`（实跑）。
- [x] 4.5 归档（`git add -f`）+ `docs/active-status.md` 登记。
