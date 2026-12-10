# Tasks — DSL 无事件路径：**决定**（不补发射）

## 0. 前置（✅）

- [x] 0.1 事实基线：无 `bus` ⇒ coordinator 三事件全不发；无 coordinator ⇒ 直连注册表 ⇒ 零事件。
- [x] 0.2 裁决：**不补发射**（D1：否决 B/C/D 三案）+ 三条理由。
- [x] 0.3 建 change 工件。

## 1. 文档（零代码改动）

- [x] 1.1 ADR-0072 amendment §D3 矩阵：加「该路径应发事件吗」列 + 决策段（三条理由）+ 顺带修正
      该段**过时**的 `session_id` 两位置表述（A-① 已归一）。
- [x] 1.2 `docs/specs/dsl.md` REQ-W4-001-B 矩阵同步。
- [x] 1.3 ADR-0068 附录 A：注明发射前提 = `bus != nullptr` + 指向 D3 决策段。
- [x] 1.4 amendment §附 残留 2：标 ✅ 已裁决（不补发射，非缺陷）；残留 1（`dsl_call` 仅回放）仍归工作项 ③。

## 2. 守卫

- [x] 2.1 `scripts/check-adr0072-d1-scope.sh` 新增判据 ⑫（矩阵行的「非缺陷」标注 ≥3 + 理由关键词 +
      两份文档都有该列）。
      ⚠️ 必须数**矩阵行**而非全文（全文含 §附 的「（非缺陷）」⇒ 全文计数掩盖回归）。
- [x] 2.2 突变体 10（删掉矩阵三行的「非缺陷」）⇒ 变红。实测 **10/10 变红 + 空变异对照绿**。

## 3. 门禁与收口

- [x] 3.1 root `ctest -LE must_realllm` / examples / evolution 零回归（**零代码改动**）。
- [x] 3.2 `adr_lint` / `docs_drift_audit` / `check_spec_baseline` / `rddf_status` / 索引 / `openspec validate --strict`。
- [x] 3.3 归档 + 提案 `## Status`（工作项 ① ② 完成 ⇒ 提案仍 🟡 PARTIAL，③ 未开始）+ 索引同 commit。
