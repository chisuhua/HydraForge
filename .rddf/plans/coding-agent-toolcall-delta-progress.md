# coding-agent-toolcall-delta-progress Implementation Plan

> **For agentic workers:** Implement this plan task-by-task, following the TDD 5-step structure below. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 纯工具轮在参数生成期间把 tool_call 片段以 `harness.tool_call.delta` 总线事件实时暴露给消费方（固定字段 `.rddf` 来源：AgentForge issue #3），且不改变聚合 / 工具执行语义 / 发布面。

**Architecture:** L1 私有 `IToolCallChunkStreamListener`（`next()` 线程同步回调，释放 `mu_` 后回调）→ 3 个流包装装饰器条件转发 → `TurnProviderAdapter`（新增 L3 可选接口 `ITurnProviderToolCallDelta`，不进 `PDK_CONTRACT_DEPS`）→ harness 发总线事件 `harness.tool_call.delta`（RAII 注册/清除回调）。

**Tech Stack:** C++20, Catch2 v3, nlohmann/json, `httplib` (tests `HttpMockServer` + `set_chunked_content_provider`), `agenticdsl::IInteractionBus` / `InMemoryBus`, `EventBuilder`.

---

## File Structure

### Production Code

| File | Responsibility |
|---|---|
| `src/common/llm/tool_call_stream.h` | 新增 `IToolCallChunkStreamListener`（`set_tool_call_chunk_listener`，含 `<functional>`） |
| `src/common/llm/cloud_adapter.cpp` | `CloudStreamingGenerationStream` 实现 listener：收集片段→释放锁后回调；异常转 `error()` |
| `src/common/llm/cost_tracking_decorator.h` | `TrackingStream` 继承 listener 并条件转发 |
| `src/common/llm/compliance_decorator.h` | `ComplianceStream` 继承 listener 并条件转发 |
| `src/common/llm/rate_limit_decorator.h` | `RateLimitStream` 继承 listener 并条件转发 |
| `include/agenticdsl/contract/iturn_provider_tool_call_delta.h` | 新 L3 可选接口 `ToolCallDelta` / `ToolCallDeltaCallback` / `ITurnProviderToolCallDelta`（不进 `PDK_CONTRACT_DEPS`） |
| `src/common/llm/turn_provider_adapter.h` | 继承 `ITurnProviderToolCallDelta` + 成员 `tool_call_delta_cb_` |
| `src/common/llm/turn_provider_adapter.cpp` | 注册 listener：聚合 + 空片段过滤 + 回调；listener 未命中回退既有排空路径 |
| `pdk/chat_session/src/agent_harness.cpp` | 探测并注册 `ToolCallDelta` 回调（RAII 清除），发 `harness.tool_call.delta` |
| `docs/adr/adr-0068-event-emission-contract.md` | 附录 A 新增 `harness.tool_call.delta` 登记行 |
| `docs/guides/chat-agent-cli.md` | 协议行补充 `harness.tool_call.delta`（消费方忽略空 `arguments_delta`） |

### Tests

| File | Responsibility |
|---|---|
| `tests/test_toolcall_delta_progress.cpp` (new) | provider/adapter/装饰器层：实时性 AC-S1、payload AC-F1、多槽 AC-F4、空片段过滤、装饰器转发、无 listener 回退、语义不变 AC-S3b、聚合失败 AC-S4 |
| `tests/test_pdk_chat_session_toolcall_delta.cpp` (new) | harness 层 + 真实链 e2e：事件时序 AC-F2、零事件路径 AC-S2、执行语义 AC-S3a、终态 AC-S4、截断 AC-S5、extension 门控 AC-S6、payload AC-F1、混合轮交错 |

---

### Task 1: L1 实时片段监听接口 + CloudStreamingGenerationStream 实现

**Files:**
- Modify: `src/common/llm/tool_call_stream.h`
- Modify: `src/common/llm/cloud_adapter.cpp` (`CloudStreamingGenerationStream`)
- Test: `tests/test_toolcall_delta_progress.cpp`

- [x] **Step 1: Write failing tests**

在 `tests/test_toolcall_delta_progress.cpp` 建 HttpMockServer 延迟分片 SSE（参考 `tests/test_streaming_real_delta.cpp` 的 `set_chunked_content_provider`）：每个 SSE 事件为一条 `delta.tool_calls` 片段（`arguments` 分片），每片 sleep 50ms、≥6 片。注册 listener 记录回调时刻与 `(index, arguments)` 序列，断言：
  - 首回调显著早于流结束（绝对裕量：`total_ms - first_ms > 3 * 50.0`）；
  - 回调收到全部片段且按到达顺序（多 index 0/1/0/1 交错）；
  - listener 为空时行为逐字不变（既有 `next()` 文本 delta / `next_chunk()` 队列仍可用）；
  - listener 抛异常 ⇒ 流以 `error()` 暴露且不崩。

- [x] **Step 2: Run test to verify it fails**

`cmake --build build-test --target test_toolcall_delta_progress -j$(nproc)` 预期编译失败（`IToolCallChunkStreamListener` 未定义）。

- [x] **Step 3: Implement**

`tool_call_stream.h` 增：

```cpp
#include <functional>
class IToolCallChunkStreamListener {
 public:
  virtual ~IToolCallChunkStreamListener() = default;
  /// 注册回调（空 function = 取消）。回调在调用 next() 的线程同步触发。
  virtual void set_tool_call_chunk_listener(
      std::function<void(const ToolCallChunk&)> listener) = 0;
};
```

`CloudStreamingGenerationStream` 增基类 `public IToolCallChunkStreamListener` 与成员 `std::function<void(const ToolCallChunk&)> chunk_listener_`（由 `mu_` 保护）：
- `set_tool_call_chunk_listener` 加锁赋值；
- `process_event(data, std::vector<ToolCallChunk>* arrived)`：把每个 chunk 同时入 `tool_chunks_` 与 `arrived`；
- `next()` 的事件循环：每个事件处理完后若 `arrived` 非空 → 在锁内拷贝 `chunk_listener_` → `lk.unlock()` → 逐个调用（try/catch）→ `lk.lock()`；回调异常置 `err_` + `active_=false` 返回 `nullopt`；随后照旧处理文本 delta。

- [x] **Step 4: Run test to verify it passes**
- [x] **Step 5: 提交前自检**（不单独 commit，随 change 一并验证；commit 由 rdd-builder P2 阶段统一处理）

---

### Task 2: 3 个流包装装饰器条件转发 listener

**Files:**
- Modify: `src/common/llm/cost_tracking_decorator.h`
- Modify: `src/common/llm/compliance_decorator.h`
- Modify: `src/common/llm/rate_limit_decorator.h`
- Test: `tests/test_toolcall_delta_progress.cpp`

- [x] **Step 1: Write failing test**

用真实装饰链（`CostTrackingDecorator` + `ComplianceDecorator` + `RateLimitDecorator` 包 `CloudLLMAdapter` 的流，或轻量假 stream）断言 listener 经三层转发收到片段；包裹一个不实现 listener 的内层 stream 时 `set_tool_call_chunk_listener` 为 no-op 不崩。

- [x] **Step 2: Run test to verify it fails**
- [x] **Step 3: Implement**

每个装饰流加基类 `public IToolCallChunkStreamListener` + 实现：

```cpp
void set_tool_call_chunk_listener(
    std::function<void(const ToolCallChunk&)> listener) override {
  auto* inner = dynamic_cast<IToolCallChunkStreamListener*>(inner_.get());
  if (inner) inner->set_tool_call_chunk_listener(std::move(listener));
}
```

- [x] **Step 4: Run test to verify it passes**

---

### Task 3: L3 可选契约 `ITurnProviderToolCallDelta`

**Files:**
- Create: `include/agenticdsl/contract/iturn_provider_tool_call_delta.h`
- Test: 由 Task 4 编译覆盖

- [x] **Step 1: Write failing test**（Task 4 的测试包含此头；先写头前跑测试会编译失败）
- [x] **Step 2: Create header**

```cpp
#pragma once
#include <functional>
#include <string>
namespace agenticdsl {
struct ToolCallDelta {
  int index = 0;
  std::string arguments_delta;
  std::string tool_call_id;  // 可空
  std::string name;          // 可空
};
using ToolCallDeltaCallback = std::function<void(const ToolCallDelta&)>;
class ITurnProviderToolCallDelta {
 public:
  virtual ~ITurnProviderToolCallDelta() = default;
  virtual void set_tool_call_delta_callback(ToolCallDeltaCallback cb) = 0;
};
}  // namespace agenticdsl
```

**不进** `PDK_CONTRACT_DEPS` / `PDK_HEADER_DEPS`，不改 `illm_turn.h`。

- [x] **Step 3: 验证** `bash tests/test_sync_pdk_contract.sh` 仍 17 头（`PDK_SYNC_DRY_RUN=1`）。

---

### Task 4: TurnProviderAdapter 实时回调 + 空片段过滤 + 回退兼容

**Files:**
- Modify: `src/common/llm/turn_provider_adapter.h`
- Modify: `src/common/llm/turn_provider_adapter.cpp`
- Test: `tests/test_toolcall_delta_progress.cpp`

- [x] **Step 1: Write failing tests**

用延迟分片 SSE + `TurnProviderAdapter`（enable_streaming=true，request 带 tools）：
  - 回调收到的 `ToolCallDelta` 序列：`arguments_delta` 为原始片段、逐槽正确；空片段（`args/name/id` 全空）不发；首片带 `id`/`name`，后续片省略为空；
  - 实时性：首个 delta 早于整轮（绝对裕量）；
  - AC-S3b：同一 SSE 的 `out.tool_calls` 与 `generate()`（非流式同内容响应）逐字段相等，且与回调不干扰；
  - 无 tools 请求不注册 listener ⇒ 零 delta 回调（但 tool_calls 聚合仍正确）；
  - 不实现 listener 的假 stream（`IGenerationStream` + `IToolCallChunkStream`）⇒ 回退既有排空路径，聚合正确、不重复 apply_chunk；
  - `enable_streaming=false` / 能力位 false 回落 ⇒ 零回调。

- [x] **Step 2: Run test to verify it fails**
- [x] **Step 3: Implement**

- `turn_provider_adapter.h`: `class TurnProviderAdapter : public ITurnProvider, public ITurnProviderToolCallDelta`；新增 `void set_tool_call_delta_callback(ToolCallDeltaCallback cb) override`（加锁或单线程直写）与成员 `ToolCallDeltaCallback tool_call_delta_cb_;`，include 新 contract 头。
- `turn_provider_adapter.cpp`: 在探测通过后、进入文本循环前：
  - `ToolCallAggregator aggregator;` `bool used_listener = false;`
  - 若 `!request.tools.empty()` 且 `auto* ls = dynamic_cast<IToolCallChunkStreamListener*>(stream.get())`：
    - `used_listener = true;`
    - 拷贝 `auto cb = tool_call_delta_cb_;`
    - `ls->set_tool_call_chunk_listener([&aggregator, cb](const ToolCallChunk& chunk) { aggregator.apply_chunk(chunk); if (!cb) return; if (chunk.arguments.empty() && chunk.name.empty() && chunk.id.empty()) return; ToolCallDelta d; d.index = chunk.has_index ? chunk.index : 0; d.arguments_delta = chunk.arguments; d.tool_call_id = chunk.id; d.name = chunk.name; cb(d); });`
  - 循环结束后：仅 `used_listener == false` 时排空 `next_chunk()` 喂 `aggregator`；随后 `aggregator.finish()` 等后续逻辑不变。

- [x] **Step 4: Run test to verify it passes**

---

### Task 5: harness 发 `harness.tool_call.delta` + RAII 注册/清除

**Files:**
- Modify: `pdk/chat_session/src/agent_harness.cpp`（`generate_stream` 调用块 ~L502-515）
- Test: `tests/test_pdk_chat_session_toolcall_delta.cpp`

- [x] **Step 1: Write failing tests**（harness 层，见 Task 7 测试清单；先覆盖 AC-F1 / AC-F2 / AC-S2/S3a）
- [x] **Step 2: Run test to verify it fails**
- [x] **Step 3: Implement**

在 `generate_stream` 块内：
```cpp
auto* delta_provider =
    dynamic_cast<agenticdsl::ITurnProviderToolCallDelta*>(provider_.get());
struct ToolCallDeltaGuard {
  agenticdsl::ITurnProviderToolCallDelta* p;
  ~ToolCallDeltaGuard() { if (p) p->set_tool_call_delta_callback(nullptr); }
} guard{delta_provider};
if (delta_provider != nullptr) {
  delta_provider->set_tool_call_delta_callback(
      [&](const agenticdsl::ToolCallDelta& d) {
        nlohmann::json payload{{"turn", turn},
                               {"index", d.index},
                               {"arguments_delta", d.arguments_delta}};
        if (!d.tool_call_id.empty()) payload["tool_call_id"] = d.tool_call_id;
        if (!d.name.empty()) payload["name"] = d.name;
        emit(bus_, "harness.tool_call.delta", std::move(payload), session_id);
      });
}
streamed = provider_->generate_stream(req, token, on_delta, resp);
```

- [x] **Step 4: Run test to verify it passes**

---

### Task 6: 文档同步（AC-S7）

**Files:**
- Modify: `docs/adr/adr-0068-event-emission-contract.md` 附录 A（`harness.token.delta` 行后新增 `harness.tool_call.delta` 行：必填 `turn`/`index`/`arguments_delta` + 注入 `session_id`；可选 `tool_call_id`/`name` 空则省略；✅ 2026-12-17；仅流式 provider + 带 tools 轮才发；不属扩展事件目录）
- Modify: `docs/guides/chat-agent-cli.md`（协议行，写明消费方应忽略空 `arguments_delta`、进度≠决策）
- 不改 `docs/specs/extension-events.md`

- [x] **Step 1: 写 grep 断言**（可放测试文件或脚本：ADR 含该主题行、guide 提及、extension-events 不含）
- [x] **Step 2: 修改文档并验证**

---

### Task 7: harness 层守卫测试补齐（AC-S1/S2/S3a/S4/S5/S6/F1/F2/F3/F4）

**Files:**
- Modify: `tests/test_pdk_chat_session_toolcall_delta.cpp`

覆盖：
- 真实链 e2e（`DSLEngine::decorate_provider` 或直接 `CloudLLMAdapter` + `TurnProviderAdapter`）+ 延迟分片 SSE：首事件绝对裕量；事件 payload 字段集（必填三项、无禁止字段、可选键空则缺）；全在 `harness.turn.decision` 之前；在 `turn.end`/`run.done` 之前；
- 混合轮：`tool_call.delta` 与 `token.delta` 交错存在（fake provider 双回调）；
- 零事件：`enable_streaming=false` / 无 tools 轮 / 纯文本轮 / 非流式 provider（`PlainTurnProvider`）/ 能力位 false 回落（`MockLLMProvider` adapter）/ 断链回落；
- AC-S3a：bus 回调里断言工具调用计数 0；结束后正常轮执行 1 次；
- AC-S4：聚合失败（冲突 id 的 chunk ⇒ `aggregator.finish()==nullopt`）、流中 error、取消：有进度事件时必有 `harness.run.error` / `turn.end` 等终态，且半参数不作为完整 `tool_calls`；
- AC-S5：`finish_reason=="length"` + 部分 `tool_calls` ⇒ 工具不执行（沿用既有 B5 语义）；
- AC-S6：扩展注册对象把 `turn.decision` 改写为 `respond` ⇒ 进度事件存在、工具不执行；
- AC-F4：多 `index` 交错 / 缺 `index`（默认 0）/ `id`·`name` 仅首片。

---

### Task 8: 全量回归 + 发布面守卫

- [x] 构建并跑新增两个测试二进制 + `test_pdk_chat_session_toolcall_streaming` + `test_pdk_chat_session_token_streaming` + `test_toolcall_streaming_delta` + `test_streaming_real_delta` + `test_cloud_stream_sse`
- [x] `bash tests/test_sync_pdk_contract.sh`（`PDK_SYNC_DRY_RUN=1`）仍 17 头；`python3 tools/check_pdk_closure.py`（按既有 std lib 用法）
- [x] `git diff` 确认不含 `PDK_CONTRACT_DEPS` / `PDK_HEADER_DEPS` 内任何头（AC-S8）
- [x] 跑 `ctest --test-dir build-test -LE must_realllm -j4` 或至少相关子集；更新 `docs/active-status.md` 的 ctest 计数（如守卫要求）
- [x] 启动 P2.5 review + P3 archive 流程
