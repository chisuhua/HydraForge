# 设计 — Phase 4.2：模型元数据与路由

> **范围**：#13 #45 #46 #47 #48 #50（6 条，同一批做：thinking 级别、级别采样、虚拟模型层、物理模型可观测、
> 多模态输入）。**不**改任何已签批 ADR 的决策条款；**不**扩 `ILLMProvider` 虚函数表。
> **前置事实**（本轮实测）：`OrchestrationILLMProvider`（`src/common/llm/orchestration_illm_provider.cpp`）
> **零生产调用方**（`grep` 全仓：只有它自己的文件命中）⇒ **路由不能接在那里**（否则改了不生效）。

---

## D1. thinking level 的三处落点 = 目录 / 请求 / 映射，缺一不可

| 层 | 落点 | 内容 |
|----|------|------|
| **数据**（模型支持什么） | `include/agenticdsl/contract/model_catalog.h`（contract，header-only） | `enum class ThinkingLevel { off, low, medium, high }` + `ModelDescriptor::thinking_levels`（支持的级别集合） |
| **意图**（本次要什么） | `src/common/llm/llm_config.h`（`LLMConfig`） | `std::optional<ThinkingLevel> thinking_level`（**不设 = 不改行为**） |
| **机制**（怎么下发） | contract 层 header-only 自由函数 | `thinking_request_fields(provider, level) -> nlohmann::json`（空 = provider 不支持 ⇒ **不下发**） |

**为什么用自由函数而不是 `ILLMProvider` 虚函数**：① `ILLMProvider` 有 8 个 provider 实现 + 插件实现
（PDK）⇒ 加虚函数 = 破坏面大且无必要；② 本仓**所有云端 backend 共用同一个 OpenAI 兼容 adapter**
（`llm_provider_factory.cpp:117-133`：openai / anthropic / deepseek / minimax / qwen / moonshot / custom
⇒ 同一个 `cloud_factory`）⇒ **只需一套映射**（`reasoning_effort`）；③ 纯函数可单测、可注入。

**`off` 的语义** = 显式关闭 ⇒ **不下发任何 thinking 字段**（而不是下发空值/0）。
**不设（nullopt）** = 不管 ⇒ **既有请求逐字不变**。

## D2. 按模型裁剪：**可读失败**，不静默降级

请求的级别 ∉ 该模型的 `thinking_levels` ⇒ **fail-fast**，错误信息点名模型与级别
（`model "gpt-4o-mini" does not support thinking level "high"`）。

**被否的替代：静默降级到最近的支持级别** —— 用户以为开了 high（更贵/更慢）实际是 low
⇒ **成本与行为都错了**，且用户看不到。宁可失败。

## D3. 按级别采样（#46）：**请求覆盖 > 级别覆盖 > 模型默认**

**难点**：`LLMConfig::temperature` 默认 `0.7f` ⇒ **无法区分**「用户显式设 0.7」与「默认值 0.7」
⇒ 若直接比较数值，级别覆盖会**永远压不过**用户显式值（或反之，语义含糊）。

⇒ **不改既有字段类型**（`float` → `optional<float>` 是破坏性变更，影响 92 个 TU）⇒
**新增** `std::optional<SamplingOverride> sampling_override`（`SamplingOverride{temperature?, top_p?, max_tokens?}`）
承载「请求覆盖」；级别覆盖来自目录 `sampling_by_level`；模型默认来自目录条目本身。

| 优先级 | 来源 | 落点 |
|-------|------|------|
| 1（最高） | 请求覆盖 | `LLMConfig::sampling_override` |
| 2 | 级别覆盖 | `ModelDescriptor::sampling_by_level[level]` |
| 3（最低） | 模型默认 | `ModelDescriptor` 既有字段（`max_output` 等） |

## D4. 虚拟模型层（#47）：**新装饰器** `RoutingProvider`，不复用死代码路径

**现状**：`IModelRouter::route(ctx, candidates) -> model_id` 是**纯选择**（`model_router.h:76-77`）；
唯一的注入点 `OrchestrationILLMProvider` **丢弃结果**且**不在生产路径**上。

⇒ **新装饰器** `RoutingProvider : public ILLMProvider`（同 `CostTrackingDecorator` 的既有模式）：

```
RoutingProvider(ILLMProvider& inner, IModelRouter& router, VirtualModelCatalog catalog)
  generate(req):
    1. req.params.model 命中虚拟模型？
         否 ⇒ 直接透传（physical_model = req.params.model, reason = "direct"）
         是 ⇒ route(ctx, 候选物理模型) ⇒ physical = 选中的物理 id
                ⇒ 复制 req，把 params.model 改成 physical（**不改原 request**）
                ⇒ reason = "user"（显式指定虚拟模型）/ "continuation"（同 run 后续轮）
    2. 调 inner.generate(改写后的 req)
    3. 把 physical_model + routing{virtual_model, physical_model, reason, state} 填进 GenerationResult
```

**为什么不接在 `OrchestrationILLMProvider`**：它零生产调用方（见前置事实）⇒ 接在那里 = 改了不生效。
**为什么不改 `ILLMProvider` 虚函数表**：D1 同理（破坏面）。
**为什么用装饰器而不是在 harness 里解析**：harness 是通用 turn 循环（ADR-0090），
模型选择是**宿主/装配层**的事；装饰器让**所有** provider 路径（chat / DSL / plugin）自动获得路由。

**候选集从哪来**：虚拟模型条目自带 `candidates`（物理模型 id 列表）⇒ **不依赖** `available_models()`
（`ModelInfo` 只有 name/capabilities/context_window/provider ⇒ 无 id 映射能力）。

## D5. 物理模型可观测（#48/#50）：**权威观测点 = 消息 + entry**，事件是附加面

**跨层问题**：路由发生在 provider 层（装饰器内），而 `model.selected` 扩展事件在 **provider 调用之前**
发射（`agent_harness.cpp:485-487`）⇒ **那一刻物理模型还不可知**。

⇒ **决策**：
- `model.selected` 的 `model` = **请求的模型名**（可能是虚拟名）⇒ **语义不变**，载荷不扩展（避免「事件早于事实」）。
- **物理模型的权威观测点**：
  1. **assistant 消息**：`ChatMessage` 增 `std::string model`（additive；空 = 未知）
     ⇒ 落 `chat_session.cpp:884-890` 的 assistant 构造处。
  2. **会话 entry**：`model_change` entry 的 meta 增 `physical_model` / `virtual_model` / `reason` / `state`
     （meta 是自由 JSON ⇒ append-only 文件不破）。
- **附加观测面**（仅当有扩展订阅者）：`model.response` 事件载荷 additive 增 `physical_model` /
  `virtual_model` / `reason` ⇒ **不新增事件主题** ⇒ 不触发 ADR-0068 的事件登记。

**为什么不新增事件主题**（如 `model.resolved`）：新主题 = ADR-0068 附录 A 登记 + 目录（`iextension_registry.h`
的 15 主题）同步 ⇒ 治理面成本远大于收益；`model.response`（通知类）已经是「本轮响应」的自然载体。

## D6. 多模态（#13）：`content_blocks` **additive**，图片走 data/url 两种形态

- `ChatMessage` 增 `std::vector<ContentBlock> content_blocks`（**`content` 字符串保留** ⇒ 既有 provider
  路径逐字不变，零回归）。
- `ContentBlock{ type(text|image), text, image_url, media_type }`。
- cloud adapter：`content_blocks` **非空** ⇒ 发 OpenAI 兼容的
  `content: [{"type":"text",...},{"type":"image_url","image_url":{"url":...}}]`；
  **为空** ⇒ 现有 `content` 字符串路径**逐字不变**。
- ⚠️ **上限策略降级为「校验 + 可读拒绝」**（2000×2000 px / 4.5 MiB）：proposal 原写「自动压缩」，
  但**仓库无图像解码依赖**（引 libpng / stb_image = 新依赖 + 新攻击面 + 体积）⇒ 本期只做
  **尺寸/字节上限校验 + 可读拒绝**；**缩放/重编码留后续独立 change**（**如实记为降级**）。

## D7. 兼容纪律（全局）

| 纪律 | 落地 |
|------|------|
| 只加字段，不改既有字段类型 | `ChatMessage` / `GenerationResult` / `TurnResponse` / `LLMConfig` / `ModelDescriptor` 全部 **additive** |
| 不扩 `ILLMProvider` 虚函数表 | 映射用自由函数；路由用装饰器 |
| contract 层不引实现依赖 | `model_catalog.h` 保持 header-only（PDK 同步只拷这一个头） |
| 未启用时逐字不变 | `thinking_level` 不设 / `content_blocks` 为空 / 无虚拟模型 ⇒ 三条路径的请求体**逐字节相同**（守卫：既有 provider 测试 + 新增「未启用时请求体不变」用例） |

## D8. 落地顺序（5 个 TDD 批次，每批一个可独立验收的增量）

1. **目录层**：thinking level 枚举 + `thinking_levels` + `sampling_by_level` + 虚拟模型条目（contract + 纯函数单测）
2. **请求层**：`thinking_level` + `sampling_override` + provider 映射 + **裁剪 fail-fast**（Recording Provider 断言）
3. **虚拟路由层**：`RoutingProvider` 装饰器 + 目录接线 + `reason`/`state`（`IModelRouter` 真实生效）
4. **物理模型可观测**：`GenerationResult`/`TurnResponse` 字段 + assistant 消息 + `model_change` meta + `model.response` 载荷
5. **多模态**：`content_blocks` + 图片上限 + cloud adapter 请求构造（mock provider 断言）

⚠️ **批次顺序不可换**：3 依赖 1（虚拟模型条目在目录里）、4 依赖 3（物理模型来自路由结果）、
2 依赖 1（裁剪要读目录的 `thinking_levels`）。

## D9. 需要 architect 裁决的点（**实施期若命中 ⇒ 停下**）

- 「虚拟模型 = 目录条目」若与 ADR-0091 §二.4「能力表是唯一触发源」或 ADR-0068 的事件面冲突；
- `model.response` 载荷扩展若被判定为需 ADR-0068 附录 A 登记；
- 任何需要改 ADR-0091 / ADR-0068 **决策条款**（而非 additive 载荷）的情形。
⇒ 本设计**只做 additive 扩展**，不触碰决策条款 ⇒ 预期不触发 architect。
