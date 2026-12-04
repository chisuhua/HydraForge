# 设计 — Phase 4.2：模型元数据与路由

> **范围**：#13 #45 #46 #47 #48 #50（6 条，同一批做：thinking 级别、级别采样、虚拟模型层、物理模型可观测、
> 多模态输入）。**不**改任何已签批 ADR 的决策条款；**不**扩 `ILLMProvider` 虚函数表。
> **本版 = oracle 预审（判定 REJECT：拒绝的是文档现状，架构方向背书）后的修订版**：
> 10 处文档级修正已并入（proposal↔design 落点一致、装配层位置、落点引用与第五跳、路由状态载体、
> spec 内部一致性、空集合语义、映射缺失告警、采样第四档、RoutingContext 与 reason 来源、
> 候选能力同质性、多模态校验机制）。

---

## D1. thinking level 的三处落点 = 目录 / 请求 / 映射，缺一不可

| 层 | 落点 | 内容 |
|----|------|------|
| **数据**（模型支持什么） | `include/agenticdsl/contract/model_catalog.h`（contract，header-only） | `enum class ThinkingLevel { off, low, medium, high }` + `ModelDescriptor::thinking_levels`（支持的级别集合） |
| **意图**（本次要什么） | `src/common/llm/llm_config.h`（`LLMConfig`） | `std::optional<ThinkingLevel> thinking_level`（**不设 = 不改行为**） |
| **机制**（怎么下发） | contract 层 header-only 自由函数 | `thinking_request_fields(provider, level) -> ThinkingFields`（**三态**，见下） |

**为什么用自由函数而不是 `ILLMProvider` 虚函数**：① `ILLMProvider` 有 8 个 provider 实现 + 插件实现
（PDK）⇒ 加虚函数 = 破坏面大且无必要；② 本仓**所有云端 backend 共用同一个 OpenAI 兼容 adapter**
（`llm_provider_factory.cpp:117-133`：openai / anthropic / deepseek / minimax / qwen / moonshot / custom
⇒ 同一个 `cloud_factory`）⇒ **只需一套映射**（`reasoning_effort`）；③ 纯函数可单测、可注入。

**映射的三态（必须区分，缺一就会静默）**：

| 态 | 含义 | 行为 |
|----|------|------|
| `kNotRequested` | 级别 = `off` 或未设置 | **不下发**任何 thinking 字段（既有行为逐字不变） |
| `kSupported` | provider 有该级别的原生映射 | 下发对应字段 |
| `kUnsupported` | provider **已知**不支持思考级别 | **不下发** + **WARN**（不失败：用户可能只是设了级别而该 provider 忽略它） |
| `kUnknownProvider` | provider 名不在映射表内 | **不下发** + **WARN**（点名 provider 名 ⇒ 可操作） |

⚠️ **「显式设了级别却被丢弃」绝不能静默**（oracle 预审第 7 条）：`off` 与「被丢弃」是两件事 ——
前者是用户的意图，后者是能力缺失 ⇒ 后者必须 **WARN**（`LOG_WARN`，含模型 + 级别 + provider）。

---

## D2. 按模型裁剪：**可读失败**（分两种情形），不静默降级

请求的级别 ∉ 该模型的 `thinking_levels` ⇒ **fail-fast**，错误信息**点名模型与级别**，并**区分两种情形**：

| 情形 | 判定 | 错误信息（可操作） |
|------|------|--------------------|
| **已知不支持** | 模型在目录里，且 `thinking_levels` **非空**但不含该级别 | `model "X" supports {off,low}, not "high"（unset thinking_level 或选支持该级别的模型）` |
| **未知** | 模型**未收录**（`source == Default` ⇒ `thinking_levels` 必为空） | `model "X" not in catalog; thinking-level support unknown（补目录条目，或 unset thinking_level）` |

**为什么空集 = 拒绝而不是放行**（oracle 预审第 6 条）：① 目录的既有哲学是「**偏小是安全的失败模式**」
（`model_catalog.h:63-68`：窗口假设过大的失败是 provider 400 丢任务）⇒ 对 thinking 同理：
静默把 `high` 降级成 `low` = **成本与行为都错且用户不可见**；② 向未知模型下发 `reasoning_effort`
⇒ 大概率 provider 400。⇒ **拒绝 + 可操作信息**；爆炸半径可控（`thinking_level` 本身是 opt-in，
不设者零影响）。

**被否的替代：静默降级到最近的支持级别** —— 用户以为开了 high（更贵/更慢）实际是 low。

---

## D3. 按级别采样（#46）：**四档**优先级

**难点**：`LLMConfig::temperature` 默认 `0.7f` ⇒ **无法区分**「用户显式设 0.7」与「默认值 0.7」
⇒ 若直接比较数值，级别覆盖会与用户显式值**语义打架**。

⇒ **不改既有字段类型**（`float` → `optional<float>` 是破坏性变更，影响 92 个 TU）⇒
**新增** `std::optional<SamplingOverride> sampling_override`（`SamplingOverride{temperature?, top_p?, max_tokens?}`）
承载「请求覆盖」。

| 优先级 | 来源 | 落点 |
|-------|------|------|
| 1（最高） | 请求覆盖（显式） | `LLMConfig::sampling_override` |
| 2 | 级别覆盖 | `ModelDescriptor::sampling_by_level[level]` |
| 3 | **legacy 字段逐字** | `LLMConfig::temperature` / `top_p` / `max_tokens`（今天就是逐字下发，`cloud_adapter.cpp:395`） |
| 4（最低） | 模型默认 | `ModelDescriptor` 既有字段（`max_output` 等） |

**「设级别即委托采样」的显式语义**（写进文档与 spec）：设了 `thinking_level` ⇒ 该级别的采样 profile
**优先于** legacy 字段；**要保留自己的温度**就用 `sampling_override` 显式给出。
⚠️ 若 legacy 值 **≠ 默认值**（`temperature != 0.7f` 等，判定为「用户可能显式设过」）且级别覆盖生效
⇒ **WARN**（提示「你的 temperature 已被级别 profile 覆盖；要保留请用 sampling_override」）
⇒ **压过是显式 opt-in 的语义**，但必须**可见**。

---

## D4. 虚拟模型层（#47）：新装饰器 `RoutingProvider`，**装配在 engine 层、整链最外**

**现状**：`IModelRouter::route(ctx, candidates) -> model_id` 是**纯选择**（`model_router.h:76-77`）；
唯一注入点 `OrchestrationILLMProvider` **丢弃结果**且**不在生产路径**上。

⇒ **新装饰器** `RoutingProvider : public ILLMProvider`（同 `CostTrackingDecorator` 的既有模式）：

```
// ⚠️ 所有权：必须持有 **std::unique_ptr<ILLMProvider>**（与 `CostTrackingDecorator`
//    `cost_tracking_decorator.h:41` 同款）⇒ **禁止** `ILLMProvider&` 引用成员
//    （引用成员 + 临时 unique_ptr ⇒ inner 悬垂）。
RoutingProvider(std::unique_ptr<ILLMProvider> inner, IModelRouter* router,
                VirtualModelCatalog catalog, std::function<RoutingContext()> ctx_factory)
  generate(req):
    1. req.params.model 命中虚拟模型？
         否 ⇒ 直接透传（physical_model = req.params.model, reason = "direct"）
         是 ⇒ physical = route(ctx_factory(), 候选物理模型) ⇒ 复制 req，把 params.model 改成 physical
                ⇒ reason = "user"（显式指定虚拟模型）
    2. 调 inner.generate(改写后的 req)
    3. 把 physical_model + routing{virtual_model, physical_model, reason, state} 填进 GenerationResult
```

### D4.1 装配位置（oracle 预审第 2 条：**必须在 wrap_chain 之外、整条链最外**）

**engine 有【两个】装配点**（oracle 复审 N2 —— 只改一个会**主路径零生效**）：

| 装配点 | 代码 | 谁走它 |
|--------|------|--------|
| **A. 构造函数（默认 mock provider）** | `src/core/engine.cpp:106`：`owned_provider_ = decorate_provider(std::move(base_provider));` | `from_markdown` 系列 + 默认引擎（**生产面**） |
| **B. `set_llm_provider()`（注入真实 provider）** | `src/core/engine.h:137-139`：`owned_provider_ = decorate_provider(std::move(provider));` | **demo / 生产主路径**（`examples/pdk_chat_demo/main.cpp:522` 实证） |

⚠️ **只改 A ⇒ B 注入的真实 provider 完全不被包装 ⇒ 路由对 chat 主路径零生效**；
只改 B ⇒ 默认引擎（ctor 路径）无路由。

⇒ **收敛点 = `decorate_provider` 内部末尾**（`engine.cpp:298-301`：`if (factories.empty()) return base;
return wrap_chain(...)`）—— 在那里把链**再包一层** RoutingProvider ⇒ **两个装配点自动覆盖**：

```cpp
// src/core/engine.cpp:decorate_provider 末尾（改后）
auto chain = factories.empty() ? std::move(base)
                               : ILLMProviderDecorator::wrap_chain(std::move(base),
                                                                    std::move(factories));
// RoutingProvider 在**整链最外** ⇒ CostTracking 等内层看到的是**物理模型名**。
// ⚠️ router_ / catalog_ / ctx_factory_ 未注入时 ⇒ **不包装**（pass-through）⇒ 行为逐字不变。
return model_router_ ? std::make_unique<RoutingProvider>(
                           std::move(chain), model_router_, model_catalog_, ctx_factory_)
                     : std::move(chain);
```

**engine 侧注入接口（additive）**：router / catalog / ctx_factory 经 `set_model_router(...)` 一类的
**setter** 进入（构造参数会牵动既有 ctor 签名 ⇒ 破坏面大）；`get_llm_provider()` 的**签名与返回语义
不变**（`engine.h:134`）。

**为什么必须是这个位置（三条理由，都有实测证据）**：

| 理由 | 证据 | 后果（若放错） |
|------|------|----------------|
| **CostTracking 记账要看物理名** | `cost_tracking_decorator.cpp:42` 用 `req.params.model` 记账；`budget_controller.cpp:16-33` 的 `cost_per_token_for` 是**子串匹配**且未知模型默认 `0.000001/token` | 放在 CostTracking **内侧** ⇒ 虚拟名按默认价记账（**不报错、钱算错**） |
| **不占 `wrap_chain` 的 4 个槽** | `illmprovider_decorator.cpp:75-79` 硬限 decorators ≤ 4；现有 Tracing+CostTracking+Compliance+RateLimit 全开时**已占满 4 槽**（`engine.cpp:261-294`） | 作为第 5 个进 `wrap_chain` ⇒ 全 opt-in 配置下**抛 `DecoratorChainTooDeep`** |
| **同时覆盖 chat 与 DSL 两条路径** | chat：`main.cpp:748-749` `session.set_provider(TurnProviderAdapter(*engine->get_llm_provider()))`；DSL：`pdk_entry.cpp:278,314-325` 走 `tls_parent_provider`（= engine 装饰链） | 放在 session 级注入（demo main.cpp）⇒ **DSL 路径无路由** ⇒ D4「所有路径自动获得路由」的声称不成立 |

**被否的三个替代**（oracle 预审亦独立排除）：① harness 内解析（违反 ADR-0090 的通用循环定位 +
DSL 路径旁路）；② `LLMProviderFactory` 构造期改写（路由是**逐请求**决策，工厂是**构造期**）；
③ `TurnProviderAdapter` 内解析（只覆盖 chat 路径 + 让 92 行的薄桥长政策）。

### D4.2 候选与 id 规则

- **候选集来自虚拟模型条目自带列表**（`VirtualModelDescriptor::candidates`）⇒ 目录**自带**候选，
  但**可服务性**必须问下游：条目里的候选**未必**由当前 provider 服务（cloud adapter 只上报
  `config_.model` 一个模型）⇒ **请求期**按下游 `available_models()` 过滤出「可服务候选」
  （下游宣告的 id ∪ 同 provider 家族的候选；下游家族在目录里不存在 ⇒ 只认已宣告 id），
  可服务候选为空 ⇒ **可读失败**（spec「无可用候选 ⇒ 可读失败」的真实落点）。
  ⚠️ 2026-12-04 修订（critic 第 1 轮 B2）：原文写「不依赖 `available_models()`」与实现矛盾 ——
  `ModelInfo.name` **就是**模型 id，且**必须**用它来判断「下游能不能服务这个候选」。
  ⚠️ 例外（critic 第 2 轮 NIT 1）：下游 `available_models()` **为空** ⇒ 能力未知 ⇒ **不过滤**
  （不误杀）；仓内全部 `ILLMProvider` 实现都返回非空 ⇒ 该例外只对自定义/测试 provider 可达。
- **能力同质性校验**（oracle 预审第 10 条）：同一虚拟模型的 candidates 若 **ToolUse 能力异质**
  ⇒ **拒绝该虚拟条目**并点名（**装配期**校验 + **请求期**第二道防线；能力未知时不误杀）。
  ⚠️ 装配期语义 = **整份目录 fail-fast**（**不部分装配**，critic 第 2 轮 SHOULD_FIX #3）。
  ⚠️ 理由：native_mode 是**装配期**由 `available_models()` 一次性判定
  （`main.cpp:755-756` + `llm_types.h:166-173`「任一模型宣告 ToolUse ⇒ true」），而路由使物理模型
  **逐轮可变** ⇒ 异质候选会把**协议用错**（对某些物理模型用 native、对另一些用 free_text）。
  ⇒ **不违反** ADR-0091 §二.4 条款，但与其「能力表是唯一触发源」精神相邻 ⇒ 登记进 D9 观察清单。
- **id 命名空间冲突**：虚拟 id 与物理 id 同名 ⇒ **加载期查重报错**（不静默覆盖）⇒
  查重范围 = 内置物理表 **∪** provider 运行时宣告的物理 id（装配期）。
  ⚠️ 2026-12-04 修订：原文写「虚拟目录优先」——与 spec「MUST NOT 静默以任一方覆盖另一方」冲突，
  已改为**直接报错**。

### D4.3 `RoutingContext` 与 `reason` 的来源（oracle 预审第 9 条）

- `RoutingContext` 需要 `task_type / session_id / budget_remaining / required_tags`
  （`model_router.h:32-40`），而 `GenerationRequest`（`llm_types.h:84-95`）**一个都不携带**
  ⇒ **ctx 由装配层注入**：`std::function<RoutingContext()> ctx_factory`。
  ⚠️ **engine 装配时 `session_id` 不可得**（session 是 **ChatSession 层**概念，而 engine 先于 session
  存在）⇒ **本期留空**（与「ctx 字段可空」自洽）；后续由 ChatSession 层 setter **后绑**
  （登记为后续项，**本期不做** —— 引入二次绑定生命周期问题）。
  ⚠️ **本期 ctx 字段可空** ⇒ 策略退化为「纯候选排序」（仍是确定性行为，只是上下文维度缺失）。
- `reason ∈ {user, continuation, retry, direct}`：`continuation` / `retry` 是 **turn 循环概念**
  （第几轮 / 是否重试），**provider 层装饰器无法区分** ⇒ 本期**只实现 `user` / `direct`**；
  其余需 harness 经 additive 提示字段（如 `LLMConfig::routing_hint`）传入 ⇒ **登记为后续项**。
  ⚠️ **不许**在装饰器里靠调用计数/时间猜（不可靠 + 不可测）。

---

## D5. 物理模型可观测（#48/#50）：**五跳**，权威载体 = 消息 + 每轮 usage entry

**跨层问题**：路由发生在 provider 层（装饰器内），而 `model.selected` 扩展事件在 **provider 调用之前**
发射（`agent_harness.cpp:485-487`）⇒ **那一刻物理模型还不可知**。

### D5.1 五跳链路与每一跳的落点（oracle 预审第 3 条：原设计漏了第五跳 + 引错落点）

| 跳 | 载体 | 落点 |
|----|------|------|
| 1 | `GenerationResult` | 增 `RoutingOutcome routing`（**一个子结构体**，含 `physical_model` / `virtual_model` / `reason` / `state`） |
| 2 | `TurnResponse` | 增**同一个** `RoutingOutcome routing` ⇒ adapter 里**一行** `out.routing = r.routing;` |
| 3 | `ChatMessage` | 增 `std::string model`（additive；空 = 未知） |
| 4 | **harness 主路径** | `agent_harness.cpp:589-591`：`ChatMessage assistant_msg{"assistant", resp.text};` ⇒ 追加 `assistant_msg.model = resp.routing.physical_model;` |
| 5 | **折叠进会话 json** | `chat_session.cpp:817-827`：折叠模式把 `am` 折成 json ⇒ 追加 `{"model", am.model}`（非空才写） |

⚠️ **把 `physical_model + routing{}` 收进一个子结构体** ⇒ adapter 只需一行整体拷贝 ⇒
**部分字段漏拷在结构上不可能**（这是对 oracle「漏拷 ⇒ 静默为空」风险的根治手段，而非靠测试兜）。

⚠️ **legacy `loop/run` 路径**（`chat_session.cpp:884-890`）：该路径的结果里**没有** `TurnResponse`
⇒ **本期不写 model 字段** ⇒ **登记为遗留项**（不是遗漏，是路径本身不携带该信息）。

### D5.2 权威载体：assistant 消息 + **每轮 usage entry**（不是 `model_change`）

oracle 预审第 4 条指出的关键错误：`model_change` entry 由 `set_model()` 在**切换时**写入
（`chat_session.cpp:1922-1931` → `session_manager.cpp:733-739`）⇒ 彼时**物理模型不可知**
（路由发生在**下一次** generate）⇒ **路由状态不能挂在切换事件上**。

⇒ **改为挂在每轮的 `usage` entry**（`chat_session.cpp:981-986` 已有形状 `{kind, provider, model, usage}`）
⇒ additive 增 `physical_model` / `routing` 即可 ⇒ **每轮**都有路由结果 ⇒
「路由 state 随分支保存」由分支上**最后一条 usage entry** 天然满足（#50）。
`model_change` **保持「切换事件」语义不动**（不塞路由信息）。

### D5.3 事件语义：`model.selected`（请求名）vs `model.response`（实际派发）

- `model.selected` = **请求的选择**（可能是虚拟名）⇒ **语义不变**，载荷不扩展
  （避免「事件早于事实」）。
- `model.response`（provider 调用**之后**发射，`agent_harness.cpp:~497`）载荷 **additive** 增
  `physical_model` / `virtual_model` / `reason` ⇒ **不新增事件主题** ⇒ 不触发 ADR-0068 附录 A 登记
  （实测 ADR-0068 全文无 `model.*` 命中；这两个主题在扩展面 contract 目录
  `iextension_registry.h:131-134`，属扩展事件面而非 bus 事件面）。
- **目录描述串同步**：`iextension_registry.h` 里 `model.selected` 的描述补「**请求模型**；实际派发见
  `model.response.physical_model`」⇒ additive 字符串（无登记门），但**要同步其测试断言**。

### D5.4 「direct 也记录」与「未装配 ⇒ 无字段」的口径

**裁决**（oracle 预审第 5 条指出的 spec 内部冲突）：选「**direct 调用也记录**
`physical_model = 请求模型`」⇒ 可观测性更强、实现更简；「逐字等价」场景改述为
「**RoutingProvider 未装配** ⇒ 消息**无** model 字段」。

---

## D6. 多模态（#13）：`content_blocks` additive + **只做字节上限**（尺寸交 provider）

- `ChatMessage` 增 `std::vector<ContentBlock> content_blocks`（**`content` 字符串保留** ⇒ 既有 provider
  路径逐字不变，零回归）。
- `ContentBlock{ type(text|image), text, image_url, media_type }`。
- cloud adapter：`content_blocks` **非空** ⇒ 发 OpenAI 兼容的
  `content: [{"type":"text",...},{"type":"image_url","image_url":{"url":...}}]`；
  **为空** ⇒ 现有 `content` 字符串路径**逐字不变**。
- ⚠️ **上限校验只做字节**（oracle 预审第 11 条 —— 「2000×2000 px」在本地**不可校验**）：
  - **只做字节上限** 4.5 MiB（**人为保守值**：参照主流 provider 的单图 5 MB 量级取整），
    定义为**解码后的原始字节**；`data:` URL 形态按 base64 **×3/4** 折算
    （`(len*3)/4` 向下取整、容忍 `=` 填充；否则 4.5 MiB 的原始数据会以 6 MiB 的 base64 形态通过）；
  - **像素尺寸**不做本地校验（仓库**无图像解码依赖** ⇒ 手写 PNG IHDR / JPEG SOF 解析器本身即新攻击面）
    ⇒ **交 provider 400 透传**，错误信息里给出上限值与「请先本地缩放」；
  - **`http(s)` URL 形态显式豁免本地校验**（本地根本没有字节可数）⇒ 只校验形态合法；
  - **自动缩放 / 重编码** ⇒ **独立后续 change**（引 libpng / stb = 新依赖 + 新攻击面 + 体积）。
  ⇒ 相对提案原写法（「超出上限自动压缩」）是**降级**，**如实记为降级**。

---

## D7. 兼容纪律（全局）

| 纪律 | 落地 |
|------|------|
| 只加字段，不改既有字段类型 | `ChatMessage` / `GenerationResult` / `TurnResponse` / `LLMConfig` / `ModelDescriptor` 全部 **additive** |
| 不扩 `ILLMProvider` 虚函数表 | 映射用自由函数；路由用装饰器 |
| contract 层不引实现依赖 | `model_catalog.h` 保持 header-only（PDK 同步只拷这一个头）；⚠️ 若引入 `nlohmann/json` 依赖 ⇒ 确认 `scripts/sync-pdk.sh` 的 **drift-guard 覆盖新头**（先例：`llm_protocol.h:13`） |
| 未启用时逐字不变 | `thinking_level` 不设 / `content_blocks` 为空 / `RoutingProvider` 未装配 ⇒ 三条路径的请求体**逐字节相同**（守卫：既有 provider 测试 + 新增「未启用时请求体不变」用例） |
| 观测字段不许半截 | 路由字段收进**一个子结构体** ⇒ adapter 单行整体拷贝（D5.1） |

---

## D8. 落地顺序（TDD 5 批次 + 收口；顺序不可换）

1. **目录层**：thinking 枚举 + `thinking_levels` + `sampling_by_level` + 虚拟模型条目 + 映射三态函数
   + 候选能力同质性校验 + id 冲突规则（contract + 纯函数单测）
2. **请求层**：`thinking_level` + `sampling_override` + provider 映射 + **裁剪 fail-fast（两种错误信息）**
   + 采样四档 + legacy 覆盖 WARN（Recording Provider 断言）
3. **虚拟路由层**：`RoutingProvider` 装饰器 + **engine 层装配（`engine.cpp:106`）** + `reason`（user/direct）
   + ctx 工厂 + 候选同质性拒绝
4. **物理模型可观测**：`GenerationResult`/`TurnResponse` 的 `RoutingOutcome` 子结构体 + 五跳落点
   （`agent_harness.cpp:589` / `chat_session.cpp:817-827`）+ **每轮 usage entry** 承载 +
   `model.response` 载荷 additive + 扩展目录描述串同步
5. **多模态**：`content_blocks` + **字节上限**（含 data-url 折算 + URL 豁免）+ cloud adapter 请求构造

⚠️ **批次顺序不可换**：3 依赖 1（虚拟模型条目在目录里）+ 4 依赖 3（物理模型来自路由结果）、
2 依赖 1（裁剪要读目录的 `thinking_levels`）、**4 的装配依赖 3 的装饰器**。

---

## D9. 需要 architect 裁决的点（**实施期若命中 ⇒ 停下**）

- 「虚拟模型 = 目录条目」若与 ADR-0091 §二.4「能力表是唯一触发源」冲突；
- **虚拟候选 ToolUse 能力异质**（ADR-0091 §二.4 邻接：本设计以「拒绝该虚拟条目」处置，但若作者认为
  应改为「按物理模型逐轮判定协议」⇒ 需 architect）；
- **物理模型若需进 `llm.request` / `llm.response` 的 bus 事件** ⇒ 触发 ADR-0068 附录 A 登记；
- `model.response` 载荷扩展若被判定为需 ADR-0068 附录 A 登记；
- 任何需要改 ADR-0091 / ADR-0068 **决策条款**（而非 additive 载荷）的情形。

⇒ 本设计**只做 additive 扩展**，不触碰决策条款 ⇒ 预期不触发 architect。
