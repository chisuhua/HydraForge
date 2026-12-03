# 提案 — Phase 4.2：模型元数据与路由（#13 / #45 / #46 / #47 / #48 / #50）

## Why

Phase 3 收口后，as-built §四.1 剩 17 条未达成条目，其中 **6 条**属 4.2（模型元数据与路由）：

| 条目 | 现状 | 缺什么（**实测硬事实**） |
|------|------|------------------------|
| #13 多模态 | ❌ | `ChatMessage`（`llm_protocol.h:34-48`）只有 `content` 字符串 ⇒ 无图片 content block；`ModelCapability::Vision` 只是标签，请求体从不带图 |
| #45 思考级别 | ❌ | `LLMParams`/`GenerationRequest`（`llm_types.h:71-105`）无 thinking 字段；`ModelDescriptor` 无该维度 |
| #46 按级别采样 | ❌ | 无 level→sampling profile 映射 |
| #47 虚拟模型路由 | 🟡 | `IModelRouter::route()`（`model_router.h:76-77`）是**纯选择**；`OrchestrationILLMProvider::generate` 调了 router 却**把结果显式丢弃**（`orchestration_illm_provider.cpp:34-43`，注释自己写着「后续: 根据 selected model 设置 req.params.model」）⇒ 路由对请求**零影响** |
| #48 选择/派发分离记录 | 🟡 | assistant 消息体**无模型字段**（`chat_session.cpp:884-890`）；模型只出现在 `usage` / `model_change` / `model.selected` 三处旁路 ⇒ 无法回答「实际跑的是哪个物理模型」 |
| #50 路由状态持久化 | 🟡 | 「模型选择随分支保存」已落地（`model_change` entry）；缺「路由 state / 物理派发结果」 |

⇒ **模型目录**（2.0 已 ship `contextWindow` / 价格 / 模态声明）缺 thinking 维度与虚拟模型层；
**路由**有策略但没接线；**物理模型**不可观测 ⇒ 这三件事互相咬合，必须同一批做（否则 #47 做了但 #48
仍不可观测）。

## What Changes

1. **thinking level 一等公民**（#45）：`ThinkingLevel{off,low,medium,high}` 在 **contract 层**
   （`model_catalog.h`）声明；`ModelDescriptor` 增 `thinking_levels`（模型支持的级别集合）；
   `LLMConfig` 增 `std::optional<ThinkingLevel> thinking_level`（**不设 = 既有行为逐字不变**）。
2. **provider 映射**（不用虚函数表）：contract 层 header-only 自由函数
   `thinking_request_fields(provider, level) -> json`（空 = provider 不支持 ⇒ **不下发**）；
   ⚠️ 本仓所有云端 backend（openai/anthropic/deepseek/minimax/qwen/moonshot/custom）**共用同一个
   OpenAI 兼容 adapter** ⇒ 只需一套映射（`reasoning_effort`），**不扩 `ILLMProvider` 虚函数表**。
3. **按级别采样**（#46）：`ModelDescriptor` 增 `sampling_by_level`；`LLMConfig` 增
   `std::optional<SamplingOverride>`（请求覆盖）⇒ 优先级 = **模型默认 → 级别覆盖 → 请求覆盖**。
4. **虚拟模型层**（#47）：目录新增 `VirtualModelDescriptor`（id + 路由策略 + 候选物理模型集）；
   请求的 `model` 命中虚拟模型 ⇒ 调 `IModelRouter::route()` ⇒ **用物理模型派发**
   （落点 = `OrchestrationILLMProvider`：把「丢弃结果」改成「使用结果」）。
5. **物理模型可观测**（#48/#50）：`GenerationResult` 增 `physical_model` + `routing`（虚拟名 / reason /
   state）⇒ harness 取后写入 assistant 消息（`ChatMessage` 增 `model` 字段）与 `model.selected` 事件载荷
   （**additive 字段**）。
6. **多模态输入**（#13）：`ChatMessage` 增 `content_blocks`（text / image）⇒ cloud adapter 在
   `content_blocks` 非空时发 OpenAI 兼容的 `content: [{type:"text"},{type:"image_url"}]`；
   `content_blocks` 为空 ⇒ **现有字符串路径逐字不变**（零回归）。
   ⚠️ **上限策略降级为「校验 + 拒绝」**（2000×2000 / 4.5 MiB）—— proposal 原写「自动压缩」，但
   **仓库无图像解码依赖**（引 libpng/stb = 引入新依赖 + 新攻击面）⇒ 本期只做**校验与可读拒绝**，
   缩放留后续（**如实记为降级**）。

## Non-goals

- **不**接 Anthropic 原生 API（其 `thinking.budgetTokens` 与 OpenAI 兼容字段不同）⇒
  映射表按 **provider 名**留位，将来接原生 API 时扩展。
- **不**做 #49（缓存友好，明确不采用）、**不**做 MCP（4.1）、**不**做信任面（4.3）。
- **不**改 `ILLMProvider` 的虚函数表（8 个 provider 实现 + 插件 ⇒ 破坏面大且无必要）。
- **不**做「虚拟模型 = 新 registry」⇒ 复用既有 `IModelRouter` + 目录条目。

## Acceptance

- 设 `thinking_level=high` ⇒ provider 请求体含对应字段（Recording Provider 断言）；
- 请求的级别不被该模型支持 ⇒ **可读失败**（不静默降级）；
- 按级别采样覆盖生效，且请求覆盖优先于级别覆盖；
- 虚拟模型 ⇒ 路由选出物理模型并**用它派发**；`reason` 与 `state` 可观测；
- assistant 消息记录**实际物理模型**；`model.selected` 载荷含物理模型 + 虚拟名 + reason；
- 图片输入进入 provider 请求体（mock provider 断言 content block）；超限被**可读拒绝**；
- 既有 provider 测试 + core 310 + examples 44 **零回归**。

## Capabilities

- 思考预算可控（不靠换模型名规避）；采样可按级别调；路由可解释、可回放；多模态可用。

## Impact

- **改动面**：`include/agenticdsl/contract/model_catalog.h`（thinking / 虚拟模型 / 采样）·
  `include/agenticdsl/contract/llm_protocol.h`（`ChatMessage` content_blocks + model）·
  `src/common/llm/llm_config.h`（thinking_level + sampling_override）·
  `src/common/llm/llm_types.h`（`GenerationResult` 物理模型 / routing）·
  `src/common/llm/cloud_adapter.cpp`（请求构造）· `src/common/llm/orchestration_illm_provider.cpp`
  （路由生效）· `pdk/chat_session/src/agent_harness.cpp`（物理模型写回消息 + 事件）·
  `pdk/model_router/`（策略适配）。
- **风险**：① 路由在 provider 层 ⇒ 物理模型只能由 provider 回传（**跨层数据回传**，须谨慎）；
  ② `model.selected` 事件在 provider 调用**之前**发射 ⇒ 物理模型**那时还不可知** ⇒ 事件载荷的
  物理模型只能来自**上一轮**或改到轮末发射 ⇒ **必须在 design 里定死**；
  ③ 图片上限与 provider 侧真实限制可能不一致（以 provider 400 为准，本期只做本地校验）。
- **估时**：≈4 天（与 roadmap 4.2 一致），分 5 个 TDD 批次。
- **依赖**：无（不依赖 4.1 / 4.3）。
