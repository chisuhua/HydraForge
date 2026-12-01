# Design — Phase 2.3 真实流式

> 关联：roadmap §四 2.3 · 提案 `coding-agent-streaming-real` · 接管
> `adr-0072-d1-stream-v2-true-streaming` / `fix-stream-handle-utf8-chunk-boundary` / `fix-stream-handle-sink-lifecycle`。

## 一、为什么必须引入 worker 线程

`IGenerationStream::next()` 是 **pull** 语义（调用方问「下一段」），而 httplib 的同步
`Client::Post` 会在**调用线程**里阻塞到响应读完。

- 若在 `next()` 里直接发请求 ⇒ 第一次 `next()` 就要等全文 ⇒ 与今天的「假流式」无差别。
- 所以请求必须跑在 **worker 线程**，`next()` 只从共享缓冲取数据。这是本设计的核心取舍：
  **用一条线程换真正的边到边**。

代价：多一个线程 + 一次 join。收益：首 token 延迟从「全文时长」降到「首个网络分片」。

## 二、数据通路

```
[worker thread]                                  [consumer thread]
httplib::Client::Post(..., ContentReceiver)  →  pending_ (mutex 保护)
       每个网络分片调用 receiver：               ↓
       pending_ += bytes; cv.notify()    next(): 取走 pending_ → decoder_->feed()
                                                  decoder_->next() → SSE 事件
                                                  → choices[0].delta.content → 返回
```

- **`SSEDecoder` 只在 consumer 线程使用**（`feed` 与 `next` 都不跨线程）⇒ 无需给解码器加锁。
- `pending_` 是唯一跨线程共享的可变数据，全部在 `mu_` 下访问。
- `next()` 用 `cv_.wait_for(20ms)` **轮询** `stop_token`：`stop_token` 不参与 cv 的谓词，
  而取消必须及时响应 ⇒ 20ms 的轮询粒度是「可感知地即时」与「不忙等」之间的折中。

## 三、决策

### D1 取消：先置 `cancel_` 再 `join`（顺序不可反）

```cpp
~CloudStreamingGenerationStream() {
  cancel_.store(true);   // ① 先取消
  cv_.notify_all();
  if (worker_.joinable()) worker_.join();  // ② 再等 worker 退出
}
```

receiver 每次被调用都检查 `cancel_`，返回 `false` ⇒ httplib 中止读取 ⇒ worker 退出 ⇒ join 返回。

⚠️ 反序（先 join 再取消）会等满 read timeout —— 与 `fix-timer-service-destructor-hang`
（2026-11-29）同族的坑：**「通知」必须发生在「等待」之前**。

残余风险（显式承认）：若服务端在取消后一个字节都不再发，worker 会阻塞到 read timeout。
这是 httplib 同步 API 的固有边界，已记录为已知限制。

### D2 流式路径**不重试**

非流式路径的 `do_post` 有指数退避重试。流式不能照搬：**一旦已经吐出过 delta**，
重放会让消费端收到重复内容（而且无法回滚已展示的文本）。

⇒ 流式失败一律以 `error()` 暴露给调用方，由它决定是否重开一个 run。

### D3 非 2xx：按状态码映射，不再「静默空流」

旧实现把错误包成 `{"error":{"message":...}}` 当成**普通 body** 交给 SSE 解析器
⇒ 解析不出 delta ⇒ 消费端看到的是一个**没有任何错误信息的空流**。

新实现：worker 在 `Post` 返回后检查 `status`，非 2xx 就设置 `err_`；
`next()` 在数据耗尽后返回 `nullopt`，`error()` 给出错误码。

⚠️ 流式路径**拿不到 body**（已被 receiver 消费）⇒ 错误消息只有 `HTTP <status>`，
无法像 `map_http_error` 那样提取服务端的 `error.message`。这是可接受的降级（已注释）。

### D4 UTF-8：按**码点**切，而不是按字节

```cpp
utf8_chunks(text, max_bytes)  // 每块 <= max_bytes 且块尾必在码点边界
```

- 单码点长度 > `max_bytes` 时（`max_bytes < 4`）该块允许超限 —— 否则永远推进不了。
- 非法/截断字节按 **1 字节**推进：不吞掉后续合法文本，也不抛异常
  （流式路径遇到上游脏数据应尽量继续）。

**为什么不在传输层做**：网络分片本来就可能在码点中间断开，但 SSE 是**行**协议 ——
`SSEDecoder` 会缓冲到完整一行才产出事件，所以传输层天然安全。
真正会切断码点的是 `node_executor` 的**下游回放切片**（`kStreamChunkSize = 64`），
那才是本决策的作用点。

### D5 sink 生命周期：本批只写死契约，不改签名

`set_stream_sink(IStreamHandle*)` 是 raw pointer 且**零生产调用方**。
改成 `shared_ptr` 会为一群不存在的消费者改 API（YAGNI）。本批在头文件写下：
不拥有 / 不延长 / 调用方保证存活 / 用后置空，并注明「将来有跨执行消费者时改 `shared_ptr`」。

## 四、测试设计

### `tests/test_utf8_chunk.cpp`（8 例 / 71 assertions）

码点长度识别（ASCII/2/3/4 字节、截断、非法前导）· ASCII 切片 · CJK 不切码点 · emoji+CJK 混排 ·
`max_bytes=1` 的单码点推进 · 非法字节不吞文本 · 空输入与 `max_bytes=0`。

**关键断言**：`join(chunks) == 原文`（逐字节）+ 每块 `ends_on_boundary()`。

> ⚠️ 写测试时踩过的坑：不能用「最后一个字节不是续字节」判断块尾是否在边界 ——
> 多字节码点的**最后一个字节本身就是续字节**（`10xxxxxx`）。必须从头按码点长度铺一遍。

### `tests/test_streaming_real_delta.cpp`（4 例 / 16 assertions）

用 `HttpMockServer` 的 **chunked content provider** 制造「分批、带延迟」的响应（确定性，不依赖真 LLM）：

| 用例 | 判据 |
|------|------|
| 首 delta 延迟 | 8 个 delta + `[DONE]`，每批 50ms ⇒ `total > 300ms` 且 `first < total × 0.3` |
| CJK 跨分片 | 事件从「中」的**码点中间**切开 ⇒ 拼回等于原文 |
| 取消 | `stop_token` 已请求 ⇒ `next()` 立即 `nullopt` + `is_active()==false`（< 200ms） |
| 非 2xx | 500 ⇒ `next()` 空 + `error().code == ServerError` |

## 五、风险

| 风险 | 缓解 |
|------|------|
| worker 线程泄漏 / 析构卡住 | D1 的取消先于 join；测试覆盖取消路径；析构必 join |
| 数据竞争 | `pending_`/`finished_`/`err_`/`active_` 全在 `mu_` 下；`cancel_` 是 atomic；解码器单线程 |
| 延迟判据在 CI 抖动下假红 | 阈值取 30%（不是 20%）；总时长下限 300ms 保证分母足够大 |
| 行为回归（非流式路径） | `generate()` 与 `do_post` 一字未改；全量 ctest 零退化 |
