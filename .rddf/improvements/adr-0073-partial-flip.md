# adr-0073-partial-flip

**优先级**: P0 | **来源**: Phase 6b W1, `execution-plane-wave2`
**阶段**: phase-6b | **分类**: execution-plane-wave2
**类型**: governance
**主题**: ADR-0073 状态同步 + 实施范围审计

## 架构依据

ADR-0073（Tool JSON Schema 契约）创建于 2026-08-02，状态为 `🔍 Proposed`。路线图 Phase 6b W1（ADR-0073 翻牌）要求把它提升到 `🟡 Partial`。证据来自 Phase 6a PDK manifest 工作：

- `include/agenticdsl/pdk/manifest.h` 暴露 JSON Schema 2020-12 的 `input_schema`/`output_schema` 字段。
- `src/modules/pdk/manifest_validator.cpp` 对 manifest `input_schema` 做运行时强制校验。
- 现有 manifest 测试覆盖该行为。

`execution-policy.h` 中的 `ToolMetadata` 仍为 V2，没有 V3 字段（`input_schema`、`output_schema`、`ValidationMode`）。`schema_validator.*`、`ToolSchemaValidator`、`DECLARE_TOOL` 自动生成、`ToolCoordinator` 校验层均未实现，必须留给 Phase 6c C8/C9。

## 范围

- **In Scope**: 新建 `docs/adr/adr-0073-impl-scope-audit.md`、将 ADR-0073 状态更新为 `🟡 Partial` 并补充证据段与修订后的复审节点、更新 `docs/README.md` 中 ADR-0073 的状态行、把 `roadmap.md` 中 W1 相关证据措辞改为真实 Phase 6a 来源并标记 W1 完成、执行 ADR lint、文档漂移检查与 OpenSpec 校验。
- **Out Scope**: `ToolMetadata` V3 字段、`ToolSchemaValidator`、`ToolCoordinator` 校验层、`DECLARE_TOOL` V3 自动生成、`docs/specs/dsl.md` §6.2 重写；任何 C++ 代码变更。

## 关键场景

- GIVEN ADR-0073 当前状态 `🔍 Proposed` 且 D1 仅在 PDK manifest 边界部分落地
  WHEN 本提案 ship 后
  THEN ADR-0073 状态变为 `🟡 Partial`，新增的 `adr-0073-impl-scope-audit.md` 明确记录 D1 Shipped/Partial、D2/D3/D4 Deferred 至 Phase 6c C8/C9
- GIVEN 路线图 W1 行（roadmap.md:210）当前标注为待 ship
  WHEN 本提案 ship 后
  THEN W1 行标记完成，roadmap.md:397 中的 `Sprint 21 部分` 措辞被替换为真实的 Phase 6a manifest 证据
- GIVEN ADR-0073 §复审节点 与路线图 W1 时机不一致
  WHEN 本提案 ship 后
  THEN §复审节点 被修订，记录证据驱动的 Partial 翻牌且保留 `Approved` 的完整门槛

## 技术约束

- MUST NOT 修改 `include/agenticdsl/policy/execution_policy.h`、`src/common/tools/tool_coordinator.cpp`、`include/agenticdsl/pdk/tool_macros.h`、`src/common/tools/schema_validator.*`。
- MUST NOT 修改 `docs/specs/dsl.md`（其 §6.2 重写属于 Phase 6c C8/C9）。
- MUST NOT 引入新依赖或调整测试数量；ctest 计数（147/147）保持不变。
- MUST 在 ADR-0073 文档中保留证据 file:line + commit 信息，并诚实指出 manifest 级证据弱于 ToolMetadata V3 实施。
- MUST 在 `roadmap.md` 中把“审阅 Sprint 21 ship 内容”替换为对应的 Phase 6a manifest 真实来源；不可保留未实现的旧措辞。

## 验收标准

- [ ] 新增 `docs/adr/adr-0073-impl-scope-audit.md`，逐项记录 D1-D6 的 Shipped / Partial / Deferred / Not implemented 状态。
- [ ] `docs/adr/adr-0073-tool-json-schema-contract.md` 状态行改为 `🟡 Partial`，新增 ship 证据段，复审节点时点与 W1 一致。
- [ ] `docs/README.md` ADR-0073 行更新为 `🟡 Partial` 并附证据引用。
- [ ] `roadmap.md` 中 W1 行（line 210）标记完成；`roadmap.md` line 397 中 `Sprint 21 部分` 措辞修正为 Phase 6a manifest 来源。
- [ ] `tools/adr_lint.py` 退出码 0。
- [ ] `tools/docs_drift_audit.py` 无新增 DRIFT。
- [ ] `openspec validate --strict` 通过。
- [ ] `ctest` 输出保持 147/147，未引入代码变更。


## Status: ✅ SHIPPED（2026-12-16 作者批准翻牌；2026-08-13 的翻牌动作已完成；ADR-0073 现为 ✅ Approved（2026-08-18））

> **历史状态行（原文保留）**：🟡 PARTIAL (2026-10-14 audit verification)
> **AC 勾选为历史格式（未逐条回填）** —— ship 证据以本行 + archive/ADR 状态为准（见 `.rddf/reviews/2026-12-16-old-partial-triage.md` §A）。

**Ship evidence** (验证日期 2026-10-14 via .rddf/improvements/ 全面审计):
- ADR-0073 🟡 Partial 2026-08-13 (证据基础, Phase 6a W1). ToolSchema 完整实施部分 ship. Audit source: ADR 🟡.
- **审计来源**: 主会话 5 维静态 ship 判定法 (提案 self-declared > archive tracked > commit message > ADR status > fallback)
- **Pattern 沉淀**: 30 个 Pattern #10 drift 案例库之一, 详见 `.rddf/audits/2026-10-14-rddf-improvements-audit.md`
