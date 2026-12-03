# 任务 — Phase 4.2：模型元数据与路由

> **TDD 5 步**：每批次 = ① 写失败用例（RED）② 最小实现（GREEN）③ 回归（既有测试不红）④ 守卫补齐 ⑤ commit。
> **批次顺序不可换**（design D8）：3 依赖 1、4 依赖 3、2 依赖 1。

## Phase 1：目录层（contract，header-only）

- [ ] T1.1 `ThinkingLevel{off,low,medium,high}` 枚举 + `ThinkingLevelName()`（可读名）
- [ ] T1.2 `ModelDescriptor` 增 `thinking_levels`（支持的级别集合）
- [ ] T1.3 `ModelDescriptor` 增 `sampling_by_level`（级别 → 采样覆盖）
- [ ] T1.4 `VirtualModelDescriptor{id, strategy, candidates, default_thinking_level}` +
      `VirtualModelCatalog`（纯查表）+ 内置静态表（先落 mock / deepseek-chat / gpt-4o-mini 三条虚拟模型）
- [ ] T1.5 `thinking_request_fields(provider, level)` 自由函数（contract 层，header-only）
- [ ] T1.6 守卫：`tests/test_model_catalog.cpp` 增用例（级别集合 / 采样表 / 虚拟模型查表 / 映射函数）
      ⇒ **既有 13 例不回归**

## Phase 2：请求层（thinking level + 采样 + 裁剪）

- [ ] T2.1 `LLMConfig` 增 `std::optional<ThinkingLevel> thinking_level` +
      `std::optional<SamplingOverride> sampling_override`（**additive**）
- [ ] T2.2 provider 侧：请求构造时按 `thinking_request_fields` 下发字段；**不支持 ⇒ 不下发**
- [ ] T2.3 **按模型裁剪 fail-fast**：级别 ∉ `thinking_levels` ⇒ 可读错误（点名模型 + 级别）
- [ ] T2.4 采样优先级：请求覆盖 > 级别覆盖 > 模型默认（纯函数 `resolve_sampling()`）
- [ ] T2.5 守卫：`tests/test_model_thinking_level.cpp`（新增）——
      ① 设 high ⇒ 请求体含 `reasoning_effort`（Recording Provider 断言）
      ② 不设 ⇒ 请求体**逐字节不变**（零回归守卫）
      ③ 不支持的级别 ⇒ 可读失败
      ④ 级别覆盖生效 + 请求覆盖优先
      ⇒ **既有 8 个 provider 测试不回归**

## Phase 3：虚拟模型路由（#47）

- [ ] T3.1 `RoutingProvider` 装饰器（`src/common/llm/routing_provider.{h,cpp}`）：
      命中虚拟模型 ⇒ `IModelRouter::route()` ⇒ 改写 `req.params.model`（**不改原 request**）
- [ ] T3.2 `reason` 判定：`user`（显式指定虚拟模型）/ `continuation`（同 run 后续轮）/ `retry` / `direct`
- [ ] T3.3 `state` 随会话分支保存（复用 `model_change` entry 的既有持久化路径）
- [ ] T3.4 装配：demo `main.cpp` 注入（不改 `ILLMProvider` 虚函数表；不接死代码 `OrchestrationILLMProvider`）
- [ ] T3.5 守卫：`tests/test_model_virtual_routing.cpp`（新增）——
      ① 虚拟模型 ⇒ **实际用物理模型派发**（断言下游收到的 model）
      ② 非虚拟模型 ⇒ 直接透传（`reason=direct`）
      ③ 路由失败（无候选）⇒ 可读失败（不静默回退）
      ⇒ `IModelRouter` 既有 4 策略测试不回归

## Phase 4：物理模型可观测（#48 / #50）

- [ ] T4.1 `GenerationResult` 增 `physical_model` + `routing{virtual_model, physical_model, reason, state}`；
      `TurnResponse` 增同名字段（**additive**）
- [ ] T4.2 assistant 消息写入物理模型（`ChatMessage` 增 `model` 字段 + `chat_session.cpp:884-890` 构造处）
- [ ] T4.3 `model_change` entry 的 meta 增 `physical_model` / `virtual_model` / `reason` / `state`
- [ ] T4.4 `model.response` 扩展事件载荷 additive 增 `physical_model` / `virtual_model` / `reason`
      ⇒ **不新增事件主题**（不触发 ADR-0068 登记）
- [ ] T4.5 守卫：`tests/test_model_physical_observability.cpp`（新增）——
      ① assistant 消息含物理模型 ② entry meta 含物理模型 + reason
      ③ `model.response` 载荷含物理模型 ④ 未启用路由 ⇒ 消息**无**物理模型字段（零回归）

## Phase 5：多模态输入（#13）

- [ ] T5.1 `ContentBlock{type(text|image), text, image_url, media_type}` + `ChatMessage::content_blocks`
- [ ] T5.2 图片上限校验：2000×2000 px / 4.5 MiB ⇒ **超限可读拒绝**（⚠️ 本期**不做**缩放，
      缩放留后续 change）
- [ ] T5.3 cloud adapter 请求构造：`content_blocks` 非空 ⇒ OpenAI 兼容 `content: [...]` 数组；
      为空 ⇒ **现有字符串路径逐字不变**
- [ ] T5.4 守卫：`tests/test_multimodal_input.cpp`（新增）——
      ① mock provider 收到 image content block ② 超限被拒（可读）③ 无图片时请求体逐字节不变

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
- **图片自动缩放 / 重编码**：无图像解码依赖 ⇒ 本期只做上限校验与拒绝（design D6，**proposal 降级**）。
- **`OrchestrationILLMProvider`**（`src/common/llm/orchestration_illm_provider.cpp`）：**零生产调用方**
  ⇒ 本 change **不改它**；若将来复活该路径，需把路由接线同步过去（design 前置事实）。
- **#49 缓存友好**：明确不采用。
- **MCP / 信任面**：属 4.1 / 4.3，不在本 change。
