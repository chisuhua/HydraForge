# evidence-gate-golden-task-redesign

**优先级**: 🟠 P1（ADR-0074 D4 的 Go 条件缺有效数据；Wave 3 推进的前置证据）
**来源**: 2026-12-11 `task_success` 维度诊断（`docs/audits/2026-12-11-golden-task-compat-diagnosis.md`，三条根因有实测数据）
**阶段**: pi-alignment 收尾 | **分类**: test-assets / measurement | **类型**: debt-redesign
**主题**: Evidence Gate 的 golden 任务集（旧方言）与当前 parser / prompt 的**三方不兼容**
**Baseline items**: （无）

## Status: ✅ SHIPPED (2026-12-11)

> 交付：golden 54/54 重设计（新方言 + input 含全部判据 token）+ prompt `v1_schema` +
> 修聚合 bug（L1/L2/L3 分母）+ 162 样本重跑。
> 结果：`parse_valid 0.994` / L1 1.000 / L2 0.985 / L3 1.000 ⇒ PASS（按现行 4 维规则）。
> ⚠️ `task_success` 仍是**子串代理**；本 PASS 只证明「格式与参数搬运」，不证明「自主完成任务」。
> 详见 `docs/audits/2026-12-11-execution-baseline-real-v2.md`。

## Why

### 1. `task_success` 恒 0，而 ADR-0074 的 Go 条件要求它

ADR-0074 的 Go 条件 = `parse_valid ≥90%` ∧ `L1 ≥70%` ∧ `L2 ≥50%` ∧ `L3 ≥30%`。
2026-12-10 的真实 3 模型 baseline：`parse_valid 0.383` ⇒ FAIL，而 `task_success L1/L2/L3 = 0/0/0`
（ADR-0074 §D4.1）。**该维度至今没有有效数据**。

### 2. 三条根因（`scripts/check-golden-task-compat.py`，可复现）

| # | 根因 | 实测 |
|---|---|---|
| 1 | 判据是 **DSL 旧方言**（`## <domain>.<name>` + 节点字段行） | 184 条判据中 **56 条**是 `P:##…`/`P:->`，当前 parser 输出中结构上不可达；`S:field: value` 类命中率 **0.006** |
| 2 | **prompt 未要求 `output_keys`** | 2026-12-10 的 162 条响应含 `output_keys` 的为 **0/162**；而 parser 对 `tool_call`/`assign` 强制要求 |
| 3 | **golden 的 `input` 推不出 `expected_output` 的值** | `expected_output` 的 107 个值 token 中，只有 **3/54** 个任务的 input 能覆盖（例：`inference_02` input=「加载模型。」→ 期望 `qwen-7b`/`q4`） |

### 3. 「只修 `validation_rules` 前缀」已实测无效

在 162 条真实响应上做「温和升级判据」（丢 `P:##`、`field:value`→`value`）后离线重算：
`task_success` 仅 **10.5%**，且 **25/54 个任务在 3 个模型上 best=0**。
⇒ 必须**同时**改 prompt 与任务集，否则判据再好也没有可命中的输出。

## What Changes

按 **路径 A**（作者 2026-12-11 裁决）执行，三件事缺一不可：

### A1. 重设计 `lib/prompt/golden/*.json`（54 个）

- **`input` 补足参数**：把 `expected_output` 里的关键值（模型名、量化档、路径、数字、阈值）
  写进自然语言任务描述。例：`inference_02` → 「加载 `qwen-7b` 的 `q4` 量化模型」。
- **`expected_output` 升级为新方言**：
  `# AgenticDSL \`/main\`` + fenced yaml + `# --- BEGIN/END AgenticDSL ---` +
  `nodes:`（`id` / `type` / `output_keys` / 必要字段）。
- **`validation_rules` 改为新方言可判据**：
  - 删除 `P:##…` / `P:->` / `S:##…`（旧方言结构标记）；
  - `S:<关键值 token>`（该值必须在 **input 中出现**，保证模型可见）；
  - 可加 1 条结构判据（如 `S:type: tool_call`），但**不得**依赖模型自拟的节点 id。

### A2. 修 prompt（`scripts/measure-baseline.py`）

- `PROMPT_TEMPLATE` 补**每类节点的必需字段**：
  - `tool_call`：`tool` / `arguments` / `output_keys`
  - `assign`：`assign` / `output_keys`
  - 其余类型给出最小必需字段清单。
- **登记新 `prompt_version`**（ADR-0074 D3：prompt 版本是被测变量）——
  建议 `V1_schema`，并在产物与 ADR 里写明「与 2026-12-10 的 `format-only` 版本不可直接比较」。
- 保持 temperature=0 与单次采样声明（不引入新变量）。

### A3. 重跑 + 判定 + 回填

- 3 模型（`subq-savant-1.4-free` / `mimo-v2.6-flash` / `qwen3.8-flash`）× 54 任务 = **162 样本**。
- 产出 `docs/audits/2026-12-1x-execution-baseline-real-v2.{md,json}` + verdict。
- 回填 ADR-0074 §D4.1（**追加**，不改历史）：新 `prompt_version` 的 4 维数字与判定。
- **诚实口径**：`task_success` 仍是**子串代理**（不是「执行 DSL 后达成 success_criteria」）；
  该偏差必须写进审计与 ADR（若要真执行判定，属另一个工作项）。

## Acceptance Criteria

- [ ] `lib/prompt/golden/*.json` **54/54** 的 `expected_output` 能被**当前 parser** 解析
      （用 `parse_valid_probe` 批量验证，0 失败）。
- [ ] **54/54** 任务的 `validation_rules` 中，**每个值 token 都出现在该任务的 `input` 里**
      （`scripts/check-golden-task-compat.py` 的 §2 从「3/54」变为「54/54」，可机判）。
- [ ] 判据里 **0 条** `P:##` / `P:->` / `S:##`（旧方言专项归零）。
- [ ] `PROMPT_TEMPLATE` 含 `output_keys` 与 `arguments` 的显式要求；`prompt_version` 已登记。
- [ ] 162 样本重跑完成（`api_errors = 0`），产出 baseline JSON + markdown + verdict。
- [ ] `task_success` 三档**有非零数据**；若仍为 0，必须给出逐任务原因（不得只报数字）。
- [ ] 审计与 ADR-0074 明确写出：**`task_success` 是子串代理**；与旧 baseline 不可直接比较（换 prompt）。
- [ ] 门禁零回归：root `ctest -LE must_realllm` 全绿；`adr_lint` / `docs_drift_audit` / 索引 / 状态守卫全绿。

## Capabilities

- Evidence Gate 的 `task_success` 维度**第一次有可信数据**（且判据可被机器复现）。
- golden 任务集重新成为**可用的回归资产**（而不是「只读的历史存档」）。
- prompt 版本与判定的关系被写实（后续换 prompt 不会误与旧数据比较）。

## Impact

- **改动面**：`lib/prompt/golden/*.json`（54）、`scripts/measure-baseline.py`（prompt + 版本）、
  `docs/audits/`（新产物）、`docs/adr/adr-0074-prompt-evidence-gate.md`（追加 §D4.1 记录）。
  **不改** `src/`（判定器 `parse_valid_probe` 已够用）。
- **风险**：
  1. 重跑消耗 token（≈20 万，2026-12-10 实测量级）—— 先做 **pilot（1 模型 × 10 任务）** 验证方向，再全量；
  2. 即便修好，`parse_valid` 仍可能 <85%（2026-12-10 的对照实验：加字段 schema 后 0.600）⇒
     **FAIL 结论可能不变**；本工作项的价值是「让证据有效」，不是「保证通过」；
  3. 判据仍是代理 ⇒ 不得宣称「task success 高即模型会做任务」。
- **估时**：2–4 天（54 任务设计 1–2 天 + prompt 0.5 天 + pilot/全量重跑 0.5 天 + 文档 0.5 天）。
- **依赖**：无（`parse_valid_probe` / `measure-baseline.py` 均已存在）。

## 备注：为什么不是「改结构合规口径」

作者 2026-12-11 已在 A（重设计任务集）/ B（结构合规）/ C（维持并立项）中选定 **A**。
B 虽然便宜，但测的是「可执行性」而非「任务达成」，会让 ADR-0074 的 `success_criteria`
语义进一步稀释 —— 不作为本提案路径。
