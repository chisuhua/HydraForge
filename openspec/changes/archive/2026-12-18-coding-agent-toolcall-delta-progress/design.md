# coding-agent-toolcall-delta-progress — Design

> 对应 proposal：`openspec/changes/coding-agent-toolcall-delta-progress/proposal.md`
> 上游前置单：`coding-agent-toolcall-streaming`（2026-12-17 SHIPPED，commit `9acb2a7d`；审稿报告 `.rddf/reviews/coding-agent-toolcall-streaming.md` §四 D1）
> 字段级需求来源：AgentForge issue #3（2026-12-17 回复，见 `.rddf/improvements/coding-agent-toolcall-delta-progress.md`「触发记录」）

## 1. 目标与边界

**目标**：纯工具轮（模型只产 `tool_calls`、`delta.content` 为空）在**参数生成期**也能给出可见进度 ——
新增总线主题 `harness.tool_call.delta`，**片段到达即发**（实时），payload 按 AgentForge 字段级需求最小集。

**范围内**：
- L1 私有「实时片段监听」接口 + `CloudStreamingGenerationStream` 实现 + 3 个流包装装饰器条件转发；
- L3 可选回调接口（新 contract 头，**不进** `PDK_CONTRACT_DEPS`）供 harness 注册工具片段回调；
- `TurnProviderAdapter` 在聚合的同时把片段实时转成 `ToolCallDelta` 回调（过滤空片段）；
- harness 发 `harness.tool_call.delta` 总线事件（时序 / payload / 生命周期）；
- ADR-0068 附录 A 登记 + `docs/guides/chat-agent-cli.md` 协议行；
- 新增守卫测试（provider/adapter 层 + harness 层）。

**明确不做**（继承 proposal / 上游单约束）：
- 不改 `illm_turn.h`、不改 `llm_types.h` 等任何发布面头 ⇒ **无 minor bump、无三仓同步**（AC-S8 / AC-F3）；
- 不往 `IToolCallChunkStream` 加方法（WS3 硬约束 3）；
- 不改工具执行时机 / `out.tool_calls` 聚合语义；不新增「终止事件」（沿用既有终态事件）；
- 不做 worker 线程直接 emit（回调只在**调用 `next()` 的线程**上同步触发）；
- 不修「流式按 `max_tokens` 扣预算」的既有口径；不做 lazy-start。

## 2. 关键决策

### D1 — 事件 / 载体：总线主题 `harness.tool_call.delta`

AgentForge issue #3 明确选定：**总线主题**（新注册 ADR-0068 附录 A），非扩展事件、非 L3 回调改动。
命名合 ADR-0068 §决策 5 / ADR-0046 的 `<domain>.<entity>.<verb>` 三段式（先例 `harness.token.delta`）。

**payload（最小集，来源 AgentForge issue #3）**：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `turn` | int | 是 | 轮次号（与 `harness.token.delta` 同口径） |
| `index` | int | 是 | tool_call 槽位索引（**不是** token delta 的序号） |
| `arguments_delta` | string | 是 | **原始 arguments 片段**（不聚合、不重组；可空串） |
| `tool_call_id` | string | 否 | 与 `tool.execution.start/end` 同值配对键；空则省略键 |
| `name` | string | 否 | 工具名（首片给一次即可）；空则省略键 |

- `session_id` 由 harness `emit()` helper 注入（惯例，与所有 harness 事件一致）。
- **不含** `seq` / `tokens` / `usage` / `timestamp` / 累计全文（AgentForge 明确不要；wire 层自有 `seq`/`ts_ms`）。
- **空片段过滤**：`arguments_delta` 空 **且** `name` 空 **且** `tool_call_id` 空 ⇒ **不发**；
  首片仅带 `name`/`id` 而 `arguments_delta` 为空串时**照发**（否则 `name` 永远到不了消费方），
  并在 ADR-0068 附录 A 登记行 + `chat-agent-cli.md` 写明「消费方应忽略空 `arguments_delta`」。

### D2 — 实时化机制：L1 私有「实时片段监听」接口（**不改** `IToolCallChunkStream`）

**问题**（metis 提出的结构性障碍）：`CloudStreamingGenerationStream::next_chunk()` 在队列空时返回 `nullopt`，
与「没有更多片段」同形；且 `next()` 阻塞（20ms 轮询）单线程 ⇒ 适配器无法在 `next()` 等待期间靠轮询拿到实时片段。
现实现把 `next_chunk()` 的排空放在文本循环**之后** ⇒ 纯工具轮所有片段都在流结束后才被消费（= 事后回放）。

**选项与结论**：

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. 新 L1 私有监听接口（注册回调，chunk 入队时同步回调）** | ✅ **采纳** | 不改既有 SPI 方法集；回调在调用 `next()` 的线程上触发 ⇒ 满足「不得 worker 线程 emit」；未注册监听者行为逐字不变 |
| B. `next()` 返回空串作为 wakeup 信号 | ❌ | 改 `IGenerationStream::next()` 的语义 ⇒ 影响所有消费者（`stream_to_bus` 会多发空 token 事件；`loop_agent` 同样收到空串） |
| C. 给 `IToolCallChunkStream` 加方法（如 `next_chunk_blocking`） | ❌ | 违反上游单 WS3 硬约束 3（禁止直接往 SPI 上加方法）；且会改 `IToolCallChunkStream` 的 vtable |
| D. 改 `CloudStreamingGenerationStream::next()` 让它在有 chunk 时提前返回 | ❌ | 同 B：改公共语义，波及无 tools 消费者与既有测试 |

**接口定义（`src/common/llm/tool_call_stream.h`，L1 私有）**：

```cpp
/// 实时片段监听（L1 私有可选接口；与 `IToolCallChunkStream` 分开 —— 不改它的方法集）。
/// 两件套：supports_tool_call_chunk_listener() 做链内能力查询（装饰器向下递归转发）；
///         set_tool_call_chunk_listener() 注册回调（空 function = 取消）。
class IToolCallChunkStreamListener {
 public:
  virtual ~IToolCallChunkStreamListener() = default;
  virtual bool supports_tool_call_chunk_listener() const = 0;
  /// 回调在**调用 next() 的线程**上同步触发（不是 worker 线程）。
  virtual void set_tool_call_chunk_listener(
      std::function<void(const ToolCallChunk&)> listener) = 0;
};
```

**实现要点**：
- `CloudStreamingGenerationStream` 实现该接口；在 `next()` 的 SSE 事件处理里，`process_event` 每产出一个
  `ToolCallChunk` 先收集到局部向量，**释放 `mu_` 之后**再回调监听者（不得持锁调用外部回调 ⇒ 防重入死锁）。
- 既有 `tool_chunks_` 队列**保持不变**（拉取式 `next_chunk()` 消费者仍可用）；监听者与队列并存。
- 3 个流包装装饰器（`TrackingStream` / `ComplianceStream` / `RateLimitStream`）实现该接口并**条件转发**
  （`dynamic_cast<IToolCallChunkStreamListener*>(inner_)`，失败则 no-op）—— 与它们的 chunk SPI 转发同型；
  `supports_tool_call_chunk_listener()` **向下递归**（内层非 listener ⇒ false，与 `supports_tool_call_chunks()` 同型）。
- 回调可能抛异常 ⇒ `next()` 捕获并转 `error()` 不使流崩（设计约束；守卫测试可不覆盖）。

**适配器侧**（`TurnProviderAdapter::generate_stream`）：
- 在既有探测（`IToolCallChunkStream` 两件套）通过后，对 `dynamic_cast<IToolCallChunkStreamListener*>(stream.get())`
  **再做链内能力查询** `supports_tool_call_chunk_listener()`（两件套；只看外层 `dynamic_cast` 会被
  恒继承 listener 接口的装饰器骗过）：
  - 命中（非空且能力查询为真）⇒ 注册监听回调：`aggregator.apply_chunk(chunk)` + 若 `tool_call_delta_cb_`
    有值则转换并调用；流循环结束后**不再**排空 `next_chunk()`（否则重复喂聚合器）；返回前 RAII 注销回调。
  - 未命中（旧 stream / 测试假流 / 装饰器内层不支持）⇒ 维持既有「循环后排空 `next_chunk()`」路径（兼容）。
- 监听只对**带 tools 的请求**注册（`!request.tools.empty()`，与探测同条件）⇒ 无 tools 轮零事件（AC-S2）。
- 空片段过滤（D1）在适配器侧做（L1 知道原始 `ToolCallChunk` 字段）：`arguments.empty() && name.empty() && id.empty()` 跳过。

### D3 — harness ↔ provider 传递：新可选 contract 接口（**不动 `illm_turn.h`**）

**约束**：`ITurnProvider::generate_stream` 的 `TurnStreamCallback` 是 `void(const std::string&)`（仅文本）；
`illm_turn.h` ∈ `PDK_CONTRACT_DEPS` ⇒ 改签名 = 发布面不兼容（AgentForge 明确不想动）。

**采纳**：新增**独立可选接口**头 `include/agenticdsl/contract/iturn_provider_tool_call_delta.h`
（**不进 `PDK_CONTRACT_DEPS`** —— 清单保持 17 头，先例 `itool_registry_streaming.h`，作者 2026-12-11 裁决 Q2① 的同一形态）：

```cpp
namespace agenticdsl {
struct ToolCallDelta {
  int index = 0;
  std::string arguments_delta;
  std::string tool_call_id;   // 可空
  std::string name;           // 可空
};
using ToolCallDeltaCallback = std::function<void(const ToolCallDelta&)>;

class ITurnProviderToolCallDelta {   // 可选实现（dynamic_cast 探测；未实现 ⇒ 零行为变化）
 public:
  virtual ~ITurnProviderToolCallDelta() = default;
  /// 注册回调（空 function = 取消）；回调在调用 generate_stream 的线程上同步触发。
  virtual void set_tool_call_delta_callback(ToolCallDeltaCallback cb) = 0;
};
}
```

- `TurnProviderAdapter` 实现 `ITurnProvider` + `ITurnProviderToolCallDelta`（多继承；不改 `ITurnProvider` 的 vtable）。
- harness 在调用 `generate_stream` **之前** 探测并注册、调用结束后**清除**（避免悬垂捕获）—— 用 RAII guard；
- 既有 `ITurnProvider` 实现者（测试 stub 等）不实现该接口 ⇒ `dynamic_cast` 为 null ⇒ 零行为变化。

### D4 — harness 发射（`pdk/chat_session/src/agent_harness.cpp`）

- 在既有 `harness.token.delta` 的 `on_delta` 代码块同一位置：探测 `ITurnProviderToolCallDelta`；
  回调内 `emit(bus_, "harness.tool_call.delta", payload, session_id)`（与 token delta 同一 `emit` helper）。
- payload 映射：`turn`（当前轮次变量）、`index`、`arguments_delta`，可选 `tool_call_id` / `name`（空则省略键）。
- 时序天然满足 AC-F2：该回调在 `generate_stream()` 内同步触发 ⇒ 早于 `harness.turn.decision`（`:601`）、
  `harness.turn.end` / `harness.run.done` / `harness.run.error`；混合轮可与 `harness.token.delta` 交错。
- 不新增终止事件；取消 / 流中 error / 聚合失败走既有终态事件（`harness.run.error` / `harness.turn.end`）。
- 半参数不得以完整 `tool_call` 形式出现 —— 既有聚合器 + `ok=false` 路径不变。

### D5 — 文档登记

- `docs/adr/adr-0068-event-emission-contract.md` 附录 A 新增一行 `harness.tool_call.delta`
  （Owner = harness (L4 内部结构)；强制发射点 = provider 流式 tool_call 片段（`ITurnProviderToolCallDelta` 回调）；
  Payload 必填 `turn`、`index`、`arguments_delta`（可选 `tool_call_id` / `name`；`session_id` 由 emit 注入）；
  状态 ✅ 2026-12-17，`coding-agent-toolcall-delta-progress`，**仅流式 provider + 带 tools 轮才发**；
  **不属**扩展事件目录）。
- `docs/guides/chat-agent-cli.md`：`--mode json` 的事件说明段补 `harness.tool_call.delta` 一行
  （明示消费方忽略空 `arguments_delta`；进度≠决策）。
- `docs/specs/extension-events.md`：不增条目（该主题**不属**扩展事件目录）—— 在 ADR 行与設計明示即可。
- **不**新增 ADR（本单为既有 `harness.token.delta` 的对称扩展；ADR-0068 附录 A 登记本身即契约记录）。

## 3. 架构速览

```
CloudStreamingGenerationStream (SSE)
  ├─ IToolCallChunkStream（既有：next_chunk 拉取两件套）
  └─ IToolCallChunkStreamListener（新：set_tool_call_chunk_listener 实时回调）
        │  装饰链（Tracking/Compliance/RateLimit 条件转发 listener）
        ▼
TurnProviderAdapter（ITurnProvider + ITurnProviderToolCallDelta）
  ├─ 探测（caps + supports_tool_call_chunks，既有）
  ├─ listener 命中 ⇒ 每 chunk：aggregator.apply_chunk + 空过滤 ⇒ tool_call_delta_cb_(ToolCallDelta)
  └─ 循环后 aggregator.finish() → out.tool_calls（既有语义不变）
        ▼
AgentHarness（agent_harness.cpp）
  ├─ set_tool_call_delta_callback(...)  → 回调内 emit(bus_, "harness.tool_call.delta", {turn,index,arguments_delta,...})
  └─ 既有：harness.token.delta / turn.decision / turn.end / run.done / run.error
```

## 4. 边界与不变量

- **零事件路径（AC-S2）**：`enable_streaming=false` · 无 tools 轮 · 纯文本轮 · 非流式 `generate()` ·
  能力位 false 回落 · 链断回落 · free-text 工具解析路径 —— 全部 0 条 `harness.tool_call.delta`。
- **顺序不变量（AC-F2）**：全部 `harness.tool_call.delta` 事件出现在 `harness.turn.decision` 之前；
  混合轮可与 `harness.token.delta` 任意交错（到达顺序即发射顺序）。
- **按槽归属（AC-F4）**：`index` 缺省按 0（`has_index=false` 沿用 cloud 解析的默认）；多 index 交错按各自 `index` 归属；
  聚合器冲突判定不变（`aggregator.apply_chunk` 逻辑不动）。
- **不改 `out.tool_calls`（AC-S3b）**：与同一请求非流式 `generate()` 输出逐字段相等。
- **发布面（AC-S8）**：不改任何 `PDK_CONTRACT_DEPS` / `PDK_HEADER_DEPS` 内头 ⇒ `git diff` 不含它们；
  新 contract 头不入任何发布清单。

## 5. 测试策略（AC 映射）

| AC | 测试文件 | 关键夹具/断言 |
|---|---|---|
| AC-S1 实时性 | `tests/test_toolcall_delta_progress.cpp` + `tests/test_pdk_chat_session_toolcall_delta.cpp` | HttpMockServer 分批 SSE（每片 delay 50ms，≥6 片）⇒ 首事件 `total_ms - first_ms > 3*50`（绝对裕量，事后回放判红）；harness 层同判 |
| AC-S2 零事件路径 | 两测试文件 | 6 条路径各断言订阅计数 = 0（对齐 `test_pdk_chat_session_token_streaming` 非流式 delta 计数断言） |
| AC-S3 语义不变 | 同上 | (a) bus 订阅回调里断言 `tool_calls.load()==0`（decision 前未执行）；(b) `out.tool_calls` vs `generate()` 逐字段相等；(c) 既有 `test_pdk_chat_session_toolcall_streaming` 全绿 |
| AC-S4 终态 | `tests/test_toolcall_delta_progress.cpp` | 聚合失败 / 流中 error / 取消三路径：有进度事件后必有既有终态（`run.error` 或 `ok=false`），半参数不出现为完整 tool_call |
| AC-S5 截断 | `tests/test_pdk_chat_session_toolcall_delta.cpp` | `finish_reason=length` + 部分 tool_calls ⇒ 工具不执行、无悬挂；进度事件后可判终态 |
| AC-S6 extension 门控 | 同上（fake provider + extension registry 改写 respond） | 进度事件存在 ≠ 工具执行；断言工具不执行 + 事件存在 |
| AC-S7 文档 | —（grep 守卫可脚本化） | ADR-0068 附录 A 含 `harness.tool_call.delta` 行；`chat-agent-cli.md` 提及；`docs/specs/extension-events.md` 不含该主题 |
| AC-S8 发布面 | — | `git diff` 不含 `PDK_CONTRACT_DEPS`/`PDK_HEADER_DEPS` 内头；`tools/check_pdk_closure.py` 仍绿 |
| AC-F1 payload | `tests/test_toolcall_delta_progress.cpp` | 断言字段集：必填 `turn/index/arguments_delta`；无 `seq/tokens/usage/timestamp`；`tool_call_id`/`name` 空则键缺席 |
| AC-F2 时序 | harness 测试 | 记录 bus 事件序：`tool_call.delta` 全在 `turn.decision` 前、在 `turn.end`/`run.done`/`run.error` 前；混合轮交错 |
| AC-F3 载体 | 同上 | 订阅 `harness.tool_call.delta` 总线事件；不订阅扩展事件；`git diff` 不含 `illm_turn.h` |
| AC-F4 多槽归属 | `tests/test_toolcall_delta_progress.cpp` | index 0,1,0,1 交错 SSE ⇒ (index, arguments_delta) 序列与期望一致；空 arguments 过滤（首片 name/id 例外） |

## 6. 风险与残余代价

- 新 listener 接口与 L3 可选接口都是**新增**（非改既有签名）⇒ 既有实现者/测试 stub 零行为变化；
- 回调在 harness 线程（`next()` 调用线程）同步触发 ⇒ 若订阅方在总线回调里做重活会拖慢流读取（既有总线语义，同 `harness.token.delta`）；
- 若 stream 未实现 listener 接口（未来其它 provider 实现 `IToolCallChunkStream`）⇒ 退回既有「循环后排空」路径 ⇒ 无实时进度但聚合仍正确（graceful）；
- AgentForge 阶段 1 headless 暂不消费流式（阶段 4 才消费）⇒ 存在「已具备但无消费者」窗口；AC 用夹具真解析事件（AC-F1/F4）防「零调用方 SHIPPED」重演。
