# coding-agent-toolcall-streaming — Design

> 对应 proposal：`openspec/changes/coding-agent-toolcall-streaming/proposal.md`
> 审稿链：`.rddf/reviews/coding-agent-toolcall-streaming.md`（oracle 2 轮 + critic 3 轮，最终 critic 第 3 轮 `APPROVE_WITH_CONDITIONS` / `mergeable: yes`）

## 1. 目标与边界

**目标**：让带 `tools` 的工具轮在 provider 支持时走流式（文本增量），同时用能力位 + 降级语义 + 生产接线保证「不静默丢 tool_calls」。

**范围内**：
- provider 层解析 SSE `delta.tool_calls`、聚合、尾块、流内错误；
- L1 私有 SPI `IToolCallChunkStream`（两件套）+ 3 个流包装装饰器条件转发；
- 能力位 `ToolUseStreaming` + 请求前回落 + 取流后运行时探测兜底；
- harness 取消终态映射 + 截断判定前移 + 生产接线（demo opt-in + e2e）。

**范围外（明确不做）**：
- tool_call 参数进度事件（后续单 `coding-agent-toolcall-delta-progress`，待触发条件）；
- lazy-start 流生命周期改造（残余请求/扣费另立单）；
- 修改 `IGenerationStream::next()` 或 `ITurnProvider` 签名；
- 修「流式按 `max_tokens` 扣预算」的既有口径；
- 修改非流式协议语义。

## 2. 关键决策（D1 / D2）

### D1（价值口径）= 最小版

交付「工具轮可流式（文本增量）+ 能力位 + 降级语义 + 生产接线」；**不做** tool_call 参数进度事件。
理由：仓内无该事件消费者，AgentForge 未给字段级需求；为假想消费者扩 L3 契约 + 新总线主题属投机性通用化。
诚实边界：**纯工具轮（无文本 delta）在参数生成期间仍无任何可见增量**，本 change 不承诺参数进度。

### D2（协议面形态）= a1（L1 私有 SPI + `dynamic_cast` 探测）

**选择 a1**：新增独立可选接口 `IToolCallChunkStream`，不改 `IGenerationStream::next()`，不改 `ITurnProvider`。
- `ITurnProvider` 签名不变 ⇒ 12+ 处叶实现者零改动；
- `IGenerationStream::next()` 签名不变 ⇒ `llm_types.h` 属 `PDK_HEADER_DEPS` 发布面，但改动仅为**枚举追加 + inline 函数**（源码级增量，不改 vtable / 对象布局）；
- 新 SPI 位于 L1（`src/common/llm/`），**不进** `scripts/sync-pdk.sh` 的 `PDK_HEADER_DEPS` / `PDK_CONTRACT_DEPS`；
- 形态沿用仓内先例 `include/agenticdsl/contract/itool_registry_streaming.h`（`dynamic_cast` + 链内查询两件套，作者 2026-12-11 裁决 Q2①）。

**排除的备选**：
| 备选 | 结论 | 理由 |
|---|---|---|
| a2 改 `IGenerationStream::next()` 签名 | 排除 | `llm_types.h` 在 `PDK_HEADER_DEPS` ⇒ 发布面源码不兼容 ⇒ minor bump + 三仓同步 + 下游迁移 |
| a3 给 `ITurnProvider` 加虚函数 | 排除 | `illm_turn.h` 在 `PDK_CONTRACT_DEPS` ⇒ 破坏 vtable / breaking |
| b 复用 `ToolUse` 能力位 | 排除 | mock 宣告 `ToolUse` 但流式口不产 tool_calls ⇒ 误把「能原生调工具」当「能在流里带 tool_calls」 |

**a1 的三条硬约束**：① SPI 为 L1 私有，不进发布清单；② 3 个流包装装饰器必须**条件转发**；③ 禁止演化为第二套公开协议（出现第二生产者/消费者须走正式契约评审 + ADR）。

## 3. 架构概览

```
CloudLLMAdapter (SSE parse)
  └─ IGenerationStream (L1)
       │  (可选) implements IToolCallChunkStream
       │    + next_chunk()
       │    + supports_tool_call_chunks() const
       ▼
[装饰链] Tracing → CostTracking → Compliance → RateLimit → inner
       │ 3 个流包装装饰器：条件转发 SPI（递归查询 inner）
       ▼
TurnProviderAdapter (enable_streaming + ToolUseStreaming capability)
  ├─ 请求前：capability false ⇒ 回落 generate()
  ├─ 取流后：运行时探测 dynamic_cast<IToolCallChunkStream*> && supports_tool_call_chunks()
  │           false ⇒ 回落 generate()（不静默丢 tool_calls）
  ├─ 聚合 chunks ⇒ out.tool_calls
  └─ 取消终态：token.stop_requested() ⇒ ok=false + Cancelled
       ▼
AgentHarness
  ├─ 取消映射：复用 cancelled 分支（stop_reason="cancelled" / error_code "Cancelled"）
  ├─ 截断前移：finish_reason=="length" ⇒ 工具不执行、assistant 不带 tool_calls
  └─ 工具执行前取消检查
```

## 4. 详细设计

### 4.1 L1 私有 SPI（新建 `src/common/llm/tool_call_stream.{h,cpp}`）

```cpp
// src/common/llm/tool_call_stream.h（L1 私有；不进 PDK 发布清单）
namespace agenticdsl {

struct ToolCallChunk {
  int index = 0;
  std::string id;          // 仅首片通常有值；后续片为空
  std::string name;        // 通常仅首片；容忍非首片
  std::string arguments;   // 跨事件分片拼接
};

class IToolCallChunkStream {
 public:
  virtual ~IToolCallChunkStream() = default;
  /// 取一个 tool_call 增量片段（仅在 supports_tool_call_chunks()==true 时有定义）
  virtual std::optional<ToolCallChunk> next_chunk() = 0;
  /// 链内查询：本流及其内层是否真的产 tool_call 片段
  virtual bool supports_tool_call_chunks() const = 0;
};

}  // namespace agenticdsl
```

**聚合器**（同文件或独立 helper）：按 `index` 维护槽位；拼 `arguments`；`id`/`name` 仅空时填充（非首片容忍）；`ToolCall` 结果填入 `ToolCall {id, name, arguments}`（`include/agenticdsl/contract/llm_protocol.h` 不改）。
聚合器失败情形（对齐 AC-7）：`finish_reason=="tool_calls"` 但聚合为空 / 缺 `id` 或 `name` / `arguments` 非法 JSON / 缺 `index` 且 `id` 与当前槽位冲突 ⇒ 聚合器返回错误 ⇒ `TurnResponse.ok=false`。

### 4.2 条件转发（3 个流包装装饰器）

需要改：`cost_tracking_decorator.h`、`compliance_decorator.h`、`rate_limit_decorator.h`。
每个包装流：
- `supports_tool_call_chunks() const override`：对 `inner_` 做 `dynamic_cast<const IToolCallChunkStream*>`，命中则返回 `inner->supports_tool_call_chunks()`，否则 `false`；
- `next_chunk() override`：转发到 `inner_`（仅在 `supports_tool_call_chunks()==true` 时可调用，否则契约违约）；
- 此外仍继承 `IToolCallChunkStream`（这样最外层 `dynamic_cast` 成功），但链内查询返回 false 时运行时探测判「断链」。

`TracingDecorator`（无 `decorate_generate_stream` override）· `RoutingProvider` · `SerializingDecorator` 对流透明，不需要改。

### 4.3 能力位与判定顺序

- `src/common/llm/llm_types.h`：`ModelCapability` 追加 `ToolUseStreaming`；新增 `native_tool_streaming_capability(models)`（与 `native_tool_capability` 同构）。
- `CloudLLMAdapter` 的能力表宣告 `ToolUseStreaming`；mock / http / llama / finetune 不宣告。
- `TurnProviderAdapter` **构造期**读取并缓存能力位（`available_models()` 只调一次）。
- 判定顺序：
  1. **请求前（主判定）**：请求带 tools 且能力位 false ⇒ 直接 `generate()`（零流式请求、零额外计费）。
  2. 取流：`provider_.generate_stream()`。
  3. **运行时探测（兜底）**：`dynamic_cast<IToolCallChunkStream*>` **且** `supports_tool_call_chunks()==true`；否则视为链断 ⇒ 回落 `generate()`，**不静默丢 tool_calls**。
- 降级轴向：本 change 在「流式 vs 非流式」轴降级，不违反 ADR-0091 §二.4（该节禁的是「原生协议 vs 自由文本」轴）。
- 已知粒度限制：路由候选取自模型级能力表，物理模型未必支持流式工具 ⇒ 取流后的兜底不可省。

### 4.4 SSE 解析 / 聚合 / 尾块 / 流内错误（`cloud_adapter.cpp`）

- 解析 `delta.tool_calls[]`：`index`、`id`（仅首片）、`function.name`（通常首片，容忍非首片）、`function.arguments`（跨事件分片）、`type`。
- 尾块：`[DONE]` 前只带 `choices[0].finish_reason` 的 chunk、以及只带 `usage` 的 chunk 必须处理（保留 finish_reason；usage-only 尾块不丢）。
- 流内错误：`data: {"error": ...}` ⇒ `stream->error()` 非 nullopt + `TurnResponse.ok=false`。
- `!is_available()` 空流（`cloud_adapter.cpp:809-812`）不得返回 `ok=true` + 空文本。
- usage 估算覆盖 tool name + arguments 字符数（流式/非流式共用同一估算辅助）。

### 4.5 harness 侧修正（`pdk/chat_session/src/agent_harness.cpp`）

1. **取消终态映射**：在 `!resp.ok` 分支（`:541` 之后，`:519` 记 `out.turns` 之后）查 `token.stop_requested()` ⇒ 复用 `:362-370` 的 cancelled 分支（`stop_reason="cancelled"`、`harness.run.error{error_code:"Cancelled"}`）；并在 `:705` 工具执行前补一次取消检查。adapter 侧 `token.stop_requested()` 不再吞成 `ok=true`，保留 L1 `LLMError::Code::Cancelled`。
2. **截断判定前移**：`finish_reason=="length"` 判定从 `:651` 前移到 `:626`（assistant 消息构造）之前、`:601-625`（扩展决策门控）之后；实现方式 = 强制 `wants_tools=false` + `turn_calls.clear()`（与 `:613-624` 扩展改写成 respond 同型）。语义：截断轮工具不执行、assistant 消息不带 `tool_calls`、`stop_reason="length"`。流式/非流式共用该判定，两条路径各一例夹具。
3. **事件面不变**：不新增总线主题；混合轮文本增量仍逐块发 `harness.token.delta`；工具调用聚合完成后一次性进入既有流程。

### 4.6 生产接线（`examples/pdk_chat_demo/main.cpp` + `docs/guides/chat-agent-cli.md`）

- `enable_streaming` 保持默认 false；
- demo 新增显式 opt-in 开关；`ModelCapability` switch（`:1176-1182`，无 default）补 `ToolUseStreaming` 分支；
- e2e 用例必须以 `enable_streaming=true` + 带 tools 的 turn 跑通，且经过 `DSLEngine::decorate_provider` 的真实装饰链；
- 文档写清开启方式、SDK 构造方式、预算按 `max_tokens` 扣减的提示。

## 5. 实现注意（critic 第 3 轮 SHOULD_FIX / NIT 落地）

- **AC-3 守卫② c 的计费观测量**：`~TrackingStream` 丢流即按 `max_tokens` 兜底扣费，与 POST 是否到达服务端无因果 ⇒ 断言「记录式 `IBudgetController::record_llm_call` 收到 `max_tokens` 恰好 1 次」，不锁 `"stream":true` 精确值（≤1），不依赖 `cost_usd`（`CostTrackingDecorator` 对 llama/gguf/local 模型名单价为 0；`TurnResponse.usage.cost_usd` 恒 0）。测试替身可参考 `tests/test_cost_tracking_decorator.cpp:21-50` 的记录式 `IBudgetController`。
- **AC-2 夹具**：能力表过滤装饰器（剥离 `ToolUseStreaming`，保留 HTTP 计数）；不得用 `MockLLMProvider` 作夹具（无 HTTP 计数）。
- **AC-14 非空断言**：`"stream":true` 请求数 ≥ 1 且 `harness.token.delta` 计数 > 0，防「零调用方 SHIPPED」重演。
- **metis 表口径**：两件套（`dynamic_cast` + 链内查询），不是单件探测。

## 6. 发布面 / ABI

- 默认路径：`llm_types.h` 属 `PDK_HEADER_DEPS`（逐字复制文件）⇒ 改它触发 J3 漂移守卫 ⇒ 须 `scripts/sync-pdk.sh` 同步 + 独立仓 standalone 构建 + ctest + `scripts/verify_sdk_package.sh --surface/--consume`；随 `0.3.0` 发布（0.2.0 → 0.3.0）。
- 3 个被改装饰器头与新 L1 头在 SDK 安装面（`CMakeLists.txt:397-399`），但**不进** PDK 独立仓清单 ⇒ 不碰独立仓 ABI；新头被装饰器头 include 属安装树自洽。
- 不新增 ADR；若触达审稿报告 §四的三个触发条件（改签名 / 第二生产者或消费者 / 能力位运行期可切换）⇒ 须补 ADR / ADR-0091 amendment。

## 7. 测试策略（守卫映射）

| AC | 测试文件 | 关键夹具/断言 |
|---|---|---|
| AC-1 | `tests/test_toolcall_streaming_delta.cpp` | 逐 provider 能力位 + `available_models()` 调用次数 = 1 |
| AC-2 | 同上 | 能力表过滤装饰器 + HttpMockServer `stream:true`=0 / `stream:false`=1 |
| AC-3 | 同上 | ① 真实装饰链 + 混合轮；② 链中间注入不转发装饰器，断言 a/b/c/d |
| AC-4/5/6/7 | 同上 | SSE 样例集逐字相等 / 尾块 / 流内错误 / 协议完整性 |
| AC-8 | `tests/test_pdk_chat_session_toolcall_streaming.cpp` | 流式 + 非流式各一例，无悬挂 `tool_calls` |
| AC-9/11/12 | 同上 | 工具执行恰一次 / 事件时序两栏 / 取消终态 |
| AC-13 | `tests/test_toolcall_streaming_delta.cpp` | usage 估算覆盖工具参数（流式/非流式共用） |
| AC-14 | e2e（demo opt-in） | 真实装饰链 + 非空流式断言 |
| AC-15 | 既有 ctest | 非流式行为不变 |

新增 `.cpp` 后须重新 `cmake` configure（GLOB 在 configure 时求值，见 `tests/AGENTS.md` §4）。

## 8. 风险与残余代价

- 断链兜底路径会留下 1 次 `"stream":true` 请求 + `max_tokens` 兜底扣费（本 change 只保证不静默丢 tool_calls；消除需 lazy-start 后续单）；
- 流式下预算仍按 `max_tokens` 扣减（既有口径，登记为已知代价，AC-14 文档提示下游）；
- `ComplianceStream::completion_hash` 只累计文本，工具参数不进合规哈希（既有洞，记录在案）；
- 路由场景能力位为模型级投影，取流后兜底不可省。
