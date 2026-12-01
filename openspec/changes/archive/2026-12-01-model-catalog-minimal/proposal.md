# Proposal — Phase 2.0 最小模型目录（Pi 条目 #51）

## Why

路线图 `§四 2.0` 要求先做「最小模型目录」，理由是**依赖倒置**：2.2 压缩 v2 的触发阈值是
`contextTokens > contextWindow - reserveTokens`，而 `contextWindow` 现在**无来源**
（baseline §F #51 = ❌「无 contextWindow 数据」）。不做 2.0，压缩只能写死阈值。

当前的实际状态（取证于本 change 立项时）：

| 位置 | 现状 | 问题 |
|------|------|------|
| `src/common/llm/llm_types.h:136` | `ModelInfo::context_window` 字段存在 | **全仓无生产消费方** —— 只有 `pdk/model_router` 与测试读它 |
| `src/common/llm/cloud_adapter.cpp:438` | cloud provider 的 `ctx_window` 硬编码 **4096** | 注释写「cloud provider 通常提供大上下文」，代码写 4096 —— **自相矛盾**；`qwen-plus` 真实窗口约 128K |
| `src/core/context_compactor.h` | 构造参数是裸 `size_t threshold` | 阈值与模型**完全脱钩** |
| `src/core/context_compactor.cpp:104` | `should_compact` 只比阈值 | 无「按物理模型算窗口」的入口 |

若把「provider 自述覆盖」直接接上去而不先修 provider 侧的自述值，
`qwen-plus` 会被按 4096 算窗口 ⇒ `4096 - 16384 < 0` ⇒ 压缩阈值变成负数 ⇒ 压缩永远触发。
**因此 2.0 必须同时让 provider 的自述值可信**，否则「覆盖」是毒药而非能力。

## What Changes

1. **新增 contract 层模型目录**（`include/agenticdsl/contract/model_catalog.h`，header-only）：
   - `ModelDescriptor`：`id / provider / context_window / max_output / input_modalities / price / source`；
   - `ModelCatalogSource`（`Static` / `Provider` / `Default`）—— **取值来源可查证**；
   - `builtin_model_catalog()`：内置静态表（精确 id 匹配）；
   - `lookup_model(id)` / `lookup_model(id, provider_models, warn)`；
   - `compaction_threshold_tokens(descriptor, reserve_tokens)`：阈值换算 + 下限保护。
2. **未收录模型走保守默认并告警**：`source == Default` + 窗口/输出取保守默认 +
   告警文本（`ModelCatalogWarn` 出口，调用方可注入以记录）。
3. **provider 自述覆盖静态表**：`lookup_model` 的优先级 = provider 自述 > 静态表 > 保守默认
   （#51 的语义是「按**实际物理模型**取值」⇒ 谁真正在跑就听谁的）。
4. **L1 适配器**（`src/common/llm/model_catalog_adapter.{h,cpp}`）：
   `ILLMProvider::ModelInfo` 列表 → `ModelDescriptor` 列表（能力 → 输入模态）。
5. **修 provider 侧的自述值**（`src/common/llm/cloud_adapter.cpp::available_models`）：
   4096 占位值改为**按目录查真实窗口**（未收录 ⇒ 保守默认）—— 让第 3 条的「覆盖」语义成立。
6. **`ContextCompactor` 阈值随模型变化**（`src/core/context_compactor.{h,cpp}`）：
   新增按 model id 构造的重载 + `threshold_tokens()` / `model()` 访问器；
   **既有 `ContextCompactorImpl(size_t threshold, ...)` 构造路径零改动**（不回归）。
7. **同步 `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS`**（新增 `model_catalog.h`）——
   contract 头进 PDK 清单是既有纪律（15 → 16 头）。

## Out of Scope

- **thinking level**（#45/#46）、**虚拟模型路由**（#47/#48/#50）、**多模态请求构造**
  —— 属 Phase 4（提案 `coding-agent-model-metadata` 的第 2/4/6 项），本 change 只做第 1 项切片。
- **压缩本身**（切点白名单 / 追加 `compaction` entry / 迭代压缩 / 分支摘要）—— 属 2.2，
  且其 on-disk 语义变更需先过 ADR 门（ADR-0079 amendment）。
- **chat 主路径接线**（ChatSession 按模型算阈值）—— 属 2.2 的检查点批次；2.0 只提供能力与数据。
- 不改 `pdk/model_router` 的既有路由语义；不改 `ILLMProvider` 的公开接口（`ModelInfo` 不加字段）。
- 不做远程目录刷新（价格/窗口是人手快照，见 `design.md` D3）。

## Acceptance Criteria

- [ ] 目录条目含 `contextWindow` / `maxOutput` / 输入模态 / 价格；未收录模型 ⇒
      `source == Default` + 保守默认窗口 + **告警被触发**（注入 warn sink 可断言）。
- [ ] provider 自述覆盖静态表：同 id 且 `context_window > 0` ⇒ 取 provider 的窗口，
      `source == Provider`。
- [ ] `ContextCompactor` 阈值随模型变化：两个不同窗口的模型 ⇒ 两个不同阈值；
      阈值 == `context_window - reserve`（窗口足够大时）。
- [ ] 阈值下限保护：窗口 ≤ 预留 ⇒ 阈值仍为正且 < 窗口（不得 ≤ 0）。
- [ ] 既有 `ContextCompactorImpl(size_t threshold, ...)` 构造路径行为不变（零回归）。
- [ ] `cloud_adapter` 自述的窗口不再恒为 4096（按目录查真实值；未收录 ⇒ 保守默认）。
- [ ] 全量 `ctest -LE must_realllm` 零退化；5 个守卫全绿。
