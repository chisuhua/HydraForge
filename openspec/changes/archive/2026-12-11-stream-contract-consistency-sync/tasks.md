# Tasks — 流式口径一致性复核

## 0. 前置（✅）

- [x] 0.1 用 grep 扫出全部漂移点（ADR 9 处 + 生效 spec 2 处）。
- [x] 0.2 建 change 工件。

## 1. 文档同步

- [x] 1.1 ADR-0072 amendment：F6 / D4 标题 / 风险 owner / 选项 H / 后果 2 / 后果 3 / B3 / B4 / §附 残留 1+3。
- [x] 1.2 Verification B1 / B2 / B5 / B6 / B7 勾选（逐条对照实测）。
- [x] 1.3 生效 spec `adr-d1-scope` Requirement 3 的 MODIFIED delta（保留原 Scenario 名 + 新增一条）。

## 2. 守卫

- [x] 2.1 `scripts/check-tool-sensitivity.sh`：6 条口径一致性判据。
- [x] 2.2 `--self-test`：删掉某处订正标注 ⇒ 必须变红 + 空变异对照保持绿。
- [x] 2.3 注册 ctest `housekeeping_tool_sensitivity`。

## 3. 门禁

- [ ] 3.1 root `ctest -LE must_realllm` / examples / evolution 零回归。
- [ ] 3.2 `adr_lint` / `docs_drift_audit` / `check_spec_baseline` / `rddf_status` / `openspec validate --strict`。
- [ ] 3.3 归档 + 索引同 commit。
