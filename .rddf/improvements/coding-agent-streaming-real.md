# coding-agent-streaming-real

**优先级**: 🟠 P1 | **来源**: 接管 `adr-0072-d1-stream-v2-true-streaming` + `fix-stream-handle-utf8-chunk-boundary` + `fix-stream-handle-sink-lifecycle`
**阶段**: pi-alignment P2（2.3） | **分类**: llm-runtime | **类型**: feature + bugfix
**主题**: 真增量流式（网络层 delta）、UTF-8 安全切分、sink 生命周期
**Baseline items**: （无；Pi 的流式行为未单列 70 条，不计覆盖率）

## Status: ✅ SHIPPED（2026-12-01，接管 3 个既有提案）

**Ship evidence**（2026-12-01，Pi 对齐 Phase 2.3）：

- ✅ **provider 层真增量**：`CloudStreamingGenerationStream` —— httplib `ContentReceiver` 在字节到达时
  喂 `SSEDecoder`；请求在 worker 线程上，`next()` 从 mutex+cv 缓冲取。`generate_stream` 不再
  `do_post` 下全文。取消先置 `cancel_` 再 join；非 2xx 以 `error()` 暴露（不再静默空流）。
  守卫 `tests/test_streaming_real_delta.cpp`（4 例 / 16 assertions）：
  **首 delta < 总时长 30%** / CJK 跨网络分片不乱码 / 取消 < 200ms / 500 → `ServerError`。
- ✅ **UTF-8 码点边界切片**（接管 `fix-stream-handle-utf8-chunk-boundary`）：
  `include/agenticdsl/stream/utf8_chunk.h`；`node_executor` 两处切片改用。
  守卫 `tests/test_utf8_chunk.cpp`（8 例 / 71 assertions）。
- ✅ **sink 所有权契约**（接管 `fix-stream-handle-sink-lifecycle`）：roadmap 原文是
  「`shared_ptr` **或**明确 owner」，取后者 —— `set_stream_sink` 注释写死不拥有/不延长/用后置空，
  并注明「出现跨执行的长生命周期消费者时改 `shared_ptr`」。**API 未改**：`set_stream_sink`
  零生产调用方（只有 `tests/test_stream_runtime.cpp` 注入栈对象），不为不存在的消费者改签名。
- ⏸ **未做**：`message_update` delta-only —— 仓库里不存在该主题，它是 `--mode json`
  （Phase 3.1 / #66）的事件面，现在造会是死代码。
- **不计覆盖率**：Pi 未单列流式条目。
- 归档 `openspec/changes/archive/2026-12-01-streaming-real/`。

## Why

「流式」目前是阻塞拿全文再切片回放：
- `cloud_adapter.cpp:388-399` 先 `do_post` 拿完整 body，再把 body 当 SSE 文本切。
- 节点层同样对已完成结果切块（`node_executor.cpp:279-285`）。
- 用户感知是「等完 → 突然全出」，不是「边生成边显示」。
- `kStreamChunkSize=64` 字节切片会切断 UTF-8 多字节字符（CJK/emoji 乱码）。
- `NodeExecutor` 持有 `stream_sink_` raw pointer，owner 未定义（UAF 风险）。

三个问题同源（同一条流式链路），合并成一个工作流，避免三份半成品。

## What Changes

1. provider 层真实增量：HTTP 响应逐块读取，解析 SSE `delta`，回调/事件推送；中止时立即停止读取。
2. `message_update` delta-only 事件（text / thinking / toolcall 参数增量）。
3. UTF-8 安全切分：按码点边界（必要时用增量解码器），不允许出现半字符。
4. sink 生命周期：`shared_ptr` 或明确 owner 契约；`set_stream_sink` 文档化「调用方保证存活」或改为持有。
5. 首 token 延迟可观测（`first_chunk_ms` 指标）。

## Acceptance Criteria

- [ ] 同一 prompt：首 token 到达时间 < 完整响应时间的 30%。
- [ ] CJK + emoji 混合输出 100 次无乱码（逐字节校验 UTF-8）。
- [ ] 中止后 provider 连接关闭，无后台读取线程残留。
- [ ] TSan 0 warning（含 sink 析构与回调并发）。
- [ ] 非流式调用路径行为不变（回归）。

## Capabilities

- 真实流式 UX（coding agent 的体感基线）。
- 后续 JSON/RPC 事件流的前提。

## Impact

- **改动面**：`src/common/llm/cloud_adapter.*`、`src/common/llm/tracing_decorator.*`、`src/modules/executor/node_executor.*`、`src/core/stream_handle.*`。
- **接管关系**：上述 3 个既有提案标 `SUPERSEDED by coding-agent-streaming-real`，保留原文作证据。
- **估时**：5 天。
- **依赖**：`coding-agent-turn-loop`（事件宿主）。
