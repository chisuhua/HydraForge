# Tasks — Evidence Gate 真实 3 模型 baseline

> 门禁目录：`build-test`（C++ helper）。Python 侧用 stdlib。
> ⚠️ 本 change **不**为了通过 gate 而调 prompt / 调阈值 —— 只测量与记录。

## 0. 前置（已完成）

- [x] 0.1 定位缺口：`call_model_real` 是 stub；`scorer.cpp` 从未落地（design D0 由 proposal 记）。
- [x] 0.2 实测模型可达性（含两个必需头：非默认 UA + `x-opencode-session`）；3 个免费/flash 模型选定。
- [x] 0.3 建 change 工件。

## 1. HTTP client（`scripts/measure-baseline.py`）

- [x] 1.1 `call_model_real`：`urllib` + 两个必需头 + 超时 + 对 429/5xx/超时重试 2 次（400/403 不重试）。
- [x] 1.2 `--check-env` 实现：每模型一次最小请求，如实报可达性；失败 MUST 非零退出。
- [x] 1.3 real 模式收敛为「每 (model, task) 一次调用」；`dimension`/`prompt_version` 降为标签并如实说明。
- [x] 1.4 密钥 MUST NOT 出现在日志/产物（只记 env 名）。

## 2. `parse_valid` 判定器（C++，用项目自己的 parser）

- [x] 2.1 `tests/support/parse_valid_probe.cpp`：读 JSONL `{id,text}` → 写 JSONL `{id,parse_valid,error}`；
      用 `MarkdownParser::parse`，空图也算失败。
- [x] 2.2 批量：单进程循环（parser 只构造一次）。
- [x] 2.3 **判定器自检** `scripts/check-parse-valid-probe.sh`（ctest `housekeeping_parse_valid_probe`）：
      4 类已知答案文本（合法完整图 / 空串 / 纯文本垃圾 / 缺 END 标记）**4/4 符合期望**。
      ⚠️ 实现偏差：原计划写 C++ 对拍测试，实际改为 bash 自检 —— probe 是**独立二进制**，
      从测试进程内对拍要 fork+exec 再解析，成本高于收益；bash 自检同样能证明「判定器不是恒绿/恒红」，
      且额外覆盖「判定器失效 ⇒ 测量结果不可信」这条告警。

## 3. `task_success` 判定

- [x] 3.1 解析 `validation_rules` 的 `P:`（结构标记必须出现）与 `S:`（子串必须包含）。
- [x] 3.2 与 `parse_valid` **分开**：解析成功但规则不满足 ⇒ `task_success=false`（不拉低 parse_valid）。
- [x] 3.3 按 `difficulty`（L1/L2/L3）分组统计。

## 4. 失败分类

- [x] 4.1 三类分开计数：`parse_error` / `rules_missing` / `api_error`；`api_error` **不得**并入
      `parse_valid=false`。
- [x] 4.2 baseline 产物里各模型分别给 `api_errors` count。

## 5. 跑与产物

- [x] 5.1 全量：3 模型 × 54 task = 162 次调用（`--concurrency 3`）。
- [x] 5.2 `docs/audits/2026-12-10-execution-baseline-real.md` + `.json`（`mock_mode: false` + 每模型指标 + 明细 + 成本）。
- [x] 5.3 `scripts/evidence-gate-v1.sh <baseline.json> --write-markdown <决议.md>` 出正式决议。
- [x] 5.4 决议 MUST 含「与 mock 0.8824 的差异解释」（> 5 个百分点时必须分析原因）。
- [x] 5.5 可复现命令写进产物（endpoint / models / key-env / 两个必需头）。

## 6. ADR 与门禁

- [x] 6.1 按决议准备 ADR-0072 的改动**提案**（D2 状态 + D6/§附 残留 6）—— 见
      `docs/audits/2026-12-10-execution-baseline-real.md` §五 的建议表。**等作者点头**再落笔（未改 ADR）。
- [ ] 6.2 `adr_lint` / `docs_drift_audit` / `check_spec_baseline` / `rddf_status` / 索引 / `openspec validate --strict`。
- [ ] 6.3 root `ctest -LE must_realllm` 零回归（本 change 只加一个 helper + 一个测试）。
- [ ] 6.4 归档 + 索引。
