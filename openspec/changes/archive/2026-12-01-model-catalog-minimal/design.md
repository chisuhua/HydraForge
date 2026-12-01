# Design — Phase 2.0 最小模型目录

> 关联：`.rddf/improvements/coding-agent-model-metadata.md`（第 1 项切片）·
> roadmap `§四 2.0` · baseline §F #51 · ADR-0021 §3.5（分层）· ADR-0079（on-disk 语义，本 change 不触碰）。

## 一、分层与落点

| 落点 | 层 | 理由 |
|------|----|------|
| `include/agenticdsl/contract/model_catalog.h` | L3 contract（header-only） | core 与 PDK 都要用；PDK 公开头不得反向依赖 `src/common/llm/*`（ADR-0021 §3.5）。header-only ⇒ 不引入链接期依赖，PDK 同步只需拷头文件 |
| `src/common/llm/model_catalog_adapter.{h,cpp}` | L1 | `ModelInfo` 在 L1（`llm_types.h`）⇒ 转换必须发生在 L1 |
| `src/core/context_compactor.{h,cpp}` | core | 阈值消费方 |

**为什么放 contract 而不是 `src/core/`**：2.2 的压缩检查点在 `pdk/chat_session`（PDK），
若目录只在 core，PDK 就要反向依赖 core ⇒ 违反分层。contract 是双方共同的下层。

## 二、数据模型

```cpp
enum class ModelModality { Text, Image, Audio };

struct ModelPrice {
  double input_per_mtok = 0.0;    // 0.0 = 未知
  double output_per_mtok = 0.0;   // 0.0 = 未知
  std::string currency = "USD";   // "USD" / "CNY" —— 各自计价，不做汇率换算
};

enum class ModelCatalogSource { Static, Provider, Default };

struct ModelDescriptor {
  std::string id;
  std::string provider;
  std::int64_t context_window = 0;   // tokens
  std::int64_t max_output = 0;       // tokens
  std::vector<ModelModality> input_modalities;
  ModelPrice price;
  ModelCatalogSource source = ModelCatalogSource::Default;
};
```

**`price.currency` 为什么存在**：DashScope 按 CNY 计价、OpenAI/Anthropic/DeepSeek 按 USD。
若只存一个数字就必须做汇率换算 ⇒ 引入一个**没有权威来源**的汇率（编造风险）。
存币种 + 各算各的 ⇒ 事实保真。`0.0` 一律表示「未知」，不表示「免费」。

**`source` 为什么存在**：取值来源必须可查证 —— 出了问题要能回答
「这个 131072 是目录说的、provider 说的，还是兜底默认值？」。这同时让「未收录走默认」
成为**可断言的事实**而不是一句注释。

## 三、决策

### D1 取值优先级 = provider 自述 > 静态表 > 保守默认

roadmap §四 2.0 原文：「内置静态表 + provider 返回值覆盖」。
本 change 按此实现，理由：#51 的语义是「按**实际物理模型**计算」⇒ **谁真正在跑就听谁的**。

provider 自述的来源是 `ILLMProvider::available_models()` —— 它报的是**当前配置的那个模型**，
对本机 llama/http 适配器就是真实的 `n_ctx`（`llama_adapter_provider.cpp:84` / `http_adapter.cpp:81`），
比任何静态表都准。

⚠️ **这个优先级只有在 provider 自述值可信时才成立** —— 见 D2。

### D2 同时修 `cloud_adapter` 的 4096 占位值（否则「覆盖」是毒药）

`cloud_adapter.cpp:438` 把 `ctx_window` 硬编码为 4096，而它自己的注释写
「cloud provider 通常提供大上下文」—— **代码与注释自相矛盾**。
若不修：`qwen-plus` 的窗口会被按 4096 算 ⇒ 阈值 `4096 - 16384 < 0`。

修法：`cloud_adapter` 按**同一张目录**查真实窗口（未收录 ⇒ 保守默认）。
⇒ D1 的「provider 覆盖」对 cloud provider 而言等价于「目录取值」，但**接口语义自洽**；
而对本地 llama/http 适配器，provider 自述仍是更高优先级的真实值。

**为什么不在 catalog 里反转优先级（静态表优先）**：那会让「provider 覆盖」名不副实，
且本机小窗口模型（`llama` n_ctx=4096 但模型名恰好在表里）会被错误地按大窗口算。
宁可让 provider 说话 —— 前提是 provider 说的可信（D2 保证了这一点）。

### D3 静态表是**人手快照**，不做远程刷新

数据源是官方定价页 / 模型卡，**会漂移**（DeepSeek 调过价、qwen 分档）。
2.0 不做远程刷新（无网络依赖、无缓存失效逻辑）⇒ 取值可能过期。

缓解：
- 目录头注释写明「价格/窗口是人手快照，变更需人工更新」+ 快照日期；
- 价格 `0.0` = 未知 ⇒ 调用方 MUST NOT 把 0 当成免费（成本仍以 provider 实际返回为准，
  见 `CostTrackingDecorator`）；
- `max_output` 同理：`ModelInfo` **不携带**该字段 ⇒ L1 适配器留 0（未知），
  merge 时 0 不覆盖静态表的值。

### D4 未收录模型 = 保守默认 + 告警

- 窗口保守默认 `kDefaultContextWindow = 16384`：
  - **偏小是安全的失败模式** —— 窗口假设过大 ⇒ 超出模型真实窗口 ⇒ provider 400（硬失败、任务丢）；
    假设过小 ⇒ 提前压缩（软失败，任务继续）。
  - 不取更小的值（如 8192）：主流模型窗口 ≥128K，未收录模型按 8192 算 ⇒ 阈值退化为半窗（4K）
    ⇒ 几乎每轮都压缩、细节反复丢失。
  - 真正的成本控制靠**目录收录**（主流模型都在表内）+ 2.2 的按模型可配阈值。
- 输出保守默认 `kDefaultMaxOutput = 4096`；
- 告警出口 `ModelCatalogWarn`（`std::function<void(const std::string&)>`）：
  **不写死 stderr**（契约层不引日志依赖），由调用方注入。
  `ContextCompactor` 注入的实现写 `LOG_WARN`（stderr 日志 ⇒ 「日志可查」）；
  测试注入捕获实现 ⇒ 告警可断言。

### D5 阈值换算与下限保护

```
threshold = context_window - reserve_tokens
若 threshold < kMinCompactionThreshold(1024)：
    threshold = context_window / 2      # 预留超过窗口（小窗口 / 保守默认）⇒ 退化为半窗
若 threshold < 1：threshold = 1
若 threshold >= context_window：threshold = max(1, context_window - 1)
```

**为什么需要下限保护**：`reserve_tokens` 默认 16384（roadmap 2.2 的口径），
而保守默认窗口只有 8192、本机 mock 只有 4096 ⇒ 直接相减得负数。
`threshold <= 0` 会让 `should_compact()` **恒真** ⇒ 每轮都压缩。
退化到「半窗」而不是「1」：1 会导致几乎立刻触发压缩。

### D6 `ContextCompactor` 双构造路径并存

- 既有 `ContextCompactorImpl(size_t threshold, llm, bus)` —— **一字不改**（既有测试与
  `DSLEngine::set_context_compactor` 依赖它）；
- 新增 `ContextCompactorImpl(std::string model_id, llm, bus, reserve_tokens = kDefaultReserveTokens)`。

两个重载的首参类型不同（`size_t` vs `std::string`）⇒ 无歧义。

## 四、静态表内容（快照日期 2026-12-01）

| id | provider | contextWindow | maxOutput | 输入模态 | 价格（每百万 token） |
|----|----------|---------------|-----------|----------|----------------------|
| `qwen-plus` | dashscope | 131072 | 8192 | Text | 0.8 / 2.0 CNY |
| `deepseek-chat` | deepseek | 131072 | 8192 | Text | 0.27 / 1.10 USD |
| `gpt-4o-mini` | openai | 128000 | 16384 | Text | 0.15 / 0.60 USD |
| `gpt-4o` | openai | 128000 | 16384 | Text, Image | 2.50 / 10.00 USD |
| `claude-3-5-sonnet` | anthropic | 200000 | 8192 | Text, Image | 3.00 / 15.00 USD |
| `mock-llm-v1` | mock | 4096 | 4096 | Text | 0 / 0（本地 mock，无计费） |

`mock-llm-v1` 的 4096 与既有测试断言一致（`tests/test_model_router_policy.cpp:82`）。

**这张表不是白名单** —— 查表按精确 id 命中；未命中即走保守默认（D4）。

## 五、测试设计（`tests/test_model_catalog.cpp`）

| # | 用例 | 判据 |
|---|------|------|
| 1 | 静态表命中 | `lookup_model("qwen-plus")` ⇒ `source==Static`、窗口 131072、`max_output>0`、模态含 Text |
| 2 | 未收录 ⇒ 默认 + 告警 | `source==Default`、窗口 == `kDefaultContextWindow`、**warn sink 收到非空文本** |
| 3 | provider 覆盖静态表 | 同 id 且 ctx>0 ⇒ 取 provider 窗口、`source==Provider` |
| 4 | provider 覆盖未收录模型 | `source==Provider`、窗口取 provider 值、**不告警** |
| 5 | L1 适配器 | `ModelInfo{Vision}` ⇒ 模态含 Image；`ModelInfo{Chat}` ⇒ 含 Text |
| 6 | 阈值随模型变化 | 两个不同窗口 ⇒ 两个不同阈值；大窗口时 == ctx - reserve |
| 7 | 阈值下限 | 小窗口（<= reserve）⇒ 阈值 > 0 且 < 窗口 |
| 8 | compactor 阈值随模型 | `ContextCompactorImpl("qwen-plus", ...)` ⇒ `threshold_tokens()` == 目录换算值；`model().source==Static` |
| 9 | compactor 未知模型 | `source==Default` ⇒ 阈值 == 保守默认换算值 |
| 10 | 既有构造路径零回归 | `ContextCompactorImpl(4096, ...)` ⇒ 阈值仍是 4096 |

## 六、风险

| 风险 | 缓解 |
|------|------|
| 价格/窗口快照过期 | D3 的显式注释 + `0.0 = 未知` 约定；真实成本仍以 provider 返回为准 |
| `provider 覆盖` 被不诚实的自述毒化 | D2 修掉唯一已知的占位值；`source` 字段让每次取值可追溯 |
| `reserve > window` ⇒ 阈值负数 | D5 的下限保护 + 用例 7 |
| 与 2.2 的接口漂移 | 阈值换算函数是 contract 层的纯函数 ⇒ 2.2 直接复用，不另起一套 |
