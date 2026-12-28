# ADR-0095 v1.1 amendment 实施范围审计

> **生成时间**: 2026-12-28 (docs_drift_audit Scenario 4 修正)
> **基础**: `tools/docs_drift_audit.py` 报告 (Scenario 4)
> **关联 ADR**: [adr-0095-v1-1-amendment-verification-routing-matrix.md](adr-0095-v1-1-amendment-verification-routing-matrix.md)
> **状态**: ✅ Approved (**评审通过 2026-12-27 指父 amendment 的评审**；D-A7 补充签批 2026-12-27 15:47 UTC；cooling-off 到期后 2026-12-28 生效 —— **本配套件生成于 2026-12-28**，本身未经独立评审)

## 状态

**📋 Audit** (impl-scope-audit 文档, 与 docs-code-drift-audit 配套使用)

✅ Approved (生效执行审稿见 `.rddf/reviews/adr-0095-v1-1-amendment-routing-matrix-review.md` §七)

## Drift 摘要

`docs_drift_audit.py` 报告: ADR 声称 ✅ Approved, 但 1/1 个描述的类未在 src/include 中找到。

## 原始描述 vs 实际实施

| ADR 描述的类 | 实际状态 | 实际位置 (如有) | 备注 |
|--------------|---------|----------------|------|
| `SKIP` | 📄 N/A（**非类**：Catch2 豁免标签名） | — | 出现在 V-A4「全部用例**无** `SKIP` / `[.]` / `[!shouldfail]` / `must_realllm` 标签」与 D-A2「**禁项**：全部用例禁止 `SKIP` / …」两处 ⇒ 是**被禁止的测试标签名**，非本文档声称已实现的类型 |

## 分类详情

### 📄 Docs-only（本 ADR 无实现面）

本 amendment 只做**判据形式**修订（ADR-0095 §五 V1 逐字替换 + objective §9.2/§10 同步 + `loop-cleanup-plan-2026-12.md:101` 同步），
**不含任何生产代码改动**：生产两处默认值（`include/agenticdsl/pdk/chat_session.h:174` /
`pdk/chat_session/src/chat_session.cpp:167`）仍为 `false`；V1 路由矩阵本身属 T1 切片（`loop-default-path-convergence`），
尚未立项实施 ⇒ 本 ADR **无实现面**可供审计。

### 🚫 非类符号（`SKIP`）

Scenario 4 的类名提取器把「反引号包裹且全文出现 ≥ 2 次的 PascalCase 标识符」当候选类；`SKIP` 是 Catch2 的
豁免标签名（与 `[.]` / `[!shouldfail]` / `must_realllm` 并列出现在两处**禁项**表述中），被提取为候选类但
`src/`+`include/` 下不存在同名类型 ⇒ **提取器假阳性**，非实现漂移。

⚠ **根因与更持久的修法（待 builder 侧）**：`tools/docs_drift_audit.py` 的既定做法是「逐个具名豁免」
（`NON_IMPLEMENTED_SYMBOLS`，每条带具体理由），而 `tools/**` 属 builder 写集（architect 不可写）⇒
本配套件按工具提示的既有机制落地；**后续若再有 docs-only ADR 以反引号写测试标签名，仍会复现同一假阳性**，
根治需在 `tools/docs_drift_audit.py` 的 `NON_IMPLEMENTED_SYMBOLS` 增一条 `SKIP` 具名豁免（理由 = Catch2 豁免标签名）。
