# Proposal — Evidence Gate 真实 3 模型 baseline

> 前置：[`docs/audits/2026-09-02-evidence-gate-v1.md`](../../../docs/audits/2026-09-02-evidence-gate-v1.md)
> （`mock_mode: true`，parse_valid **0.8824** ∈ [0.85, 0.90) ⇒ **Conditional**）。
> 本 change 做它一直推迟的那件事：**用真实模型跑**。
> 同时它是 **ADR-0072「Evidence Gate 真实 3 模型重测未做」** 的解（D6/§附 残留 6）。

## Why

**问题**：ADR-0074 的 Evidence Gate v1 至今**只有 mock 数据**。决议文档自己写着
「baseline 数据（`mock_mode = true`）按 D-3 数据完整性 check 视为**不构成真实 LLM 能力结论**」。
⇒ ADR-0072 无法翻 ✅（D6 明文：Evidence Gate 未做是硬前置）；ADR-0072 D2（`$var` vs `{{ }}`）
也无法从 Conditional 收敛。

**为什么现在能做**：链路里缺的两块已被定位：
1. `scripts/measure-baseline.py` 的 **`call_model_real()` 是 `NotImplementedError` stub**，`--check-env` 同样。
2. `parse_valid` 的定义是「LLM 输出能**解析为 ParsedGraph**」（ADR-0074 §决策 D4），
   而 `tests/golden_suite/scorer.cpp`（ADR 里规划的评分器）**从未落地** ⇒ 没有判定器。

**模型侧已实测可行**（2026-12-10，`OPENCODE_GO_KEY` + `https://opencode.ai/inference/go/openai/v1`）：

| 模型 | 状态 |
|---|---|
| `subq-savant-1.4-free` | ✅ 可用（**免费**） |
| `mimo-v2.6-flash` / `qwen3.8-flash` / `glm-5.3-flash` / `minimax-m3.1-flash` / `step-5` / `deepseek-v4.1-flash` | ✅ 可用（flash 档） |
| `iceman-contributor-free` | ❌ 403：需在 console 开启「允许训练用数据」 |
| `muse-ember-1.1-free` | ❌ 403：区域不可用 |

⚠️ 两个门（必须写在代码里，否则复现失败）：请求 MUST 带**非默认 User-Agent**（否则 Cloudflare 返回
`1010`）与 **`x-opencode-session` 头**（否则 `400 MissingSessionID`）。

## What Changes

1. **`call_model_real` 实现**（stdlib `urllib`，不引新依赖）：OpenAI-compatible `/chat/completions`，
   baseURL/key/model 全部可配（env 优先），带上述两个必需头与超时/重试。
2. **`--check-env` 实现**：对每个模型发一次最小请求（`max_tokens≈10`），如实报告可达性。
3. **`parse_valid` 判定器**：新增 C++ helper（**用项目自己的 `MarkdownParser`**，不另行近似），
   批量模式（读 JSONL → 写 JSONL），供 Python 侧 subprocess 调用。
4. **`task_success` L1/L2/L3 判定**：按 golden task 的 `validation_rules`（`P:` = 必须出现的结构标记、
   `S:` = 必须包含的子串）逐条核验。
5. **跑 3 模型 × 54 golden tasks**，产出 `docs/audits/2026-12-10-execution-baseline-real.yaml`（含
   `mock_mode: false` + 每模型 `parse_valid`/L1/L2/L3 + 样本级明细）。
6. **决议**：`scripts/evidence-gate-v1.sh <baseline.json> --write-markdown ...` 出正式决议；
   据此更新 ADR-0072 D2 状态与整体 Status 的依据。

## Out of Scope

- 改 ADR-0074 的阈值（PASS ≥90% / Conditional [85,90) / FAIL <85%）。
- `task_success` 的**语义**升级（ADR-0074 §决策 D5 v2 的完整四维语义）。
- 为通过 gate 而调 prompt 版本（那是「测量之后」的决策，不是测量本身）。
- 付费模型（本 change 明确用免费 + flash 档；成本如实记录）。

## Acceptance

- [ ] **AC-1** `call_model_real` 可用：对 3 个选定模型各成功调用一次（`--check-env` 全绿）；
      缺 key / 404 / 区域限制 MUST 显式报错而不是静默当成 `parse_valid=false`。
- [ ] **AC-2** `parse_valid` 用**项目自己的 parser** 判定（不是正则/启发式近似）；
      同一文本的判定结果 MUST 与 `MarkdownParser` 的行为一致（有对拍测试）。
- [ ] **AC-3** 判定器可区分三类失败：**解析失败**（语法）/ **规则不全**（`P:`/`S:` 未满足）/ **调用失败**
      —— 三者 MUST 在明细里分开计数，不得合并成 `parse_valid=false`。
- [ ] **AC-4** 全量跑完 3×54，baseline 含每条样本的模型/任务/`parse_valid`/`L1/L2/L3`/失败类别。
- [ ] **AC-5** 决议文档写明：`mock_mode: false`、样本量、每模型指标、**成本**（token 数）、
      以及**与 mock 0.8824 的差异解释**（若差异 > 5 个百分点，MUST 分析原因而不是只报数字）。
- [ ] **AC-6** ADR-0072 的 D6/§附 残留 6 与 D2 状态按决议更新（**只改状态依据，不改决策内容**）。
- [ ] **AC-7** 可复现：一条命令能重跑（记录 endpoint/model/key-env/两个必需头）；密钥 MUST NOT 入日志或产物。
