# sdk-plugin-discovery

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: SDK prefix 插件发现断链：插件装在 lib/pdk/<name>/，loader 不认 prefix 且不递归
**Baseline items**: （无）

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-16；AC-1…AC-4 全兑现 —— 见各条证据）

## Why

**SDK 把插件装到了 prefix，但 `PluginLoader` 不认那个路径** ⇒ 下游（AgentForge）经
`find_package(hydraforge)` 消费时，「默认发现」拿不到任何插件，只能手拼 per-plugin 路径。

实测（2026-12-15/16）：

- SDK 的 `cmake --install` 把 6 个插件装到 `<prefix>/lib/pdk/<name>/libX.so`
  （`pdk/{budget_agent,fs_tools,loop_agent,provider_agent,session_agent,shell_tools}/CMakeLists.txt`
  的 `install(TARGETS ... DESTINATION lib/pdk/<name>)`；`build-test/install_manifest.txt` 6 条）。
- `PluginLoader::get_search_paths()`（`src/modules/plugin/plugin_loader.cpp:208-242`）只认：
  `HYDRAFORGE_PLUGIN_PATH`（`:` 分隔）→ `./plugins/`（受项目信任门控）→ `~/.hydraforge/plugins/`
  → `/usr/local/lib/hydraforge/plugins/`。**不含安装 prefix**。
- `load_all` 只扫每个目录**一层**的 `*.so`（`plugin_loader.cpp:534-556`，`directory_iterator`
  不递归）⇒ 即使把 `<prefix>/lib/pdk` 塞进 `HYDRAFORGE_PLUGIN_PATH`，也扫不到
  `<prefix>/lib/pdk/fs_tools/libFSTools.so`。
- SDK 的 `cmake/hydraforgeConfig.cmake.in` 只导出 `hydraforge_SDK_LIBRARIES` /
  `hydraforge_SDK_INCLUDE_DIRS`，**没有插件目录变量**。

**为什么现在做**：AgentForge 的 Sprint 26「用户插件加载（`PluginLoader`）」与工具面
（fs/shell 插件）都走这条路；现状 = 下游要自己写死 6 个子目录路径。

## What Changes

把「安装布局」与「发现路径」接上（方案待 design 定，候选）：

- **(a) loader 认 prefix**：`get_search_paths()` 增加安装 prefix 下的插件目录（来源 = SDK Config/
  环境变量/编译期 define），并支持 `<prefix>/lib/pdk/<name>/` 的**逐子目录**扫描；
- **(b) Config 导出变量**：`hydraforgeConfig.cmake.in` 导出 `hydraforge_SDK_PLUGIN_DIRS`，
  下游把该列表喂给 `PluginLoader`；
- **(c) 统一安装布局**：把插件装进单层目录（如 `<prefix>/lib/hydraforge/plugins/*.so`），
  与既有系统目录约定（`/usr/local/lib/hydraforge/plugins/`）保持一致。

明确要求：**不得**改变既有信任门控语义（`./plugins/` 受项目信任判定；`set_include_project_scope`）。

**明确不做**：
- 不改插件 ABI / manifest 契约；
- 不把 `pdk/model_router` 加进来（另见 `pdk-model-router-release-face`）。

## Acceptance Criteria

- [x] **AC-1** 从 SDK 安装 prefix **默认发现**即可加载已装插件（不手拼 per-plugin 路径、
      不设 `HYDRAFORGE_PLUGIN_PATH`）：`verify_sdk_package.sh --consume` 的 consumer 加载
      `fs_tools` 成功并 `has_tool("fs/read")`。
      > **✅ 2026-12-16 达成**：consumer 安装到 `$PREFIX/bin/sdk_consumer` 后运行（无 `HYDRAFORGE_PLUGIN_PATH`）
      > ⇒ 输出 `plugins_loaded=5 has_fs_read=yes`（fs/shell/budget/session/provider 均加载；`loop_agent` 因 consumer
      > 静态链接未引用 `DSLEngine::run` 不加载 — 非 AC 判据）。`PluginLoader` 由 `/proc/self/exe` 推导
      > `<exe_dir>/../lib/pdk` 并扫一层子目录（`load_all`）；`hydraforge::runtime` INTERFACE 增加 `--export-dynamic`。
- [x] **AC-2** 既有信任门控 / 路径白名单语义零回归（现有 plugin 相关 ctest 全绿）。
      > **✅ 2026-12-16 实测**：ctest `-LE must_realllm` 376/376 PASS（含 `test_plugin_loader` /
      > `test_pdk_chat_session_project_scope_gate` 等）。白名单为 SDK 根追加同一推导（与发现路径一致）。
- [x] **AC-3** 安装前缀下的插件目录在 SDK 文档 / `cmake/hydraforgeConfig.cmake.in` 中写明
      （有变量就给变量）。
      > **✅ 2026-12-16 达成**：`hydraforgeConfig.cmake.in` 导出 `hydraforge_SDK_PLUGIN_ROOT`；
      > `docs/guides/plugin-and-agent-architecture.md` §2.4 补搜索路径优先级 + SDK prefix 发现说明。
- [x] **AC-4** 守卫有判别力：去掉发现路径 ⇒ AC-1 必须变红（突变体 / 负向对照）。
      > **✅ 2026-12-16 突变体实测**：临时删掉 `get_search_paths()` 的 SDK 根块 → 重建 → `verify_sdk_package.sh --consume`
      > 报 `plugins_loaded=0 has_fs_read=no` 并 **FAIL**；恢复后复测通过。

## Capabilities

- 下游 `find_package(hydraforge)` 后一条默认路径可用插件，无需硬编码安装布局。
- SDK 包「装了什么就能被谁发现」一致。

## Impact

- **改动面**：`src/modules/plugin/plugin_loader.cpp` · `cmake/hydraforgeConfig.cmake.in` ·
  根 `CMakeLists.txt`（SDK 块）· `scripts/verify_sdk_package.sh` · `pdk/*/CMakeLists.txt`（若选 (c)）。
- **风险**：`get_search_paths()` 被 `load_all` 与测试共用 ⇒ 加目录可能影响搜索顺序；需保序（env 最高优先级不变）。
- **估时**：0.5–1 天。
- **依赖**：无。
