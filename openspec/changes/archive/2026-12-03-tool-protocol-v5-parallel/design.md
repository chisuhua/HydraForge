# 设计 — V5 并行工具执行

> 决策依据：ADR-0091 §二.3（并行边界）+ §二.7.1（Q1-A 事件配对）+ §二.7.2（Q2-A 并发安全）
> + §五 V5（机判判据）。本设计**不反转**任何 ADR 决策。

## D1 — 并行形态：轻量 `std::jthread` + index 槽位（不复用 DomainWorkerPool）

ADR §二.3 明文：「并行在 harness 侧用轻量 `std::jthread` + 结果槽位（index）实现」，
且「**不复用 `DomainWorkerPool`**（worker-pool + queue 语义不保证按调用顺序归并）」。

```
calls = [c0, c1, c2, ...]
slots = vector<ToolExecutionOutcome>(n)   // 下标 = 调用下标 ⇒ 回填顺序天然 = 调用顺序
next_index = atomic<size_t>{0}

worker W:  for (;;) { i = next.fetch_add(1); if (i >= n) break; execute_into(slots[i]); }
```

- **认领用原子游标**（不是静态分片）：慢调用不会拖住同 worker 后面的快调用。
- **每个调用只被一个 worker 写自己的槽位** ⇒ 无写冲突；结果按槽位下标收集 ⇒
  「回填消息顺序 == 调用顺序」**不依赖完成顺序**。
- **worker 数上界**：`min(调用数, clamp(hardware_concurrency, 2, 8))` —— 上界防「一个响应
  50 个调用就起 50 个线程」；`hardware_concurrency()` 返回 0（未定义）时退回 4。
- **逃生阀**：`execute_tool_calls` 新增末尾带默认值的 `parallel` 参数（默认 `true`）；
  宿主的工具实现若共享可变状态 ⇒ 传 `false` 回到逐调用串行（语义与并行前逐字一致）。

## D2 — 事件配对键：`tool_call_id`（provider 的 `ToolCall.id`）

§二.7.1 明文：**配对键 = provider 给的 `ToolCall.id`**；**禁止**用 Coordinator 内部生成的
`request_id`（`tc-<ts>-<n>`）冒充 —— 两者不同源，冒充会让本事件流与
`harness.turn.end` 的 `tool_results[].tool_call_id` 无法互相配对，条款目的直接落空。

- `ToolCallContext` 增 **additive 字段 `tool_call_id`**（只加一个 string，**不是**把整个
  `ToolCall` 塞进 ctx —— 那是 §三 已否的 Q2-B）；
- 由 `CoordinatorBackend::execute` 填（`ctx.tool_call_id = call.id`）；
- 两个发射点都消费：Coordinator 的 `emit_tool_execution_event`（start + `ExecutionEndGuard`）
  与执行回路自己的 `emit_tool_event`（无后端 / 本地拒绝路径）；
- **键缺席语义**：DSL / `loop_agent` 路径不提供 ⇒ payload **不带**该键（不是空串）。

**事件顺序不再是契约**：只保证「每条定论调用恰好 1 start + 1 end」+「按 `tool_call_id` 可配对」。
⇒ `tests/test_coordinator_backend.cpp` 的跨调用顺序断言改为按 call id 配对 + 计数
（**不得整段删掉** —— 那是全仓唯一一处断言跨调用顺序的地方）。

## D3 — 并发安全条款一：namespace 作用域 `thread_local` + RAII save/restore

§二.7.2 明文：替代品 = **namespace 作用域 `thread_local` 指针 + RAII save/restore**
（进入 `execute` 保存旧值、析构**恢复**；**不是**析构时置 `nullptr`）。

- ⚠️ **不得**写成「`thread_local` 修饰非静态数据成员」—— 那是**非法 C++**
  （GCC：`error: storage class specified for 'cur'`；2026-12-02 本机 g++-14 实测拒绝）；
- ⚠️ **不得**退化成普通 `static`（跨线程共享 ⇒ race 原样回来）。

实现：`coordinator_backend.cpp` 的匿名 namespace 内 `thread_local const ToolCall* g_current_call`，
配 `CurrentCallScope`（构造保存旧值、析构恢复）。顺带修掉三个潜伏面：
同线程嵌套覆写、`execute` 抛异常后留 stale 指针、同一次 execute 内二次读。

## D4 — 并发安全条款二：审批互斥（递归）+ 超时不含等锁时间

§二.7.2 明文三点：

1. **`std::recursive_mutex` 同时覆盖 `gate_` 与 `host_callback_`**：嵌套调用在**同线程**
   （`tool_chain.h` 的 thread-local 前提），且 `ToolCoordinatorNestingGuard` 允许 depth ≤ 2
   ⇒ 普通 `std::mutex` 会在「A 需审批 → A 内部触发 B 也需审批」时**同线程自死锁**。
   两条分支都在**同一把锁**下 ⇒ 并行批次里两个 worker 同时要审批时，提示被**串行**给出。
2. **审批超时从回调被调用时起算，不含等锁时间**：`ApprovalRequest::created_at` 在
   `ApprovalHandler::process_request` 构造请求时就被打了时间戳（**早于拿锁**）⇒ 回调内
   拿锁后**刷新** `created_at` 再交给 `gate_` / `host_callback_` ⇒ 宿主按
   `created_at + timeout` 判超时也不会把排队时间算进去。
3. **gate 实现不得依赖 harness 主线程推进**（输入须来自独立线程）：并行后 gate 跑在 worker、
   主线程在 join，等主线程渲染即真死锁。现状 demo 未注入 gate ⇒ 本条是**契约约束**，
   不是修活 bug（登记在 §六 的诚实边界）。

## D5 — 并发安全条款三：嵌套守卫跨代际播种

§二.7.2 明文：`tls_nesting_depth` / `tls_active_call_stack` 是 per-thread ⇒ 并行 worker 每代
**深度预算清零**，把 ADR-0051 v1「跨线程 cycle 不可检测」的**已接受限制**升级为
**可跨代际无限递归**的洞（父工具 → worker → 再调父工具，栈里查不到）。

- 规定：**spawn worker 时把父线程这两个 tls 播种进 worker 起始状态**。
- 实现：公开声明 `include/agenticdsl/tools/tool_coordinator_seed.h`
  （`CoordinatorTlsSeed` + `capture_coordinator_tls_seed()` / `apply_coordinator_tls_seed()` /
  RAII `CoordinatorTlsSeedScope`），定义在 `src/common/tools/tool_coordinator.cpp`（tls 的所有者）。
- 作用域退出时**复原**本线程原值 ⇒ 播种不会污染同线程的下一批调用。

## D6 — 链帧跨线程播种（#37/#38 的并行对应）

`tool_chain::g_frames` 也是 per-thread ⇒ worker 里 `current_id()` 为空 ⇒ 本该**继承父链**的
调用会另起一条链（链 ID 语义破），且嵌套用量无处上汇。

- `tool_chain::WorkerScope`：worker 起始压入父链**内层帧的副本**（用量清零 —— 父帧已计过
  自己的量，worker 只贡献新增量），结束时把本线程累计用量交给**该 worker 独占**的槽位；
- 父线程在 **join 之后**把各槽位合并进自己的内层帧 ⇒ 全程无并发写（独占元素 + join 后合并）。

## D7 — 并行下不可让异常逃逸（工程底线）

worker 里任何未捕获异常 ⇒ `std::terminate` 整个进程。故：

- `execute_one_call_guarded` 包住单次执行，异常转成**失败结果**（`ErrorCode::Unknown` +
  `error_message`），不向外抛；
- 执行回路的 `EndEmitGuard`（RAII，与 Coordinator 的 `ExecutionEndGuard` 同构）保证
  「start 已发 ⇒ end 必发」，**含异常路径** ⇒ 审计链不断。

## D8 — 已知边界（诚实登记，不在本 change 裁决）

| 边界 | 事实 | 处置 |
|---|---|---|
| hook 回调的线程安全契约 | 并行批次里 pre/post hook 会被**并发调用**；`ToolHookRegistry` 自身只读安全，但**回调实现**的并发契约**无 ADR 归属** | 本 change 只在测试侧用原子计数证明「每个调用都跑了 hook」；**契约**登记在 extension-surface 提案 |
| `ToolRegistry::call_tool` 与并发注册 | 只读并发安全；但与 `register_tool_function` 同刻仍是 UB | 登记为边界（装配期注册、运行期只读是既有约定） |
| 审批交互 | 并行批次里两个 worker 同时要审批 ⇒ 提示被**串行**给出（第二个 worker 阻塞等待） | 契约见 §二.7.2 条款 1；宿主若需「一次问完」应把审批前置到批次层 |
