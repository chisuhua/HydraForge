# Evidence Gate `task_success` 维度：golden 任务集兼容性诊断（2026-12-11）

> **用途**：解释 ADR-0074 §D4.1 末尾记录的「D4 的 Go 条件（task-success 三档）至今没有有效数据」，
> 并给出**为什么「只修 `validation_rules` 旧格式 + 重跑」不能解决**的实证。
>
> **不是结论变更**：ADR-0074 的阈值与判定规则（FAIL 档按 `parse_valid < 85%`）**未改**；
> 本文只把「task_success 为何不可用」从一句推断升级为**可复现的三条证据**。

## 一、结论（先读这一节）

`task_success` 维度当前**不可用**，根因**不是单一的判据格式问题**，而是三条叠加：

| # | 根因 | 证据 |
|---|---|---|
| 1 | 判据是 **DSL 旧方言**（`## <domain>.<name>` + 节点字段行） | 184 条判据里 **56 条**是旧方言专项（`P:##…` / `P:->`），在当前 parser 输出中**结构上不可达** |
| 2 | **prompt 未要求节点字段**（尤其 `output_keys`） | 2026-12-10 的 162 条真实响应中，含 `output_keys` 的样本 **0/162**；而 parser 对 `tool_call`/`assign` **强制**要求它 |
| 3 | **golden 任务的 input 信息量不足** | `expected_output` 的 107 个值 token 中，只有 **3/54** 个任务的 input 能覆盖全部期望值（例：`inference_02` input = 「加载模型。」，期望 `qwen-7b` / `q4`） |

⇒ **判据改写（去 `P:##`、`field: value` → `value`）后离线重算**：`task_success` 仅 **10.5%**
（L1 0.104 / L2 0.106 / L3 0.104），且 **25/54 个任务在 3 个模型的所有样本下命中率为 0**
⇒ 判据可达性不足，结论是**判据 + prompt + 任务设计三者都要改**，不是「改个前缀再重跑」。

## 二、证据（可复现）

### 2.1 判据分类（旧方言占比）

```
$ python3 scripts/check-golden-task-compat.py
== 1. 判据分类（旧方言占比）==
  old_heading  rules= 55  tasks=54      # `P:## auth.approve_permissions` 这类
  field_value  rules= 58  tasks=39      # `S:scope: system` 这类
  old_arrow    rules=  1  tasks= 1      # `P:->`
  bareword     rules= 70  tasks=40
  → 旧方言专项判据（heading/arrow，当前 parser 输出中不可达）: 56/184
```

### 2.2 162 条真实响应上的实测命中率（按判据类别）

用 2026-12-10 真实 3 模型 baseline 的原始响应（`/tmp/opencode/baseline-real.json`，未入库）：

| 类别 | 判据-样本数 | 命中 | 命中率 |
|---|---:|---:|---:|
| `P:##heading` | 162 | 0 | **0.000** |
| `S:field:value` | 174 | 1 | **0.006** |
| `S:bareword` | 70 | 47 | 0.221 |
| `S:##other` | 3 | 0 | 0.000 |

### 2.3 prompt 缺字段：`output_keys` 出现率 0%

```
$ python3 scripts/check-golden-task-compat.py --responses /tmp/opencode/baseline-real.json
== 3. 实测（模型原始响应）==
  样本数: 162
  含 output_keys 的样本: 0/162  (0.000)
```

`measure-baseline.py` 的 prompt 骨架只给 `id` / `type` / `next`，**没有** `output_keys`
⇒ 模型输出必然触发 parser 的 `Missing 'output_keys' in node`（2026-12-10 的 15 次 parse 失败即此）。

### 2.4 input 信息量：51/54 个任务推不出期望值

```
$ python3 scripts/check-golden-task-compat.py
== 2. input 信息量（模型能否从任务描述推出期望值）==
  expected_output 的值 token 总数: 107
  input 完全覆盖期望值的任务: 3/54
  input 覆盖不全的任务: 51
```

典型：

| 任务 | input | expected_output 的关键值 | 可推出？ |
|---|---|---|---|
| `inference_01` | 初始化引擎。 | `m.gguf`, `4096` | ❌ |
| `inference_02` | 加载模型。 | `qwen-7b`, `q4` | ❌ |
| `utils_05` | 暂停 5 秒。 | `5000` | ❌（input 只有「5 秒」，期望是毫秒） |
| `loop_03` | fork-join 并行。 | `b1`, `b2`, `wait_all` | ❌ |

⇒ 即使判据格式修好、prompt 补上字段，模型也**无法**输出这些值 —— 它们只存在于 `expected_output`，
而模型只看得到 `input`。

## 三、为什么「只修 validation_rules + 重跑」不够（离线反证）

把判据做**温和升级**（丢 `P:##` / `S:##` / `P:->`；`S:field: value` → `S:value`；
保留 bareword），在同一批 162 条响应上重算：

| 口径 | L1 | L2 | L3 | 总体 |
|---|---:|---:|---:|---:|
| 原判据（旧方言） | 0.000 | 0.000 | 0.000 | **0.000** |
| 温和升级判据 | 0.104 | 0.106 | 0.104 | **0.105** |

且 25/54 个任务在 3 个模型上 **best = 0.00**（判据在这一批输出中**任何**样本都不命中）。

⇒ 升级判据把「结构上不可能」变成「实际也几乎不可能」，但**不产生可用的 task_success 数据**。
这不是判据写法的细枝末节，而是 §二 的根因 2/3。

## 四、修复路径（需作者裁决，本文件不代替决策）

| 路径 | 内容 | 成本 | 可信度 |
|---|---|---|---|
| **A. 重设计 golden 任务集**（推荐） | input 补足参数（如「加载 qwen-7b 的 q4 量化模型」）+ `expected_output` 升级为新方言 + `validation_rules` 同步；prompt 补每类节点必需字段（`output_keys`/`arguments`）+ 登记新 `prompt_version`；再全量重跑 | 高（54 任务 × 设计 + 3 模型 × 54 样本重跑） | 高（task_success 真正可判） |
| **B. 改口径为「结构合规」** | `task_success := parse_valid ∧ 节点数≥2 ∧ 含 end ∧ 含 output_keys` | 低（一次重跑） | 中（测「可执行性」而非「任务达成」，与 ADR-0074 的 `success_criteria` 语义有偏差，需改 ADR 文字） |
| **C. 维持「不可用」并立项** | 不产出 task_success 数据；把路径 A 立为独立工作项 | 最低 | —（诚实，但 D4 的 Go 条件仍缺数据） |

⚠️ **注意 2（ADR-0074 §D4.1 口径 2 的对照实验）**：同一模型、同一批任务，仅「格式约束」0.333 →
「加每类节点必需字段清单」0.600。这证明**prompt 补字段是必要条件**，但 0.600 仍 < 0.85，
所以即便走路径 A，`parse_valid` 也**未必**能过线 —— 这是产品层结论，不因本次诊断改变。

## 五、与本次 B3/C1 验证的关系（同批产出）

- **B3**：`CloudLLMAdapter` 的「边收字节边解析 SSE」路径此前只用 mock provider 验过。
  已用本地 chunked SSE（慢速逐块）做**真实 HTTP** 端到端验证：首块 301ms / 总时长 1503ms
  ⇒ 真增量成立。已固化为守卫 `tests/test_cloud_stream_sse.cpp`（2 个突变体实测变红：
  推迟增量 feed ⇒ `first_ms == total_ms`；取消不设 `err_` ⇒ `error()` 为空）。
- **C1**：同一验证发现**取消语义缺陷** —— `CloudStreamingGenerationStream::next()` 在
  `stop_requested` 时只置 `active_=false`，`error()` 恒 `nullopt`；`ProviderLLMTool` 因此把
  取消报成 `ok=true` ⇒ 上层无法区分「正常结束」与「用户取消」，违反 ADR-0001
  「`Cancelled` 区分用户主动取消 vs 错误取消」。**已修**（两条流式路径 + `ProviderLLMTool`
  的 `cancelled` 传播），守卫 `test_dsl_call_realtime_streaming` 的取消用例 + 突变体验证。

## 六、可复现命令

```bash
# 1) 兼容性诊断（无副作用）
python3 scripts/check-golden-task-compat.py

# 2) 带真实响应做实测命中率（需要 2026-12-10 的 baseline 产物）
python3 scripts/check-golden-task-compat.py --responses /tmp/opencode/baseline-real.json

# 3) 本次新增的两个守卫
cmake --build build-test --target test_cloud_stream_sse test_dsl_call_realtime_streaming -j4
./build-test/tests/test_cloud_stream_sse
./build-test/tests/test_dsl_call_realtime_streaming
```
