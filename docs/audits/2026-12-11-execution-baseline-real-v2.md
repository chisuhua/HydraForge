# Evidence Gate — 真实 3 模型 baseline v2（2026-12-11，`v1_schema` prompt + 重设计任务集）

> **Verdict**: **PASS**（`parse_valid 99.4%` / L1 100% / L2 98.5% / L3 100%）
>
> ⚠️ **先读 §三：这个 PASS 的 `task_success` 是「子串代理」，不等价于 ADR-0074 的
> 「执行后达成 success_criteria」⇒ 不能单独作为 Wave 3 放行依据。**
>
> 前序：[`2026-12-10-execution-baseline-real.md`](2026-12-10-execution-baseline-real.md)（`format-only` prompt，FAIL）
> · 诊断：[`2026-12-11-golden-task-compat-diagnosis.md`](2026-12-11-golden-task-compat-diagnosis.md)
> · change：`evidence-gate-golden-task-redesign`（路径 A）

## 一、结论表

| 项 | v1（2026-12-10，`format-only`） | **v2（2026-12-11，`v1_schema`）** |
|---|---|---|
| 模型 | 3（1 免费 + 2 flash） | 同 |
| 样本 | 162 | 162 |
| `api_errors` | 0 | **0** |
| `parse_valid` | 0.383 | **0.994** |
| task_success L1 / L2 / L3 | 0 / 0 / 0（判据不可达） | **1.000 / 0.985 / 1.000** |
| Verdict | **FAIL**（parse < 85%） | **PASS**（四项全过线） |

⚠️ **两列不可直接比较**：prompt 版本（被测对象）与 golden 任务集（判据）**都换了**。
本表的用途是「同一套 4 维判定规则在两次不同被测对象上的结果」，不是「同一对象变好了」。

## 二、v2 改了什么（三件事）

| # | 改动 | 位置 |
|---|---|---|
| 1 | golden 任务集重设计：`input` 补足参数；`expected_output` 升级为新 DSL 方言；`validation_rules` 改为**新方言可判**的值 token（54/54 任务的 token 都在 `input` 里） | `lib/prompt/golden/*.json` |
| 2 | prompt `v1_schema`：补每类节点必需字段（`tool_call` 必须有 `tool`/`arguments`/`output_keys`），并显式要求把任务参数写进 `arguments`；`format-only` 保留可复现 | `scripts/measure-baseline.py` |
| 3 | **修聚合 bug**：L1/L2/L3 的分母此前是**全部样本数**（54），而应是**该难度档的样本数**。16 个 L1 任务全过也只显示 `16/54 = 0.296`。已修（并在样本上记录 `difficulty`） | `scripts/measure-baseline.py::aggregate_results` |

> 第 3 项是**既有实现 bug**（2026-12-10 时 L1/L2/L3 全 0，掩盖了它）。
> 若不修，v2 会被读成「task_success 只有 ~30%」，而实际是 ~99%。

## 三、⚠️ 口径警告（必须与数字一起读）

1. **`task_success` 仍是子串代理**：`judge_task_success` 判的是「模型输出是否包含
   `validation_rules` 里的每个字符串」。它不是「执行 DSL 后结果满足 `success_criteria`」。
   ADR-0074 的定义是后者 ⇒ **本基线测的是「能否按格式把给定参数组织成合法 DSL」**。
2. **判据值来自 `input`，所以「照抄」即可命中**：为了让任务可判（避免上一轮「input 推不出期望值」），
   我们把每个参数值写进了任务描述。代价是：模型只要把输入参数搬进 `arguments` 就能通过。
   ⇒ 本 PASS **不能**读作「模型能自主完成这些任务」，只能读作「格式与参数搬运正确」。
3. **与 v1 不可比**（见 §一）。
4. **`parse_valid` 的 99.4% 是真实改进**（用项目自己的 `MarkdownParser` 判定，非近似器）：
   从 0.383 → 0.994 主要归因于 prompt 补了 `output_keys`（v1 的 162 条响应含 `output_keys` 的为 0/162）。

## 四、每模型结果

| 模型 | n | parse_valid | L1 | L2 | L3 |
|---|---:|---:|---:|---:|---:|
| `subq-savant-1.4-free` | 54 | 0.981 | 1.000 | 0.955 | 1.000 |
| `mimo-v2.6-flash` | 54 | 1.000 | 1.000 | 1.000 | 1.000 |
| `qwen3.8-flash` | 54 | 1.000 | 1.000 | 1.000 | 1.000 |

唯一未命中：`utils_08`（`base64_decode`）的 1 个样本缺 3 条判据（`S:base64_decode` /
`S:output_keys` / `S:aGVsbG8=`）—— 模型未按工具名生成。

## 五、对 ADR-0074 / Wave 3 的影响

| 项 | 现状 | 建议 |
|---|---|---|
| ADR-0074 的 4 维判定规则 | **未改**（阈值与语义原样） | 维持 |
| `task_success` 的证据状态 | 从「无有效数据」→「**有数据，但判据是代理**」 | 见下 |
| Wave 3 的 Go 条件 | 按**当前**判定规则 = PASS | ⚠️ 若作者要求 `task_success` 是「执行达成」口径，则**仍未验证** ⇒ 需另立工作项（真执行判定） |

⇒ **建议**：把本 PASS 记为「格式与参数搬运」层面的通过；Wave 3 的放行决定应显式接受
「`task_success` 用代理判据」这一前提，或另立 change 做**执行期**判定（用 DSL 引擎跑输出 +
检查 `output_keys` 结果）。本文件不代替该决策。

> **⚠️ 2026-12-12 裁决结果（作者签批）**：作者已选择 **「接受代理口径」** —— 即采纳上段建议的
> **第一条路径**：Wave 3 的放行**显式接受**「`task_success` 用代理判据」这一前提，本 PASS 记为
> 「**格式与参数搬运**」层面的通过；「**执行期**判定」**未**另立 change（本轮不做，非被否决）。
> ⇒ 上表第 3 行的 ⚠️ 条件已消解：**Wave 3 的 Go 条件按代理口径 = PASS**；但
> 「`task_success` 是『执行达成』口径」这一维度**仍标为未验证**（不因接受代理口径而声称已验证）。
> 完整裁决见 [ADR-0074 §D4.2](../adr/adr-0074-prompt-evidence-gate.md)（含下游影响与撤销条件）。
> ⚠️ 阈值与判定规则**未改**（本裁决只登记读数口径）。

## 六、可复现命令

```bash
# 1) 判据可达性 + input 覆盖（应输出「通过」）
python3 scripts/check-golden-task-compat.py

# 2) golden 的 expected_output 能否被当前 parser 解析（应 54/54）
python3 - <<'PY'
import json, glob, subprocess
ids, texts = [], []
for f in sorted(glob.glob('lib/prompt/golden/*.json')):
    d = json.load(open(f)); ids.append(d['task_id']); texts.append(d['expected_output'])
payload = ''.join(json.dumps({"id": str(i), "text": t}, ensure_ascii=False) + "\n"
                  for i, t in enumerate(texts))
out = subprocess.run(["build-test/tests/parse_valid_probe"], input=payload,
                     capture_output=True, text=True, check=True)
ok = sum(1 for l in out.stdout.splitlines() if l.strip() and json.loads(l)["parse_valid"])
print(f"{ok}/{len(texts)}")
PY

# 3) 全量重跑（需要 OPENCODE_GO_KEY）
EVAL_BASE_URL=https://opencode.ai/inference/go/openai/v1 \
python3 scripts/measure-baseline.py --mode real --concurrency 3 \
  --models subq-savant-1.4-free,mimo-v2.6-flash,qwen3.8-flash \
  --prompts v1_schema --tasks-dir lib/prompt/golden \
  --output /tmp/opencode/baseline-v2.json

# 4) 决议
bash scripts/evidence-gate-v1.sh /tmp/opencode/baseline-v2.json
```
