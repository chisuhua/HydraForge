# Design — Evidence Gate 真实 3 模型 baseline

## D1. HTTP client（`call_model_real`）

- **stdlib `urllib.request`**，不引新依赖（仓库脚本一贯只用 stdlib）。
- 可配（优先级 env > CLI > 默认）：
  `EVAL_BASE_URL`(默认 `https://opencode.ai/inference/go/openai/v1`) / `OPENCODE_GO_KEY` / `EVAL_TIMEOUT`(默认 60s)。
- **两个必需头**（实测得出，缺任一即失败）：

  | 头 | 缺了会怎样 |
  |---|---|
  | `User-Agent: opencode/1.0`（**非** Python 默认 UA） | Cloudflare 返回 `403 error code: 1010`（浏览器完整性拦截） |
  | `x-opencode-session: <uuid4>` | `400 {"type":"MissingSessionID"}` |

- 重试：仅对 **429 / 5xx / 超时** 重试（最多 2 次，指数退避 1s/2s）；**不重试** 400/403
  （那两类是配置/权限问题，重试只浪费时间并掩盖真实原因）。
- 请求体：`{model, messages:[{role:user, content:<prompt>}], temperature:0, max_tokens}`。
  `temperature=0` 是为了**可复现**；⚠️ 但多数推理模型即使 `temperature=0` 也不保证完全确定 ⇒ 结论里必须写明「单次采样」。

## D2. `parse_valid` 判定器（用**项目自己的 parser**）

ADR-0074 §决策 D4 的定义是「LLM 输出能**解析为 ParsedGraph**」。规划中的 `tests/golden_suite/scorer.cpp`
从未落地 ⇒ 本 change 新增**最小 helper**：

```
tools/parse_valid_probe.cpp      # 新二进制，非测试
  输入：JSONL（每行 {"id": "...", "text": "..."}）
  输出：JSONL（每行 {"id": "...", "parse_valid": bool, "error": "..."}）
  实现：MarkdownParser::parse(text) —— 捕获异常；成功但**产出空图**也算失败（与「能解析为图」一致）
```

**为什么不用 Python 近似**（正则数 `## ` / 找 `graph:` 之类）：那会**改变被测量的量** ——
gate 的结论将建立在「我的近似」而非「产品真能解析」上。ADR-0074 的原始定义是 ParsedGraph，
判定器 MUST 用同一个 parser。

**批量模式**：54 task × 3 model = 162 次判定；每 task 只判一次（模型无关）⇒ 可先去重为 54 条，
但为保留「同一 task 不同模型的输出可能不同」的事实，实际按 (model, task) 判 162 条；parser 加载一次
（进程内循环），不每次起进程。

## D3. `task_success` L1/L2/L3

来自 golden task 的 `validation_rules`（样例：`P:## auth.approve_permissions` / `S:permissions`）：

| 规则前缀 | 语义 | 计入 |
|---|---|---|
| `P:` | 必须出现的**结构标记**（如 `## <node.type>`、`## end`） | 不满足 ⇒ `parse_valid=false` 的**独立**判据？**否** —— 归 `task_success` |
| `S:` | 必须包含的子串 | `task_success` |

⚠️ **`parse_valid` 与 `task_success` 必须分开**：一个输出可以「能解析为图」但「不满足该任务要求」
（例如解析成功、但漏了 `## end`）。把两者混同会系统性抬高 parse_valid。

L1/L2/L3 的归属：按 golden task 的 `difficulty` 字段（样例有 `"difficulty": "L1"`）分组统计，
而不是三级都判同一件事 —— 这与 ADR-0074 §决策 D4 的「L1/L2/L3 加权」口径一致。

## D4. 失败分类（必须分开计数，否则结论不可诊断）

| 类别 | 含义 | 归属 |
|---|---|---|
| `parse_error` | parser 抛异常 / 产出空图 | 计入 `parse_valid=false` |
| `rules_missing` | 解析成功但 `P:`/`S:` 未满足 | 计入 `task_success=false`（**不**计入 parse 失败） |
| `api_error` | 调用失败（HTTP / 超时 / 内容为空） | **单列**，MUST NOT 静默并入 `parse_valid=false` |

第三类若被静默合并，一次网络抖动就会被读成「模型能力差」——这是本 change 最容易制造假结论的地方。

## D5. 成本与限流

- 3 模型 × 54 task = **162 次调用**（`--prompts`/`--dimensions` 各取 1 —— 见下）。
  ⚠️ 现有脚本对每个 (dimension, prompt_version) 组合都**重复调用**（`call_model_real` 不接这两个参数），
  默认 4 dim × 3 prompt ⇒ 每模型 648 次。本 change MUST 把 real 模式收敛为
  **每 (model, task) 一次**，并把 `dimension`/`prompt_version` 降为**标签**（如实说明覆盖面收窄）。
- `--concurrency 3`（现有默认），失败重试 2 次。
- 成本：免费模型 0；flash 档按 token 记录（产物里写 `tokens_prompt/tokens_completion` 合计）。

## D6. 产物

- `docs/audits/2026-12-10-execution-baseline-real.yaml`：`baseline_id` / `mock_mode: false` /
  `llms{<model>: {parse_valid, task_success{L1,L2,L3}, api_errors}}` / `golden_tasks: 54` /
  `generated_at` / `endpoint` / `models` / `cost{tokens_*}` / `run_command`。
- `scripts/evidence-gate-v1.sh <baseline.json> --write-markdown <决议.md>` ⇒ 正式决议。
- 决议里 MUST 含「与 mock 0.8824 的差异解释」（若 > 5 个百分点）。

## D7. 与 ADR-0072 的关系

本 change 只**产出证据**。ADR-0072 的 D2 状态与整体 Status 由**决议结果**决定：
- PASS（parse_valid ≥90% + L1 ≥70% + L2 ≥50% + L3 ≥30%）⇒ D2 可关、整体 Status 可重新评估；
- Conditional（[85,90) 且 L1 ≥70%）⇒ D2 维持 Conditional，但**不再是「无真实数据」**；
- FAIL ⇒ 记录原因，D2 继续 N/A/Conditional 并给出后续动作。

⚠️ **改 ADR 状态属作者签批动作**（与 amendment 同规则）：本 change 只准备「改哪一行、依据是什么」，
由作者点头后落笔。
