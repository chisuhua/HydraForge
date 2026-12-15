# pdk-model-router-release-face

**优先级**: 🟢 P2
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: ModelRouter 插件不在发布面：pdk/model_router 无 install 规则 + standalone 无 model_router.h
**Baseline items**: （无）

<!-- ledger-required -->

## Status: 🔴 OPEN

## Why

**`model_router` 插件既不在 SDK 安装面，也不在独立仓发布面** ⇒ 下游（AgentForge Sprint 27
「多 Panel TUI + ModelRouter plugin」）在 SDK prefix 里拿不到它。

实测（2026-12-15/16）：

- `pdk/model_router/` 下**没有任何 `install(` 规则**（grep 0 命中）；构建产物
  `build-test/pdk/model_router/libhydraforge_model_registry.so` + 策略库存在，但
  `cmake --install`（`AGENTICDSL_INSTALL_SDK=ON`）不装它（`install_manifest.txt` 的 `lib/pdk`
  只有 6 条：budget/fs/loop/provider/session/shell）。
- 独立仓 `hydraforge-pdk` 的 `pdk.h` 入口**不含 `model_router.h`**（`scripts/sync-pdk.sh:948`
  的「入口头差异」表写明：`model_router.h` 不在 contract 面 ⇒ 不发布 ⇒ standalone 入口不含它）。
- `include/agenticdsl/pdk/model_router.h` 本身**在 SDK include 树里**（`include/` 全量安装），
  但策略实现（`pdk/model_router/{cost,latency,quality,slm}_strategy/*.cpp` + `model_registry.cpp`）
  只在插件 `.so` 里 ⇒ 只有头没有实现。

## What Changes

把 ModelRouter 插件的发布面定死并补齐（方案待 design 定）：

- **SDK 侧**：给 `model_router` 相关 target 补 `install(TARGETS ... DESTINATION lib/pdk/model_router)`
  （与其余 6 个插件同一布局；另见 `sdk-plugin-discovery` 的发现路径问题）。
- **独立仓侧**：明确 `model_router.h` 是否进发布面 —— 进就把头加进发布清单（`PDK_CONTRACT_DEPS`/
  `PDK_EXTRA_PUBLIC_HEADERS` 之一）并同步 README「入口头差异」；不进就把「仅 SDK 发行」写死。
- **守卫**：`verify_sdk_package.sh --surface` / `--consume` 校验「期望发布的插件清单」都被装出
  （防再次静默漏装）。

**明确不做**：
- 不改 ModelRouter 的策略/路由语义（ADR-0034 既有决策）；
- 不顺手修 `sdk-plugin-discovery` 的发现路径（那是独立提案；本提案只保证「装得到」）。

## Acceptance Criteria

- [ ] **AC-1** SDK `cmake --install` 后 `model_router` 插件（含策略）可被加载：consumer 实测
      `model_router/cost` 等工具可用（不复用 demo）。
- [ ] **AC-2** 发布面口径写死并机判：`check_pdk_closure.py` / `verify_sdk_package.sh` 对
      「model_router 走哪条发布路径」有断言（不报假缺、也不静默省略）。
- [ ] **AC-3** 独立仓 `pdk.h` / README「入口头差异」与最终口径一致（若进发布面则 32→33 头，
      守卫同步）。
- [ ] **AC-4** 既有 ctest 全绿（零回归）。

## Capabilities

- 下游可经 SDK prefix 加载 ModelRouter 插件（多策略路由），不必回 monorepo 取 `.so`。

## Impact

- **改动面**：`pdk/model_router/CMakeLists.txt`（+ 策略子目录）· `scripts/sync-pdk.sh`（若进独立仓）·
  `scripts/verify_sdk_package.sh` · `tools/check_pdk_closure.py` · README。
- **风险**：发布面口径改动会牵动 17/32 头期望集与守卫（`housekeeping_pdk_contract_face` / `housekeeping_pdk_closure`）。
- **估时**：0.5–1 天。
- **依赖**：与 `sdk-plugin-discovery` 解耦（可并行；AC-1 的「加载」测试在发现路径修好后更顺）。
