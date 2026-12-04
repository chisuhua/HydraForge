# 任务 — Phase 4.2：模型元数据与路由

> **TDD 5 步**：每批次 = ① 写失败用例（RED）② 最小实现（GREEN）③ 回归（既有测试不红）④ 守卫补齐 ⑤ commit。
> **批次顺序不可换**（design D8）：3 依赖 1、4 依赖 3、2 依赖 1、**4 的装配依赖 3 的装饰器**。
> **本版 = oracle 预审（REJECT）→ 复审（APPROVE）后的修订版**。
>
> ## 🔒 实施期硬约束（oracle 复审给出，**逐字执行**，每条都要有守卫断言）
>
> **HC-1 装配双点覆盖**：`RoutingProvider` 包装必须同时生效于 `engine.cpp:106`（构造函数）与
> `engine.h:137-139`（`set_llm_provider`）**两条路径** ⇒ 收敛进 `decorate_provider` 内部末尾
> （`engine.cpp:298-301`）使两点自动覆盖。守卫 **必须经 `set_llm_provider` 路径**构造 engine 后断言
> 「虚拟模型 ⇒ 下游收到物理模型名」，且在全 opt-in（Tracing+CostTracking+Compliance+RateLimit）下
> 装配**不抛 `DecoratorChainTooDeep`**；另加一例「ctor 默认 mock 路径同样被包装」。
>
> **HC-2 engine 注入接口 additive + 所有权唯一形态**：`router / catalog / ctx_factory` 经 engine 的
> **additive 注入点**（setter）进入；`RoutingProvider` 必须持有 **`std::unique_ptr<ILLMProvider>`**
> （与 `CostTrackingDecorator` 模式对齐，`cost_tracking_decorator.h:41`），**禁止** `ILLMProvider&`
> 引用成员；`get_llm_provider()` 签名与返回语义**不变**。
>
> **HC-3 内置虚拟条目 id ≠ 物理 id**：虚拟 id 另起命名（如 `auto-mock` / `auto-chat`），
> `deepseek-chat` / `gpt-4o-mini` 只作 `candidates`；加载期查重守卫**必须对内置表自身跑一遍**
> （内置表先过查重 ⇒ 证明表合法），断言内置表加载**零错误**。
>
> **HC-4 五跳缺一不可 + 哨兵守卫路径**：`GenerationResult.routing` / `TurnResponse.routing`
> （**同一** `RoutingOutcome` 类型，adapter 单行整体拷贝）/ `ChatMessage.model` /
> `agent_harness.cpp:589-591` / `chat_session.cpp:817-827`；哨兵测试必须过**真实
> `TurnProviderAdapter`**（**禁止 mock `ITurnProvider`**）且 `GenerationResult` **全字段非默认**；
> usage entry 断言落在 `chat_session.cpp:981-986` 的 additive 字段上；legacy 路径
> （`chat_session.cpp:884-890`）断言**无** model 字段（遗留口径防漂移）。
>
> **HC-5 告警三要素 + 未启用逐字节**：「legacy ≠ 默认且级别覆盖生效」与「`kUnsupported` /
> `kUnknownProvider` ⇒ 不下发」的 WARN 必须经**可捕获出口**（注入 warn 回调，参照
> `model_catalog.h:81` 的 `ModelCatalogWarn` 先例），断言文本含**模型 + 级别 + provider** 三要素；
> 「不设 `thinking_level` / 无 `content_blocks` / **未装配** `RoutingProvider` ⇒ 请求体逐字节不变」
> 的守卫在每个 Phase 回归中必跑。

## Phase 1：目录层（contract，header-only）

- [x] T1.1 `ThinkingLevel{off,low,medium,high}` 枚举 + `ThinkingLevelName()`（可读名）
- [x] T1.2 `ModelDescriptor` 增 `thinking_levels`（支持的级别集合；**未收录模型为空集**）
- [x] T1.3 `ModelDescriptor` 增 `sampling_by_level`（级别 → 采样覆盖）
- [x] T1.4 `VirtualModelDescriptor{id, strategy, candidates, default_thinking_level}` +
      `VirtualModelCatalog`（纯查表）+ 内置静态表（**三条虚拟模型，id 另起**：`auto-mock` /
      `auto-chat` / `auto-fast`；⚠️ **`deepseek-chat` / `gpt-4o-mini` 只作 `candidates`** ——
      它们同时是**物理 id** ⇒ 若虚拟 id 撞名会被 HC-3 的加载期查重**拒掉自己的内置表** ⇒ HC-3）
- [x] T1.5 **映射三态**：`thinking_request_fields(provider, level) -> ThinkingFields`
      （`kNotRequested` / `kSupported` / `kUnsupported` / `kUnknownProvider`；后两态**必须可区分**）
- [x] T1.6 **候选能力同质性校验**：同一虚拟模型的 candidates 若工具调用能力不一致 ⇒ 拒绝该条目并点名
- [x] T1.7 **id 冲突规则**：虚拟 id 与物理 id 同名 ⇒ 加载期**报错**（不静默覆盖）；
      ⚠️ **HC-3**：查重守卫必须**对内置表自身跑一遍** ⇒ 断言内置表加载**零错误**
- [x] T1.8 守卫：`tests/test_model_catalog.cpp` 增用例（级别集合 / 采样表 / 虚拟模型查表 /
      映射三态 / 同质性拒绝 / id 冲突报错）⇒ **既有 13 例不回归**
- [x] T1.9 ⚠️ 若 `model_catalog.h` 引入 `nlohmann/json` 依赖 ⇒ 确认 `scripts/sync-pdk.sh`
      的 **drift-guard 覆盖新头**（先例 `llm_protocol.h:13`）
> **Phase 1 落地（2026-12-04）**：`model_catalog.h` 追加 `ThinkingLevel` / `SamplingOverride` /
> `ModelDescriptor::{thinking_levels,sampling_by_level}` / `thinking_request_fields`（四态）/
> `VirtualModelDescriptor` + `VirtualModelCatalog` + 内置 `auto-mock`/`auto-chat`/`auto-fast` /
> `validate_virtual_models`（id 冲突 / 空候选 / 候选工具能力异质）。
> 守卫：`test_model_catalog` **13 → 22 例 / 123 断言**；**3 次负向探针全红**
> （摘掉 id 冲突检查 / 摘掉同质性检查 / 把 `kUnsupported` 与 `kUnknownProvider` 合并）。
> 内置表**只**给可核验的推理模型（`o3-mini`）声明 4 档；其余留空 = 未声明（**不编造厂商能力**），
> `sampling_by_level` 内置表一律不预置（厂商默认值未知）。
> T1.9：`model_catalog.h` 早已在 `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS` 内，且未引入 `nlohmann/json`。

## Phase 2：请求层（thinking level + 采样 + 裁剪）

- [x] T2.1 `LLMConfig` 增 `std::optional<ThinkingLevel> thinking_level` +
      `std::optional<SamplingOverride> sampling_override`（**additive**）
- [x] T2.2 provider 侧：按 `thinking_request_fields` 三态下发；`kUnsupported` / `kUnknownProvider`
      ⇒ **不下发 + WARN**（点名模型 + 级别 + provider）
- [x] T2.3 **裁剪 fail-fast（两种错误信息）**：
      ① 目录内且支持集合非空但不含该级别 ⇒ 点名支持集合；
      ② **未收录模型（集合为空）** ⇒ 点名「未收录、级别支持未知」+ 可操作建议
- [x] T2.4 采样**四档**：`sampling_override ?? level_override ?? legacy 字段逐字 ?? 模型默认`
      ⚠️ **第 4 档当前不改变行为**：目录**未预置** per-model 默认采样（不编造厂商默认值；
      目录里的 `max_output` 是**输出上限**、不是默认值）⇒ 该档等价 legacy 字段的默认值。
      **未启用 thinking 且未给覆盖 ⇒ 保持 legacy 逐字**（spec Req 3 已同步修订，见遗留③）。
- [x] T2.5 legacy 字段 **≠ 默认值**且级别覆盖生效 ⇒ **WARN**（说明已被覆盖 + 如何保留）
- [x] T2.6 守卫：`tests/test_model_thinking_level.cpp`（新增）——
      ① 设 high ⇒ 请求体含 `reasoning_effort`（Recording Provider 断言）
      ② 不设 ⇒ 请求体**逐字节不变**（零回归守卫）
      ③ 已知不支持 ⇒ 可读失败且**点名支持集合**
      ④ 未收录模型 + 设级别 ⇒ 可读失败且**点名「未收录」**
      ⑤ provider 不支持（`kUnsupported`）**或未收录在映射表**（`kUnknownProvider`）⇒ 不下发
         + **有告警**（**可捕获出口** ⇒ 注入 warn 回调，参照 `model_catalog.h:81` 的 `ModelCatalogWarn`
         先例；断言文本含**模型 + 级别 + provider** 三要素）⇒ **HC-5**
      ⑥ 级别覆盖生效 + 请求覆盖优先 + legacy 覆盖时**有告警**
      ⇒ **既有 8 个 provider 测试不回归**
> **Phase 2 落地（2026-12-04）**：新增 `src/common/llm/request_options.h`（纯函数，单点定义
> 三态映射 + 裁剪 + 四档采样）；`LLMConfig` additive 增 `thinking_level` / `sampling_override`；
> `CloudLLMAdapter` 在 `generate` / `generate_stream` **前置解析**（失败 ⇒ `InvalidRequest` /
> 带 `error()` 的空流），请求体由 `apply_request_options` 统一写入。
> **provider 取 `config_.provider`**（`req.params.provider` 默认 `"openai"` ⇒ 会把 deepseek 误判成
> openai 而下发对方不认识的字段）。
> 守卫：`test_model_thinking_level`（新增）**7 例 / 51 断言**；**3 次负向探针全红**
> （摘裁剪检查 / 采样优先级反向 / `top_p` 恒下发破坏逐字节不变）。
> 覆盖的既有行为：**未启用 ⇒ 请求体逐字节不变**（含 `top_p==1.0` 时不写该键这一 legacy 形态）。

## Phase 3：虚拟模型路由（#47）

- [x] T3.1 `RoutingProvider` 装饰器（`src/common/llm/routing_provider.{h,cpp}`）：
      命中虚拟模型 ⇒ `IModelRouter::route()` ⇒ 改写 `req.params.model`（**不改原 request**）
- [x] T3.2 `reason`：本期只 `user` / `direct`（**不许靠调用计数猜** continuation/retry ⇒ 登记后续项）
- [x] T3.3 `RoutingContext` 来源：装配层注入 `std::function<RoutingContext()>` 工厂
      （本期字段可空 ⇒ 策略退化为纯候选排序）
- [x] T3.4 **装配：收敛进 `decorate_provider` 末尾**（`src/core/engine.cpp:298-301`）
      ⇒ `decorate_provider` 返回前再包一层 `RoutingProvider` ⇒
      **两个装配点自动覆盖**（`engine.cpp:106` 构造函数 **和** `engine.h:137-139`
      `set_llm_provider` —— demo 主路径走后者！）⇒ **HC-1**
      ⇒ ① 在 `wrap_chain` **之外最外**（不占 4 槽）② CostTracking 看到**物理名**（记账正确）
      ③ **chat + DSL 两条路径都覆盖**（DSL 走 `tls_parent_provider`）
      ⚠️ **HC-2**：`RoutingProvider` 持 **`unique_ptr<ILLMProvider>`**（禁引用成员）；
      engine 侧注入走 **additive setter**（`set_model_router(...)` 一类）；
      `get_llm_provider()` 签名与语义**不变**
- [x] T3.4b engine 注入 setter（additive）+ 未注入时**不包装**（pass-through ⇒ 行为逐字不变）
- [ ] T3.5 `state` 随会话保存 ⇒ **落地在 Phase 4 的 T4.3**（每轮 usage entry 承载；`model_change` 不动）
      —— **本批次不独立验收**（路由结果在 provider 返回后才存在）
      ⚠️ **批次 3 已把 `state` 填成「当期生效的路由策略名」**（`router_->name()`）⇒ 与 `reason`
      （谁触发路由）正交；Phase 4 落 usage entry 时沿用该口径
- [x] T3.6 守卫：`tests/test_model_virtual_routing.cpp`（新增）——
      ① 虚拟模型 ⇒ **实际用物理模型派发**（断言下游收到的 model）
      ② 非虚拟模型 ⇒ 直接透传（`reason=direct`）
      ③ 无候选 ⇒ 可读失败（**不静默回退**）
      ④ 候选能力不一致 ⇒ 该虚拟条目被拒（装配期）
      ⑤ 虚拟/物理 id 冲突 ⇒ 装配期报错
      ⑥ **装饰链位置守卫**：全 opt-in 装饰（Tracing+CostTracking+Compliance+RateLimit）时
         RoutingProvider 仍能装配（**不撞 `DecoratorChainTooDeep`**）
      ⑦ **HC-1 双点覆盖**：**经 `set_llm_provider` 路径**构造 engine ⇒ 虚拟模型 ⇒ 下游收到物理名；
         另加一例「**ctor 默认 mock 路径**同样被包装」
      ⑧ **HC-3 内置表查重**：内置虚拟表加载**零错误**（虚拟 id ≠ 物理 id）
      ⇒ `IModelRouter` 既有 4 策略测试不回归

> **批次 3 落地（2026-12-04，critic 第 1 轮修订后）**：`RoutingProvider`
> （`src/common/llm/routing_provider.{h,cpp}`）+ `make_routing_wrapper()`（装配期校验接缝）+
> `ProviderWrapper`（`src/common/llm/provider_wrapper.h`，**两段式**）+ `DSLEngine::set_provider_wrapper()`。
> 守卫：`test_model_virtual_routing` **18 例 / 84 断言**；`test_model_catalog` **23 例 / 126 断言**。
> **负向探针 9 次全红**（表外模型检查 / wrapper 塞进 `wrap_chain` 撞 4 槽 / 晚到注入路径 /
> 装配期校验 / `state` 不填 / 虚拟条目不进 `available_models` / 不可服务候选过滤 /
> 装配失败后 provider 仍在 / 候选同质性请求期判定）。
>
> **critic 第 1 轮（REJECT，3 BLOCKER）逐条闭合**：
> - **B1（spec 自相矛盾）**：采样第 4 档「模型默认」与「未设置级别 ⇒ 逐字节等价」不可同时成立
>   ⇒ **spec Req 3 已修订**（第 4 档限定为「目录预置后才生效」+「未启用路径保持 legacy 逐字」）
>   + T2.4 措辞与遗留③ 同步订正。
> - **B2（跨 provider 候选被派发 / 「无可用候选」无落点）**：新增**请求期「可服务候选」过滤**
>   （下游 `available_models()` 宣告的 id ∪ 同 provider 家族的候选；家族未知 ⇒ 只认已宣告 id），
>   **不可服务的候选绝不进入选择集** ⇒ 不会把 `gpt-4o-mini` 发到 deepseek 端点；
>   可服务候选为空 ⇒ **可读失败**（spec「无可用候选 ⇒ 可读失败」的真实落点）+ 下游零调用；
>   另补：`per_token_cost` 按目录 USD 价填充（CNY 留 0 = 未知）、请求期**候选同质性**判定
>   （第二道防线）；design D4.2 的「候选不依赖 `available_models()`」理由**已改写**。
> - **B3（装配失败 ⇒ engine 丢 provider / 校验可被调用顺序绕过）**：wrapper 改为**两段式**
>   （`validate` 非拥有探针 → `wrap` 转移所有权）⇒ 失败时 **engine 的链原封不动**
>   （不再出现「catch 后空指针解引用」）；`provider_wrapper_applied_` 改为**如实**设置；
>   守卫新增「装配失败后 `get_llm_provider()` 仍非空且旧链可用」。
> - **S1/S2/S3/S4/S5 + N1/N2/N3**：见「遗留」段与各处注释（PDK 依赖口径**订正为真实漂移**）。
>
> **本批相对 design 的偏离**：
> 1. **engine 侧 setter 名为 `set_provider_wrapper(ProviderWrapper)`**（design 写 `set_model_router(...)`
>    「一类 setter」）⇒ **engine.h 零 PDK 依赖**；代价：PDK 依赖**挪到了 routing_provider.h**
>    （**漂移未消除**，见遗留）。
> 2. **`VirtualModelDescriptor::strategy` 字段删除**（design/spec 均未要求）⇒ 该字段无任何生产代码读取，
>    且「目录声明的策略」可能与实际注入的 router 矛盾 ⇒ **静默违背用户声明**的风险。删除后
>    「当期生效的策略」改由 `RoutingOutcome.state = router_->name()` 承载。
> 3. **装配期校验改为两段式 + 增加请求期「可服务候选」过滤**（spec 的两条 MUST 需要 provider 侧事实）。

## Phase 4：物理模型可观测（#48 / #50）

- [x] T4.1 **一个子结构体** `RoutingOutcome{physical_model, virtual_model, reason, state}`：
      `GenerationResult` 与 `TurnResponse` 各增**同一个**类型 ⇒ adapter **单行** `out.routing = r.routing;`
      ⇒ 部分字段漏拷**结构上不可能**
- [x] T4.2 **五跳落点**：
      ① `GenerationResult.routing`（装饰器填）
      ② `TurnResponse.routing`（adapter 拷）
      ③ `ChatMessage.model`（新增字段）
      ④ harness 主路径：`agent_harness.cpp:589-591` ⇒ `assistant_msg.model = resp.routing.physical_model;`
      ⑤ 折叠进会话 json：`chat_session.cpp:817-827` ⇒ 非空才写 `{"model", am.model}`
- [x] T4.3 **每轮 usage entry 承载路由状态**：`chat_session.cpp:981-986` 的 `{kind,provider,model,usage}`
      ⇒ additive 增 `physical_model` / `routing`；⚠️ **`model_change` 保持「切换事件」语义不动**
      （切换时物理模型尚不可知）
- [x] T4.4 `model.response` 扩展事件载荷 additive 增 `physical_model` / `virtual_model` / `reason`
      ⇒ **不新增事件主题**（不触发 ADR-0068 登记）
- [x] T4.5 扩展目录描述串同步：`include/agenticdsl/contract/iextension_registry.h` 的 `model.selected`
      描述补「**请求模型**；实际派发见 `model.response.physical_model`」⇒ 同步其测试断言
- [x] T4.6 守卫：`tests/test_model_physical_observability.cpp`（新增）——
      ① assistant 消息含物理模型 ② **每轮 usage entry** 含物理模型 + reason
      ③ `model.response` 载荷含物理模型 ④ **未装配路由** ⇒ 消息无 model 字段（逐字等价）
      ⑤ **哨兵值拷贝完整性（HC-4）**：构造**所有字段非默认**的 `GenerationResult` ⇒ 过**真实
      `TurnProviderAdapter`** ⇒ 逐字段断言（防未来加字段漏拷）；⚠️ **禁止 mock `ITurnProvider`**
      ⑥ **legacy 路径**：断言 `chat_session.cpp:884-890` 那条路径产出的 assistant **无** model 字段
         （遗留口径防漂移）
- [x] T4.7 遗留登记：legacy `loop/run` 路径（`chat_session.cpp:884-890`）**本期不写 model 字段**
      （该路径不携带 `TurnResponse`）⇒ 写入 change 的「遗留」段
- [x] T4.6b **压缩阈值用物理模型**（critic 第 1 轮 S4 的根治项）：按模型名查目录算压缩阈值时，
      虚拟模型（未收录 ⇒ 保守默认 16384）会**提前压缩** ⇒ 阈值改用 `routing.physical_model`
- [x] T4.8 **demo 接线虚拟模型**（critic 第 1 轮 S6；**#47 记 ✅ 的前置**）：
      ① demo 侧提供 `IModelRouter` 实现 —— ⚠️ **不得** include PDK 插件内部头
      （`pdk/model_router/*_strategy/*.h` 违反 R1）⇒ 经插件注册的 `model_router/*` **工具**做适配器；
      ② `engine.set_provider_wrapper(make_routing_wrapper(router, builtin_virtual_models()))`；
      ③ demo 的模型目录（`available_models()` ⇒ RPC `get_available_models`）自动含虚拟条目；
      ④ 守卫：examples 树用例（虚拟模型 ⇒ 下游收到物理模型；未装配 ⇒ 行为不变）

> **批次 4 落地（2026-12-05）**：`TurnResponse.routing`（契约）→ `TurnProviderAdapter` **一行整体拷贝** →
> `HarnessRunResult.routing` → assistant 消息 `model`（**含折叠路径重建的那条**）→ `ChatResult.routing`
> → 会话 jsonl 的 assistant `model` 键 + usage entry 的 `physical_model` / `routing`；
> `model.response` 载荷 additive 增 `physical_model` / `virtual_model` / `reason`（**非空才加键**）。
> T4.6b：压缩阈值改用**实际派发的物理模型**（`last_physical_model_`；空 ⇒ 仍用请求模型名 ⇒ 逐字等价）。
> T4.8：demo 经 `model_router/*` **工具**适配（`tools/tool_model_router.{h,cpp}`，**不** include 插件内部头）
> + `main.cpp` 在 `set_llm_provider` 之前装 wrapper ⇒ 虚拟模型在 `available_models()` / RPC 目录可见。
>
> 守卫：`test_model_physical_observability`（examples 树，**6 例 / 43 断言**）+
> `test_tool_model_router`（examples 树，**3 例 / 9 断言**）。
> **负向探针 2 次全红**（折叠路径不记物理模型 / 适配器漏拷 routing）。
> ⚠️ 实施期由守卫抓到一个**真 bug**：折叠模式（`fold_turns=true`，默认）会**重建** assistant 消息 ⇒
> 原先只在 `conversation` 那条上设 `model` ⇒ 折叠后物理模型丢失。已修 + 有对应守卫。
>
> **T4.7 遗留**：legacy `loop/run` 路径（`chat_session.cpp` 的 `loop_result` 分支）不携带
> `TurnResponse` ⇒ **不写** model 字段（守卫 `test_model_physical_observability` 第 6 例锁定）。
## Phase 5：多模态输入（#13）

- [x] T5.1 `ContentBlock{type(text|image), text, image_url}` + `ChatMessage::content_blocks`
      ⚠️ **as-built 偏差**：没有独立 `media_type` 字段 —— MIME 已由 `data:` URL 的头（`data:image/png;base64,`）
      承载，再加一个字段会出现「两处声明可矛盾」；远程 `http(s)` URL 由响应头决定。
- [x] T5.2 **字节上限** 4.5 MiB（**解码后原始字节**）；`data:` URL 按 base64 **×3/4** 折算；
      `http(s)` URL **显式豁免**本地字节校验；超限 ⇒ **可读拒绝**（含上限值 + 「请先本地缩放」）
      ⚠️ base64 折算细节：`(len*3)/4` **向下取整**、容忍 `=` 填充（否则 4.5 MiB 原始数据会以
      6 MiB 的 base64 形态通过）
      ⚠️ **像素尺寸不做本地校验**（交 provider 400 透传）⇒ **本期不做自动缩放**
- [x] T5.3 cloud adapter 请求构造：`content_blocks` 非空 ⇒ OpenAI 兼容 `content: [...]` 数组；
      为空 ⇒ **现有字符串路径逐字不变**
- [x] T5.4 守卫：`tests/test_multimodal_input.cpp`（新增）——
      ① mock provider 收到 image content block ② data URL 超字节被拒（可读 + 含上限值）
      ③ 远程 URL **不因本地字节校验**失败 ④ 无图片时请求体逐字节不变（**HC-5** 逐字节守卫）

> **批次 5 落地（2026-12-05）**：`ContentBlock{type,text,image_url}` + `ChatMessage::content_blocks`
> （契约，additive）；`src/common/llm/multimodal.h` 纯函数（4.5 MiB 解码后字节上限 / base64
> `(len*3)/4` 减 `=` 填充 / 远程 URL 豁免 / 编码成 OpenAI `content` 数组）；cloud adapter 前置校验
> （失败 ⇒ `InvalidRequest`，**不发请求**）+ `content` 数组构造（无块 ⇒ 字符串路径逐字节不变）。
> **额外**：本地 HTTP adapter 含内容块时**可读拒绝**（它没有多模态形态 ⇒ 不静默丢图）。
> 守卫：`test_multimodal_input` **5 例 / 27 断言**；负向探针 2 次全红（摘掉字节上限 / 无块也走数组）。
> 已知边界：**像素尺寸不校验**（交 provider 400 透传）、**不做本地缩放**（design D6）。
## Phase 6：收口

- [x] T6.1 门禁：core `ctest -LE must_realllm -j1 -E test_skill_interpreter`（**既有 310 不回归**）
      + examples `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm`（44/44）
- [x] T6.2 `openspec validate 2026-12-04-phase4-model-metadata-routing --strict` **实跑** ⇒ 归档（`git add -f`）
- [x] T6.3 as-built **§三.2 逐条矩阵**更新（#13 #45 #46 #47 #48 #50 的状态与证据）
      + §三 复算（加权 / O1）+ §四.1 缺口归属
- [x] T6.4 improvement `coding-agent-model-metadata` 的 AC 勾选 + Status；
      `gen-improvement-index.py` + `docs/active-status.md` + roadmap §六/§十
- [x] T6.5 commit（带 `[Reverse Indicator]`）⇒ **push 等作者确认**
- [x] T6.6 `AGENTS.md` **Recent Changes** 登记本 ship（项目约定：每次 ship 一条，含
      `[Reverse Indicator]` 5 字段）+ `docs/active-status.md` / roadmap 同步（与 T6.4 一起做）

> **批次 6 落地（2026-12-05）**：门禁 core **314/314**（`-E test_skill_interpreter`，该 binary 的
> 7.8c/7.8d 是 AGENTS.md 早记录的既有时序 flake，load≈19 下必现、单跑通过）+ examples **46/46** +
> `adr_lint` ✓ + `docs_drift_audit` **0 DRIFT / 0 WARNING** + `gen-improvement-index --check` ✓ +
> `openspec validate --strict` **exit 0**。
> as-built 更新：§三.2 六条 → ✅（含证据与**显式边界**）、§三 复算（**O1 49 → 55**、加权
> **69.8% → 75.3%**）、§四.1（32 → **26 条**）。improvement `coding-agent-model-metadata` 状态
> 🟡 → **✅ SHIPPED**（AC 全部勾 + 降级项写明）。roadmap §六（Phase 4 剩 5 条）+ `docs/active-status.md`。
## 遗留（**不在本 change 范围**）

- **Anthropic 原生 API 的 thinking 映射**（`thinking.budgetTokens`）：本仓 anthropic backend 走
  OpenAI 兼容 adapter ⇒ 本期只一套映射；接原生 API 时再扩（design D1）。
- **图片自动缩放 / 重编码**：无图像解码依赖 ⇒ 本期只做**字节上限校验与拒绝**（design D6，
  **proposal 降级**）；像素尺寸交 provider 判定。
- **`reason` 的 `continuation` / `retry`**：turn 循环概念 ⇒ 本期只 `user` / `direct`；
  需 harness 传 additive 提示字段后才启用（design D4.3）。
- **`OrchestrationILLMProvider`**（`src/common/llm/orchestration_illm_provider.cpp`）：**零生产调用方**
  ⇒ 本 change **不改它**；若将来复活该路径，需把路由接线同步过去。
- **legacy `loop/run` 路径的物理模型记录**：该路径不携带 `TurnResponse` ⇒ 本期不写（Phase 4 T4.7）。
- **#49 缓存友好**：明确不采用。
- **虚拟条目的 `context_window = 0` ⇒ 压缩阈值退到保守默认**（critic 第 1 轮 S4）：
  按「模型名查目录」算压缩阈值的调用方会把虚拟模型当未收录 ⇒ 用 16384 ⇒ **可能提前压缩**
  （虚拟模型背后的物理模型窗口是 131072）。根治：Phase 4 的阈值改用 `routing.physical_model`
  （虚拟模型实际派发的那个）⇒ 列为 T4.6 的附加项。
- **路由策略的等值排序不确定**（critic 第 1 轮 B2 附带 + 第 2 轮 SHOULD_FIX #1 订正口径）：
  `CostModelRouterPolicy` / `LatencyModelRouterPolicy` 用 `std::sort`（**非 stable**）⇒ 等值候选的
  选择不保证是目录顺序。
  ⚠️ **未知价的处理已订正**：目录价未知（CNY / 未收录）的候选**不能**留 `per_token_cost = 0`
  （cost 策略升序取最便宜 ⇒ 0 会被当成「严格最便宜」，与目录口径「0.0 = 未知、**不表示免费**」冲突）
  ⇒ 现用 **+∞** 把未知价候选**排到末尾**（带预算时会被预算过滤器排除 ⇒ 语义正确）。
  根治仍需给三个策略加 `model_id` tie-break（PDK 插件代码 + 双仓同步）⇒ **独立 change**。
- **「候选能力异质 ⇒ 拒绝」的生产可触发性受限**（critic 第 1 轮 S5）：判定只对
  **provider 已宣告能力**的候选生效 ⇒ cloud adapter 只上报 1 个模型 ⇒ 生产环境几乎不触发。
  现有**两道防线**（装配期 `validate` + 请求期 `route_request`），均在「能力已知」时判定、
  「未知」时不误杀。
- **demo 未接线虚拟模型**（critic 第 1 轮 S6，**影响覆盖率判定**）：`make_routing_wrapper` /
  `set_provider_wrapper` 目前**零生产调用方** ⇒ #47 的「选择」半边在产品 UI 不可用 ⇒
  **as-built 矩阵里 #47 在 demo 接线前必须保持 🟡**（Phase 4 出口 O1 ≥60 需要它变 ✅ ⇒ 必须接线，
  见 T4.8）。
- **L1 → L3（common → PDK）依赖漂移**（critic 第 1 轮 S1 订正口径）：`src/common/llm/routing_provider.h`
  include `agenticdsl/pdk/model_router.h` ⇒ 与 **ADR-0021 §4「运行时零 PDK 头文件 / 零 PDK 符号」**
  及 **ADR-0067 R5「L1 不引用 L3」**冲突（**真实漂移**，不是「不违规」）。
  既有同型先例 4 处（`orchestration_illm_provider.cpp`、`common/governance/cross_cutting/*`、
  `modules/plugin/plugin_loader.cpp`）⇒ 属**存量漂移**。根治需把 `RoutingContext` /
  `ModelCapability` / `IModelRouter` **下沉到 `agenticdsl/contract/`**（PDK 公开 API 变更 +
  双仓同步）⇒ **需 architect 裁定 + 独立 change**，本 change 不做。
  ⚠️ 本次改动**只把依赖从 engine.h 挪到 routing_provider.h**（engine.h 仍零 PDK 依赖），
  **不等于消除了漂移** —— 原先「⇒ 不引入 common→PDK 反向依赖」的措辞已作废。
- **PDK 双仓同步义务**（批次 3 自查）：`llm_protocol.h` / `model_catalog.h` 属
  `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS` 且本 change 已改 ⇒ ADR-0021 §7 要求同步
  `hydraforge-pdk` 独立仓；**本机无该仓** ⇒ 需作者执行同步（`bash scripts/sync-pdk.sh`）。
- **采样第 4 档「模型默认」当前不改变行为**（critic 第 1 轮 B1）：目录**未预置** per-model 默认采样
  ⇒ 第 4 档等价「legacy 默认值」。⚠️ 目录里的 `max_output` 是**输出上限**、**不是**默认采样值
  （把它当默认值会把 2048 的默认抬到 100000 ⇒ 错）。
  **spec Req 3 已同步修订**（第 4 档限定为「目录预置后才生效」+「未启用路径保持 legacy 逐字」）
  ⇒ 保留「未设置级别 ⇒ 逐字节等价」这条更强的 MUST，代价是第 4 档当前是**惰性档**。
  若要真落地：目录新增**可选** per-model 默认采样字段（内置表仍留空 ⇒ 行为等价）。
- **demo 未接线虚拟模型**（批次 3 自查）：路由策略实现（`CostModelRouterPolicy`）在 PDK 插件源码里，
  宿主侧没有可直接实例化的策略 ⇒ demo 需经 `model_router/*` 工具做一层适配器才能启用
  ⇒ **产品 UI 暂不可选虚拟模型**（引擎 API 层已可用且有守卫）。
- **静态目录 ⇒ 自定义模型无法启用 thinking**（批次 3 自查）：目录是静态快照 ⇒ provider 私有模型名
  不在目录 ⇒ 启用 thinking 会按 spec 口径被「未收录 / 支持情况未知」拒绝（opt-in 才触发）。
- **`req.params.model` 为空时 `physical_model` 为空**（批次 3 自查）：Phase 4 用
  「`physical_model` 非空 ⇒ 记录 model 字段」作判据 ⇒ 空模型名 ⇒ 不记录（与「未装配 ⇒ 不含 model 字段」
  口径一致，但成因不同，需在 Phase 4 显式区分）。
- **MCP / 信任面**：属 4.1 / 4.3，不在本 change。
