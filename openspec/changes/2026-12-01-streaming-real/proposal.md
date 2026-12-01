# Proposal — Phase 2.3 真实流式（接管 3 个既有提案）

## Why

「流式」目前是**阻塞拿全文再切片回放**：

| 位置 | 现状 | 后果 |
|------|------|------|
| `src/common/llm/cloud_adapter.cpp::generate_stream` | 先 `do_post` 拿完整 body，再 `CloudGenerationStream` 把 body 当 SSE 文本切 | 用户感知是「等完 → 突然全出」，不是「边生成边显示」 |
| `src/common/llm/cloud_adapter.cpp:169-172`（旧注释已自陈） | 「未来可升级为 httplib ContentReceiver」 | 能力缺口是**已知**的，只是没做 |
| `src/modules/executor/node_executor.h:109` | `kStreamChunkSize = 64` **按字节**切片 | 切断 UTF-8 多字节码点 ⇒ CJK / emoji 乱码 |
| `src/modules/executor/node_executor.h:82` | `set_stream_sink(IStreamHandle*)` raw pointer，owner 未写明 | 潜在 UAF（当前无生产调用方） |

三个问题同源（同一条流式链路），合并成一个工作流，避免三份半成品。

## What Changes

1. **provider 层真增量**（`src/common/llm/cloud_adapter.{h,cpp}`）：
   新增 `CloudStreamingGenerationStream` —— 用 httplib 的 `ContentReceiver` 在**字节到达时**
   喂 `SSEDecoder`；请求跑在 worker 线程，`next()` 从共享缓冲取（mutex + cv）。
   `generate_stream` 改用它，不再走 `do_post` 下全文。
2. **取消停止上游**：`next()` 观察到 `stop_token` ⇒ 置 `cancel_` ⇒ receiver 返回 false ⇒
   httplib 中止读取；析构先置取消再 join（顺序不可反）。
3. **非 2xx 以 `error()` 暴露**：按状态码映射为 `AuthenticationError` / `RateLimited` /
   `ServerError` / `InvalidRequest`（与 `map_http_error` 的码语义一致；流式路径拿不到 body 做 message 提取，已注释说明）。
4. **UTF-8 按码点切分**（新增 `include/agenticdsl/stream/utf8_chunk.h`）：
   `utf8_chunks(s, max_bytes)` —— 每块 ≤ max_bytes 且**块尾必在码点边界**；
   `node_executor` 的两处切片改用它。
5. **sink 生命周期契约显式化**（`src/modules/executor/node_executor.h`）：
   在 `set_stream_sink` 写下所有权契约（不拥有 / 不延长 / 调用方保证存活 / 用后置空），
   并注明「若将来有跨执行的长生命周期消费者应改为 `shared_ptr`」。

## Out of Scope

| 条目 | 为什么不在本批 |
|------|----------------|
| **`message_update` delta-only 事件** | 仓库里**不存在** `message_update` 主题；它是 `--mode json`（Phase 3.1 / #66）的事件面。当前没有 JSON 接口，单独造主题会是死代码（同 #35 的 `update` 口径） |
| **sink 改 `shared_ptr`（API 变更）** | `set_stream_sink` **零生产调用方**（只有 `tests/test_stream_runtime.cpp` 注入栈对象）⇒ 改签名是为一群不存在的消费者设计。本批只把契约写死，等真有跨执行消费者（3.1 的 JSON 模式）再改 |
| **流式路径的重试** | 一旦吐过 delta，重放会产生重复内容；本批显式**不重试**（非流式路径仍有 `do_post` 的指数退避） |

## Acceptance Criteria

- [ ] 同一 mock 端点（分批、带延迟）下：**首 delta 到达时间 < 完整响应时间的 30%**。
- [ ] 网络分片切在 CJK/emoji 的**码点中间**时，拼回的文本与原文**逐字节一致**（不乱码）。
- [ ] `node_executor` 的切片每块 ≤ 64 字节且块尾落在码点边界（`utf8_chunks` 的用例覆盖）。
- [ ] 取消后 `next()` 立即返回 `nullopt`、`is_active()==false`，不等剩余批次。
- [ ] 非 2xx ⇒ `next()` 返回 `nullopt` 且 `error()` 给出对应错误码（不是静默空流）。
- [ ] 非流式路径行为不变；全量 `ctest -LE must_realllm` 零退化。
