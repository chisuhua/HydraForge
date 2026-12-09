# ADR 状态词汇表（Status Glossary）

> 本文档定义 HydraForge 项目所有 ADR 文件、状态表格、关系图中使用的状态标签。
> 创建于 2026-06-12，作为 project-organization 计划 Stage 1 / Task 2 的产出。
> 2026-06-16 移至 `docs/adr-management/`，与 `relationships.md` 同处 ADR 管理目录。
> 所有 ADR 状态字段、README 表格、SPECS-ALIGNMENT、relationships.md 必须使用本词汇表中的标签。

## 7 个标准标签

| 标签 | 英文 | 语义 | 使用场景 |
|------|------|------|----------|
| ✅ Approved | Approved | ADR 已批准 + 代码已落地 | ADR-0001, ADR-0003, ADR-0005, ADR-0008, ADR-0009, ADR-0020, ADR-0021, ADR-0022, ADR-0023, ADR-0034 |
| 🟡 Partial | Partial | 接口/部分方法已实现，框架可见 | ADR-0007, ADR-0019, ADR-0031 |
| ❌ Not Implemented | Not Implemented | ADR 已批准但代码无对应实现 | ADR-0002, ADR-0010-0018 |
| ⛔ Superseded | Superseded | 被新 ADR 替代 | ADR-0006（被 ADR-0020 替代）, ADR-0036（被 ADR-0045 替代, 2026-07-08 软归档） |
| 🔍 Proposed | Proposed | 仅是提案，未到实施阶段 | ADR-0030, ADR-0035, ADR-0038-0044, ADR-0045, ADR-0046 |
| 📋 Reserved | Reserved | 编号预留，无内容 | 编号占位；另用于 2 份早期审计补充文档（`adr-0002-impl-scope-audit.md` / `adr-0004-impl-scope-audit.md`） |
| 📋 Audit | Audit | 审计补充文档 | **所有** `adr-*-impl-scope*.md` / `adr-*-audit.md` 审计文档（实测 **32** 个，2026-12-09；与 `docs-code-drift-audit` 配套使用）。⚠️ 本行原写「11 个 + 具体编号清单」，与实测不符 ⇒ 已改为「按文件名模式」表述，避免再逐个数（计数以 `tools/doc_metrics.py` / `tools/adr_relationships.py` 实测为准；两者一致性由 `tools/check_adr_status_parity.py` 机判） |

> **已归档 ADR 排除说明** (2026-07-10 同步, docs-cleanup-phase-3 followup): 上表仅含 `docs/adr/` 活跃 ADR + `docs/adr/plugin/` 候选 ADR。已 `git mv` 至 `docs/archive/adr/` 的 ADR (含 ADR-0010~0018 系列、ADR-0030 V1、ADR-0032、ADR-0036 hybrid-kernel 等) **不**列入本表，其状态以各自归档文件 `## 状态` 字段为准。例如 ADR-0032 (`docs/archive/adr/adr-0032-cost-collector.md`) 当前状态为 ✅ Approved (2026-06-30 状态提升)，不再列为 ❌ Not Implemented。

> **ADR-0036 编号冲突备注** (2026-07-09, 发现于 `fix-adr-doc-alignment-p2-cleanup-2026-07-08` 实施): `docs/archive/adr/` 目录下存在 2 个 ADR-0036 文件 (不同议题):
> - `adr-0036-hybrid-kernel-architecture.md` (旧, 2026-06-09 归档, ❌ Not Implemented, Phase 8 规划)
> - `adr-0036-three-layer-service-protocol.md` (新, 2026-07-08 软归档, ⛔ Superseded → ADR-0045)
>
> 这是同一编号 2 个不同议题的冲突 (pre-existing, 与本 change 无关, 留作 follow-up)。**未来如需复活任一 ADR-0036, MUST renumber** (避免与活跃 ADR-0036 节点冲突)。

## 已废弃词汇（迁移对照表）

下列旧词汇在本词汇表建立后**禁止使用**。本表为一次性迁移参考。

| 旧词汇 | 新标签 |
|--------|--------|
| 已批准 / Approved | ✅ Approved |
| 部分实施 / Partially Implemented | 🟡 Partial |
| 未实施 / Not Implemented | ❌ Not Implemented |
| 已废弃 / Superseded / 已替代 | ⛔ Superseded |
| 提议中 / Proposed | 🔍 Proposed |

## 维护规则

1. 新 ADR 起草时必须从这 7 个标签中选一个。
2. 任何 ADR 状态变更时，`docs/README.md`（ADR 视图表）、`docs/adr-management/relationships.md` 必须同步。
   - **同步方向**: From `## 状态` 字段 → STATUS-GLOSSARY 状态表 (单向)，任何 ADR 状态变更时 MUST 在同一次 commit 中同步。
   - **SPECS-ALIGNMENT**：实际路径是 `docs/SPECS-ALIGNMENT.md`（**不在** `docs/adr-management/` 下），且该文件自 2026-09 起标注 **DEPRECATED「不再维护」** ⇒ 不再作为同步面；若其后续复活，需重新登记到本规则。
3. 不再创建新的状态标签；如需扩展，先在本表添加定义再使用。
   - **例外**: 现有标签的子语义扩展允许 (如 `📋` 双语义 → Reserved + Audit 两行), 但 MUST 同步更新 `tools/adr_lint.py` 的状态白名单 + regex 模式。