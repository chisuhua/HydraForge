# coding-agent-toolcall-delta-progress — 架构面审稿报告

- **审稿者**：critic（subagent，`review_profile: build, arch`）
- **审稿轮次**：2 / 2（第 1 轮 REJECT → 修 BLOCKER → commit `c7e9267f` → 第 2 轮 APPROVE）
- **最终结论**：APPROVE（`mergeable: yes`；`scope_exceeded: true`）

## 第 1 轮（commit `57cd99d1`）— REJECT

- 根因：L1 实时化机制的能力探测做在**外层 `dynamic_cast` 单件**上，而能力实际住在装饰链最内层。
  3 个装饰流恒继承 `IToolCallChunkStreamListener`、内层不支持时 `set_tool_call_chunk_listener` 静默 no-op；
  `TurnProviderAdapter` 仅凭外层 cast 置 `used_listener=true` ⇒ 跳过排空路径 ⇒ `out.tool_calls` 为空（静默丢工具调用），
  与 design.md §6「未命中 ⇒ 回退排空 ⇒ 聚合仍正确（graceful）」直接矛盾，且同类缺陷在
  `coding-agent-toolcall-streaming` 第 2 轮已被否决并修过（`.rddf/reviews/coding-agent-toolcall-streaming.md:326`）。

### BLOCKER（1）
- `src/common/llm/turn_provider_adapter.cpp` + 3 装饰器：链内能力探测失效 ⇒ 静默丢 `tool_calls`。

### SHOULD_FIX（3，本轮一并修复）
1. listener 注册后未注销（回调按引用捕获栈上 `aggregator`）→ 返回前 RAII 注销。
2. L3 可选接口缺生命周期/并发/可重入契约声明 → 补注释。
3. ADR-0068 行 + `chat-agent-cli.md` 未写实际前置条件（provider 须实现 `ITurnProviderToolCallDelta`）→ 补写。

### 已排除的替代方案（非 finding）
- 往 `IToolCallChunkStream` 加方法（违反上游 WS3 硬约束 3）；新 L3 头进 `PDK_CONTRACT_DEPS`（与 AgentForge 诉求冲突）；
  worker 线程 emit / `next()` 返空串 wakeup / `next_chunk_blocking`（均正确否决）。
- 静态核对：`PDK_CONTRACT_DEPS`(17) / `PDK_EXTRA_PUBLIC_HEADERS`(5) / `PDK_HEADER_DEPS`(6) 均不含新头 ⇒ 无 minor bump / 无三仓同步成立。

## 第 2 轮（commit `c7e9267f`）— APPROVE

- 修复：`IToolCallChunkStreamListener` 升为两件套（`supports_tool_call_chunk_listener()` + `set_tool_call_chunk_listener()`，
  同 `IToolCallChunkStream` 先例）；3 装饰流向下递归转发；cloud 叶子返回 true；适配器改「cast 非空 **且** 链内查询为真」；
  `ListenerGuard` 注销；新增修复前必红夹具 `CostTrackingDecorator(NonListenerProvider)`。
- 闭合核对：①–⑨ 逐条通过；新 diff 无新 BLOCKER；发布面/编译/递归终止/锁序均无问题。
- 最终：**APPROVE，mergeable: yes**。

### NITS（记 backlog，不返工 / `scope_exceeded`）
- harness `emit()` 把 `session_id` 放 args（ADR-0068 §决策 4 要求 meta）—— 沿用既有 helper，非本单引入。
- `test_pdk_chat_session_token_streaming` 在 `-j4` 下偶发时序抖动（属上一单资产，本 diff 未触及；单跑通过，全量复跑 381 passed）。

### 可选后续（未实施）
- 给 `ComplianceDecorator` / `RateLimitDecorator` 各补一次 `NonListenerProvider` 包裹夹具（当前仅覆盖 `CostTrackingDecorator`）。
