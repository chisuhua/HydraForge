# Evidence Gate — 真实 3 模型 baseline（2026-12-10）

> **Verdict**: **FAIL**（`parse_valid` 38% < 85%）

> 前置：[`2026-09-02-evidence-gate-v1.md`](2026-09-02-evidence-gate-v1.md)（`mock_mode: true`，0.8824）

> change：`2026-12-10-evidence-gate-real-3model-baseline`


## 一、结论（先读这一节）

| 项 | 值 |
|---|---|
| Verdict | **FAIL** |
| parse_valid（3 模型平均，n=162） | **0.3827** |
| L1 / L2 / L3 | 0.0000 / 0.0000 / 0.0000 |
| api_errors | 0（**0** ⇒ 结论不是网络抖动） |
| 成本 | prompt 56103 tok + completion 149649 tok（1 个免费 + 2 个 flash 档） |
| endpoint / key | `https://opencode.ai/inference/go/openai/v1` / `OPENCODE_GO_KEY` |

### ⚠️ **三条必须同时读的口径声明**（否则会得到错误结论）

1. **L1/L2/L3 全 0 不代表模型不会做任务**：`lib/prompt/golden/*.json` 的 `validation_rules`
   是**旧格式**断言（`P:## auth.approve_permissions` 这类 heading 片段），而当前 parser 只认
   `# AgenticDSL \`/path\`` + fenced yaml + `# --- BEGIN/END AgenticDSL ---`。
   ⇒ 两个格式不兼容，`task_success` 这一维**本次不可用**（只记录，不作能力结论）。
   > **订正（2026-12-11）**：格式不兼容是**必要但不充分**条件。实证（[诊断](2026-12-11-golden-task-compat-diagnosis.md)）：
   > 162 条响应**含 `output_keys` 的为 0/162**（prompt 骨架未要求，parser 却强制）；
   > 且 51/54 个 golden 任务的 `input` 推不出 `expected_output` 的值（如「加载模型。」→ 期望 `qwen-7b`/`q4`）。
   > ⇒ 「只改判据前缀 + 重跑」无法产生有效 `task_success`（离线重算仅 10.5%）。
2. **38% 主要是 prompt 未给字段约束，不是模型不可用**（见 §三 的对照实验：同一模型加字段 schema 后 0.333 → 0.600）。
3. **本数字不可与 mock 0.8824 直接比较**：那次用的是既有 prompt 版本（v3 系列），本次是**新写的
   格式约束 prompt**（v1_schema 的简化版，无 few-shot）。ADR-0074 把 prompt 版本当作被测变量，
   换 prompt 就等于换被测对象。


## 二、每模型结果

| 模型 | n | parse_valid | 失败类别 |
|---|---|---|---|
| `mimo-v2.6-flash` | 54 | **0.278** | parse_error=39, rules_missing=15 |
| `qwen3.8-flash` | 54 | **0.537** | parse_error=25, rules_missing=29 |
| `subq-savant-1.4-free` | 54 | **0.333** | parse_error=36, rules_missing=18 |

**失败原因分布**（parse 失败中）：

| 次数 | 原因 |
|---:|---|
| 80 | `parse_error: Error parsing block '/main': [json.exception.out_of_range.403] key ` |
| 5 | `empty_graph` |
| 4 | `parse_error: Error parsing block '/main': Missing 'output_keys' in node: /main/c` |
| 2 | `parse_error: Error parsing block '/main': Missing 'output_keys' in node: /main/d` |
| 2 | `parse_error: Error parsing block '/main': Missing 'output_keys' in node: /main/a` |

⇒ 主导原因是 **`json.exception.out_of_range`（80 次）与 `Missing 'output_keys'`（15 次）** ——
都是「节点字段不全」，不是「格式标签错」。这直接指向 prompt 缺字段 schema。


## 三、对照实验：加字段 schema 后的提升（单模型，20 任务）

| prompt | parse_valid |
|---|---|
| 仅格式约束（本 baseline 用的） | 0.333（全量同模型值） |
| **加每类节点必需字段清单** | **0.600**（12/20） |

⇒ 结论：`parse_valid` 对 prompt 质量**高度敏感**；38% 应读作「当前 prompt 的水位」，
不应读作「免费模型不可用」。⚠️ 但 0.600 仍 < 0.85 ⇒ **即便补上字段 schema 也达不到 PASS 线**，
这条证据本身成立（FAIL 档）。


## 四、可复现命令

```bash
# 1) 判定器（必需，否则无法判 parse_valid）
cmake --build build-test --target parse_valid_probe
bash scripts/check-parse-valid-probe.sh          # 4/4 有判别力

# 2) 可达性
python3 scripts/measure-baseline.py --check-env --mode real \
  --models subq-savant-1.4-free,mimo-v2.6-flash,qwen3.8-flash

# 3) 全量
EVAL_BASE_URL=https://opencode.ai/inference/go/openai/v1 OPENCODE_GO_KEY=... \
python3 scripts/measure-baseline.py --mode real --concurrency 3 \
  --models subq-savant-1.4-free,mimo-v2.6-flash,qwen3.8-flash \
  --tasks-dir lib/prompt/golden --output /tmp/baseline-real.json

# 4) 决议
bash scripts/evidence-gate-v1.sh /tmp/baseline-real.json
```

⚠️ 两个**必需**请求头（缺任一即失败，已写进 `measure-baseline.py`）：非默认 `User-Agent`（否则 Cloudflare `1010`）、`x-opencode-session`（否则 `400 MissingSessionID`）。

## 五、对 ADR-0072 的影响（**待作者签批**）

| 项 | 现状 | 本 baseline 提供的事实 | 建议动作 |
|---|---|---|---|
| ADR-0072 D2（`$var` vs `{{ }}`） | ⏸ N/A（2026-09-02 Conditional 决议，依据是 **mock** 88.24%） | 真实数据 **38%**（改进 prompt 后 60%）⇒ **仍 < 85%** | 维持「不迁移到 `$var`」，但把依据从 mock 换成真实数据（**状态不变，依据升级**） |
| ADR-0072 §附 残留 6（Evidence Gate 未做） | 未做 | **已做**（本文件） | 该项可关闭；但 ADR-0072 整体仍 🟡 Partial（D1 的 post-hook 收 stream 未决） |
| ADR-0074 Evidence Gate v1 | Conditional（mock） | FAIL（真实） | 决议文档更新；阈值与语义**不改** |

⚠️ 以上任一 ADR 状态改动**由作者签批后落笔**（本 change 只提供证据与建议）。

