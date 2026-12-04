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

- [ ] T3.1 `RoutingProvider` 装饰器（`src/common/llm/routing_provider.{h,cpp}`）：
      命中虚拟模型 ⇒ `IModelRouter::route()` ⇒ 改写 `req.params.model`（**不改原 request**）
- [ ] T3.2 `reason`：本期只 `user` / `direct`（**不许靠调用计数猜** continuation/retry ⇒ 登记后续项）
- [ ] T3.3 `RoutingContext` 来源：装配层注入 `std::function<RoutingContext()>` 工厂
      （本期字段可空 ⇒ 策略退化为纯候选排序）
- [ ] T3.4 **装配：收敛进 `decorate_provider` 末尾**（`src/core/engine.cpp:298-301`）
      ⇒ `decorate_provider` 返回前再包一层 `RoutingProvider` ⇒
      **两个装配点自动覆盖**（`engine.cpp:106` 构造函数 **和** `engine.h:137-139`
      `set_llm_provider` —— demo 主路径走后者！）⇒ **HC-1**
      ⇒ ① 在 `wrap_chain` **之外最外**（不占 4 槽）② CostTracking 看到**物理名**（记账正确）
      ③ **chat + DSL 两条路径都覆盖**（DSL 走 `tls_parent_provider`）
      ⚠️ **HC-2**：`RoutingProvider` 持 **`unique_ptr<ILLMProvider>`**（禁引用成员）；
      engine 侧注入走 **additive setter**（`set_model_router(...)` 一类）；
      `get_llm_provider()` 签名与语义**不变**
- [ ] T3.4b engine 注入 setter（additive）+ 未注入时**不包装**（pass-through ⇒ 行为逐字不变）
- [ ] T3.5 `state` 随会话保存 ⇒ **落地在 Phase 4 的 T4.3**（每轮 usage entry 承载；`model_change` 不动）
      —— **本批次不独立验收**（路由结果在 provider 返回后才存在）
- [ ] T3.6 守卫：`tests/test_model_virtual_routing.cpp`（新增）——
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

## Phase 4：物理模型可观测（#48 / #50）

- [ ] T4.1 **一个子结构体** `RoutingOutcome{physical_model, virtual_model, reason, state}`：
      `GenerationResult` 与 `TurnResponse` 各增**同一个**类型 ⇒ adapter **单行** `out.routing = r.routing;`
      ⇒ 部分字段漏拷**结构上不可能**
- [ ] T4.2 **五跳落点**：
      ① `GenerationResult.routing`（装饰器填）
      ② `TurnResponse.routing`（adapter 拷）
      ③ `ChatMessage.model`（新增字段）
      ④ harness 主路径：`agent_harness.cpp:589-591` ⇒ `assistant_msg.model = resp.routing.physical_model;`
      ⑤ 折叠进会话 json：`chat_session.cpp:817-827` ⇒ 非空才写 `{"model", am.model}`
- [ ] T4.3 **每轮 usage entry 承载路由状态**：`chat_session.cpp:981-986` 的 `{kind,provider,model,usage}`
      ⇒ additive 增 `physical_model` / `routing`；⚠️ **`model_change` 保持「切换事件」语义不动**
      （切换时物理模型尚不可知）
- [ ] T4.4 `model.response` 扩展事件载荷 additive 增 `physical_model` / `virtual_model` / `reason`
      ⇒ **不新增事件主题**（不触发 ADR-0068 登记）
- [ ] T4.5 扩展目录描述串同步：`include/agenticdsl/contract/iextension_registry.h` 的 `model.selected`
      描述补「**请求模型**；实际派发见 `model.response.physical_model`」⇒ 同步其测试断言
- [ ] T4.6 守卫：`tests/test_model_physical_observability.cpp`（新增）——
      ① assistant 消息含物理模型 ② **每轮 usage entry** 含物理模型 + reason
      ③ `model.response` 载荷含物理模型 ④ **未装配路由** ⇒ 消息无 model 字段（逐字等价）
      ⑤ **哨兵值拷贝完整性（HC-4）**：构造**所有字段非默认**的 `GenerationResult` ⇒ 过**真实
      `TurnProviderAdapter`** ⇒ 逐字段断言（防未来加字段漏拷）；⚠️ **禁止 mock `ITurnProvider`**
      ⑥ **legacy 路径**：断言 `chat_session.cpp:884-890` 那条路径产出的 assistant **无** model 字段
         （遗留口径防漂移）
- [ ] T4.7 遗留登记：legacy `loop/run` 路径（`chat_session.cpp:884-890`）**本期不写 model 字段**
      （该路径不携带 `TurnResponse`）⇒ 写入 change 的「遗留」段

## Phase 5：多模态输入（#13）

- [ ] T5.1 `ContentBlock{type(text|image), text, image_url, media_type}` + `ChatMessage::content_blocks`
- [ ] T5.2 **字节上限** 4.5 MiB（**解码后原始字节**）；`data:` URL 按 base64 **×3/4** 折算；
      `http(s)` URL **显式豁免**本地字节校验；超限 ⇒ **可读拒绝**（含上限值 + 「请先本地缩放」）
      ⚠️ base64 折算细节：`(len*3)/4` **向下取整**、容忍 `=` 填充（否则 4.5 MiB 原始数据会以
      6 MiB 的 base64 形态通过）
      ⚠️ **像素尺寸不做本地校验**（交 provider 400 透传）⇒ **本期不做自动缩放**
- [ ] T5.3 cloud adapter 请求构造：`content_blocks` 非空 ⇒ OpenAI 兼容 `content: [...]` 数组；
      为空 ⇒ **现有字符串路径逐字不变**
- [ ] T5.4 守卫：`tests/test_multimodal_input.cpp`（新增）——
      ① mock provider 收到 image content block ② data URL 超字节被拒（可读 + 含上限值）
      ③ 远程 URL **不因本地字节校验**失败 ④ 无图片时请求体逐字节不变（**HC-5** 逐字节守卫）

## Phase 6：收口

- [ ] T6.1 门禁：core `ctest -LE must_realllm -j1 -E test_skill_interpreter`（**既有 310 不回归**）
      + examples `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm`（44/44）
- [ ] T6.2 `openspec validate 2026-12-04-phase4-model-metadata-routing --strict` **实跑** ⇒ 归档（`git add -f`）
- [ ] T6.3 as-built **§三.2 逐条矩阵**更新（#13 #45 #46 #47 #48 #50 的状态与证据）
      + §三 复算（加权 / O1）+ §四.1 缺口归属
- [ ] T6.4 improvement `coding-agent-model-metadata` 的 AC 勾选 + Status；
      `gen-improvement-index.py` + `docs/active-status.md` + roadmap §六/§十
- [ ] T6.5 commit（带 `[Reverse Indicator]`）⇒ **push 等作者确认**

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
- **MCP / 信任面**：属 4.1 / 4.3，不在本 change。
