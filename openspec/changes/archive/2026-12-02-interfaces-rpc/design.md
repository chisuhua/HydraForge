# Design — Phase 3.1 后半（interfaces-rpc）

## D1：协议形状（JSONL，三种行）

```
请求  {"id":"<任意串>", "method":"<命令>", "params":{...}}
响应  {"id":"<原样回显>", "ok":true,  "result":{...}}
      {"id":"<原样回显>", "ok":false, "error":{"code":"...","message":"..."}}
事件  {"type":"event", "topic":"...", "data":{...}, "seq":N, "ts_ms":T}
```

**判别规则**：响应行**必有 `id`**；事件行**必无 `id`** 且 `type == "event"`。
每条都带 `seq`（单调递增）+ `ts_ms`，与 `--mode json` 一致。

**为什么不复用 JSON-RPC 2.0 的 `jsonrpc`/`method`/`result`/`error` 形状**：Pi 的 RPC 是自家
「命令 + 响应/事件」平面，没有 `jsonrpc` 版本字段；引入版本字段会让消费方误以为是标准 JSON-RPC
（进而期待 `method` 通知、批量数组等我们不提供的能力）。**保持最小可用形状**。

## D2：带外 vs 排队（本 change 的唯一架构决策）

`ChatSession` **不是可重入的**：`chat()` 会读写 `Impl::messages` / 分支状态，且没有整体锁。
但 RPC 又必须能在一次长跑的 `prompt` **进行中**取消与插话。两者冲突 ⇒ 按命令**分两轨**：

| 轨道 | 命令 | 为什么 |
|------|------|--------|
| **带外**（读命令的线程立即处理并立即回响应） | `abort` / `shutdown` / `get_state` / `steer` / `follow_up` | 必须在 prompt 在途时生效；且它们只碰**自带锁**的面：取消走 `cancellation_mutex_`、两个队列各有 `steering_mutex_` / `follow_up_mutex_`、`get_state` 只读自带锁的字段 |
| **排队**（单个 worker 线程**串行**执行） | `prompt` / `get_messages` / `compact` / `set_model` / `get_tree` / `fork` / `clone` | 会读写 `messages` 或分支树 ⇒ 必须串行 |

**被否的替代方案**：

- ❌ **全部排队**（最省事）：`abort` 与 `steer` 会排在长跑的 `prompt` 后面 ⇒ 等于没有取消/插话，
  RPC 模式的核心价值消失。
- ❌ **全部并发**（多 worker）：`ChatSession::chat()` 并发进入 = data race（`messages` 无锁）。
- ❌ **给 `ChatSession` 加全局锁**：把一个可重入性问题推给会话层，且 `chat()` 里的压缩/持久化
  路径都在锁内 ⇒ 长临界区 + 与 `SessionManager` 的锁序需要重新论证（属另一个 change）。

## D3：`get_state` 刻意不读 `history()`

`Impl::messages` 在 `prompt` 执行中会被改 ⇒ 读线程调 `history()`（返回 vector 拷贝）**就是 data race**。
⇒ `get_state` 只报自带锁的面：`session_id` / `shutdown_requested` / `inflight` /
`pending_commands` / `queued_steering` / `queued_follow_up`。
需要消息清单就调 `get_messages`（排队轨道，串行 ⇒ 安全）。

## D4：新增 `push_steering` / `push_follow_up` 公开 API（而不是复用 `_for_test`）

现状：`ChatSession::try_push_steering_for_test()` 的实现是**线程安全**的
（`steering_mutex_` + 容量检查 + `pending_input_count_` 原子自增 + `input_cv_.notify_one()`），
但头注释写「production code uses input thread」。

RPC 模式下 **stdin 命令通道就是生产输入源**（与交互模式的输入线程同位）⇒ 借 `_for_test`
名字会让「谁在生产里调用它」这件事不可审计。

**选择**：新增 `push_steering` / `push_follow_up` 作为公开 API，把实现搬过去，
原 `_for_test` 改为**一行转发**（既有 23 处调用方零改动）。

**代价**：PDK 公开头新增 2 个方法（additive，不改既有签名）⇒ 需同步 standalone PDK 仓库
（ADR-0021 §7）。**本批未做双仓同步**（需 `git push`，等用户确认）—— 登记在 as-built §六。

## D5：输出串行化

三方会写 stdout：读线程（带外响应）、worker（排队响应）、总线派发线程（事件）。
⇒ 单把 `out_mutex_` 包住「构造整行 + 写 + flush」⇒ **一行不会被拆成两半**（严格 JSONL 的前提）。

## D6：有序关闭的三种停止来源

| 来源 | `stop_reason_` | 收尾行 `reason` |
|------|----------------|-----------------|
| `shutdown` 命令 | 1 | `"command"` |
| 外部信号（`g_shutdown_requested`） | 2 | `"signal"` |
| stdin EOF | 0 | `"eof"` |

退出前**必须**：`session.request_stop()`（取消在途 prompt）→ 置 `worker_done_` → notify →
`join()` worker → `drain()`（等在途命令收尾）→ 写收尾行。

## D7：实现期踩到并修掉的两处死锁（写下来防重犯）

1. **worker 退出条件漏看 `stop_`**：cv 谓词只认 `worker_done_`，而**析构路径只置 `stop_`**
   ⇒ `~RpcHandler` 里 `join()` 永不返回（实测 hang）。
2. **`drain()` 睡死**：worker 弹出命令后**不 notify** cv ⇒ drain 的谓词其实已满足，
   但没人唤醒它重新检查 ⇒ 永久阻塞（ctest exit 124，gdb attach 抓到两条线程都在
   `pthread_cond_wait`）。
   ⇒ 修法：worker 处理完一条命令**必 notify_all**；且 `drain()` 的判据升级为
   「队列空 **且** `active_ == 0`」（只看队列空会在命令仍在执行时提前返回）。

**沉淀**：`cv.wait(lock, pred)` 的「谓词已真但没人 notify」是**静默死锁**——
谓词变了但变化方没通知，等待方就永远看不到。凡是「A 线程改状态、B 线程等状态」的组合，
**改状态的那一侧必须负责 notify**，且退出条件要覆盖**所有**置位路径（正常收尾 / 析构）。
