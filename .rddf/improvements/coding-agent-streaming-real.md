# coding-agent-streaming-real

**优先级**: 🟠 P1 | **来源**: 接管 `adr-0072-d1-stream-v2-true-streaming` + `fix-stream-handle-utf8-chunk-boundary` + `fix-stream-handle-sink-lifecycle`
**阶段**: pi-alignment P2（2.3） | **分类**: llm-runtime | **类型**: feature + bugfix
**主题**: 真增量流式（网络层 delta）、UTF-8 安全切分、sink 生命周期
**Baseline items**: （无；Pi 的流式行为未单列 70 条，不计覆盖率）

## Status: 🔴 OPEN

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
