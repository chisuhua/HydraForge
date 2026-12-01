# Tasks — Phase 2.0 最小模型目录

> TDD 5 步：每个行为先写 RED 测试，再实现。
> 门禁：`ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200` 全绿。

## Task 1 — contract 层模型目录（RED → GREEN）

- [x] 1.1 RED：`tests/test_model_catalog.cpp` 用例 1–4（静态表命中 / 未收录默认 + 告警 / provider 覆盖 ×2）
- [x] 1.2 GREEN：`include/agenticdsl/contract/model_catalog.h`
      （`ModelModality` / `ModelPrice` / `ModelCatalogSource` / `ModelDescriptor` /
      `builtin_model_catalog()` / `lookup_model()` ×2 / `compaction_threshold_tokens()` /
      `kDefaultContextWindow` / `kDefaultMaxOutput` / `kDefaultReserveTokens` /
      `kMinCompactionThreshold` / `ModelCatalogWarn`）
- [x] 1.3 校验：`ctest -R test_model_catalog`

## Task 2 — L1 适配器 + provider 自述值修正

- [x] 2.1 RED：用例 5（`ModelInfo` → `ModelDescriptor` 转换，能力 → 模态）
- [x] 2.2 GREEN：`src/common/llm/model_catalog_adapter.{h,cpp}` + 根 `CMakeLists.txt` 加入
      `src/common/llm/model_catalog_adapter.cpp`
- [x] 2.3 GREEN：`src/common/llm/cloud_adapter.cpp::available_models` 的 4096 占位值
      改为按目录查真实窗口（未收录 ⇒ 保守默认）—— design D2
- [x] 2.4 校验：`ctest -R test_model_catalog|test_model_router`

## Task 3 — 阈值换算 + `ContextCompactor` 阈值随模型

- [x] 3.1 RED：用例 6–7（阈值随模型变化 / 下限保护）
- [x] 3.2 GREEN：`compaction_threshold_tokens()` 实现（design D5）
- [x] 3.3 RED：用例 8–9（compactor 阈值随模型 / 未知模型走默认）
- [x] 3.4 GREEN：`src/core/context_compactor.{h,cpp}` 新增 model-id 构造重载 +
      `threshold_tokens()` / `model()` 访问器；**既有 `size_t threshold` 构造路径一字不改**
- [x] 3.5 RED→GREEN：用例 10（既有构造路径零回归）
- [x] 3.6 校验：`ctest -R test_model_catalog|test_context_compactor|test_context_compact_events_payload`

## Task 4 — PDK 同步清单 + 全量门禁

- [x] 4.1 `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS` 增加 `model_catalog.h`（15 → 16 头）
      + 更新其头部注释的依赖说明
- [x] 4.2 `bash scripts/sync-pdk.sh --dry-run` 漂移校验通过
- [x] 4.3 **重新 configure**（`cmake -S . -B build-test`）—— `tests/CMakeLists.txt` 用
      `file(GLOB)`，不重跑 configure 新 binary 不会进 ctest
- [x] 4.4 全量 `ctest -LE must_realllm -j2 -E test_skill_interpreter --timeout 200` 全绿
- [x] 4.5 5 个守卫全绿：
      `scripts/check-known-defects.py` / `tools/gen-improvement-index.py --check` /
      `tools/adr_lint.py` / `tools/docs_drift_audit.py` / `scripts/check-httplib-macro.sh`

## Task 5 — 文档同步 + 归档

- [x] 5.1 `docs/research/2026-11-27-pi-capability-baseline.md` §三.1：新增「实测」表（覆盖率 42.1%，
      ✅ 19）+ 头部复评行补 2.0 说明。**不改 §A–§I 的逐条状态**（本文件是 2026-11-27 冻结快照，
      改单条会让 §三 的总计与 §F 自相矛盾 —— 当前态归 as-built）
- [x] 5.2 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md`：新增 §二.1（2.0 落地）
      + §三 覆盖率行（19/21/26/4 = 42.1%）+ §四 缺口清单（阈值未接 chat 主路径 / ModelInfo 缺字段）
- [x] 5.3 `.rddf/improvements/coding-agent-model-metadata.md` 的 `## Status` 更新
      （🟡 PARTIAL：第 1 项切片已交付；其余仍归 Phase 4）
- [x] 5.4 `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §十 进度表：Phase 2 行 + §四 2.0 标 ✅
- [x] 5.5 commit（带 `[Reverse Indicator]` 5 字段）
- [x] 5.6 归档：`git mv openspec/changes/2026-12-01-model-catalog-minimal openspec/changes/archive/`
      + `docs/active-status.md` 登记（archive 在 `.gitignore` 内 ⇒ 需 `git add -f` 才会进 git）
