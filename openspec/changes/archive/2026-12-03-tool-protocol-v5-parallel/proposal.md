# 提案 — ADR-0091 §二.3 / §二.7.1 / §二.7.2：V5 并行工具执行

## Why

ADR-0091 §二.3 已裁决「同一响应里的多个工具调用**允许并行**，但**结果回填顺序必须与调用顺序一致**」，
§二.7.1 / §二.7.2 是 2026-12-02 作者对实施细节的裁决（Q1-A / Q2-A）。落地前的三个硬缺口：

1. **执行回路是串行的** —— `execute_tool_calls`（`include/agenticdsl/tools/tool_call_executor.h`）
   逐调用跑在一个线程上 ⇒ 同一响应里的 N 个慢工具耗时 = N × 单个耗时。
2. **事件无法配对** —— `tool.execution.start` / `tool.execution.end` 的 payload 里**没有**
   `tool_call_id`；只有 Coordinator 内部生成的 `request_id`（`tc-<ts>-<n>`）⇒
   并行后既无法按调用配对，也无法与 `harness.turn.end` 的 `tool_results[].tool_call_id`
   互相配对（两者不同源）。
3. **并发下有三处共享状态不安全**（§二.7.2 逐条点名）：
   - `CoordinatorBackend::current_call_` 是**数据成员** ⇒ 并行 worker 会互相覆写；
   - 审批回调（`gate_` / `host_callback_`）无互斥 ⇒ 两个 worker 同时弹审批；
     且同线程嵌套重入会自死锁；
   - 嵌套守卫的 `tls_nesting_depth` / `tls_active_call_stack` 是 per-thread ⇒
     worker 每代**深度预算清零**，把 ADR-0051 v1「跨线程 cycle 不可检测」的已接受限制
     升级成**可跨代际无限递归**的洞。

## What Changes

1. **并行执行（轻量 `std::jthread` + index 槽位）**：
   - 同一批次的调用分配给有限个 worker（`min(调用数, clamp(hardware_concurrency, 2, 8))`），
     worker 用原子游标认领 index；
   - 每个调用写**自己的结果槽位** ⇒ **回填顺序恒等于调用顺序**（与完成先后无关）；
   - 宿主工具实现非线程安全时可传 `parallel=false` 回到逐调用串行（语义与并行前一致）。
2. **事件配对键**：`tool.execution.start` / `tool.execution.end` 的 payload **增 `tool_call_id`**
   = provider 给的 `ToolCall.id`（**不是** `request_id`）。两个发射点都带：
   Coordinator 的 `emit_tool_execution_event` 与执行回路自己的 `emit_tool_event`。
   `ToolCallContext` 增 **additive 字段 `tool_call_id`**（由 `CoordinatorBackend::execute` 填）。
   **跨调用发射顺序不再是契约** ⇒ 断言改为「按 call id 配对 + 计数」。
3. **并发安全三条款**（§二.7.2）：
   - `current_call_` ⇒ **namespace 作用域 `thread_local` 指针 + RAII save/restore**
     （离开 `execute` **恢复**旧值，不是置 nullptr）；顺带修掉同线程嵌套覆写 / 异常后留
     stale 指针 / 同一次 execute 内二次读三个潜伏面；
   - 审批回调用 **`std::recursive_mutex`** 同时覆盖 `gate_` 与 `host_callback_` 两条路径
     （递归是必须的：嵌套调用在同线程重入）；审批超时**从回调被调用时起算**（不含等锁时间）；
   - **嵌套守卫跨代际播种**：spawn worker 前捕获父线程的深度预算与调用栈，
     worker 起始安装（否则 worker 每代预算清零 ⇒ 跨代际无限递归）。
4. **链帧跨线程播种**（#37/#38 的并行对应）：worker 播种父链内层帧 ⇒ 链 ID 继承与
   「嵌套用量向父级累加」在并行下与串行等价；用量按 worker 独占槽位收集、join 后统一上汇
   ⇒ 全程无并发写。

## Acceptance

- [x] **V5-1** mock 下 2 个各 200ms 的 sleep 工具在同一批次里返回 ⇒ 批次总耗时 **< 1.5× 单个
      sleep 耗时**（**自校准比值**，不用绝对阈值）；并用「同时在飞的最大调用数 == 2」
      给出确定性重叠证据；消融对照 `parallel=false` ⇒ 回到 ~2× 且从不重叠。
- [x] **V5-2** **回填消息顺序 == 调用顺序**（与完成先后无关：慢调用在前、快调用在后）。
- [x] **V5-3** 本批次每个 `tool_call_id` 恰好 **1 条 start + 1 条 end**（按 `args["tool_call_id"]`
      配对，**不断言**跨调用的发射顺序），且本地拒绝路径（未注册 / hidden / 审批拒绝）同样配对。
- [x] **V5-4** 含 hook 的并行批次：每个调用的 pre/post hook 各执行一次。
- [x] **V5-5** 审批回调：外层审批持锁期间**同线程重入**内层审批**不自死锁**
      （递归锁），且内层返回后本线程的「当前调用」**恢复**成外层（不是 nullptr）。
- [x] **V5-6** 嵌套守卫跨代际播种：worker 继承父线程的深度预算（depth 超限被拒）与
      调用栈（cycle 被检出）；播种作用域退出后父线程状态复原。
- [x] **V5-7** `build-tsan` 树跑上述用例 **0 warning**。
- [x] **V5-8** 全量 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter`
      不降；examples 树 `ctest -LE must_realllm` 不降。
- [x] **V5-9** `tests/test_coordinator_backend.cpp` 的跨调用事件顺序断言改为「按 call id 配对
      + 计数」（**不得整段删掉** —— 那是全仓唯一一处断言跨调用顺序的地方）。

## Capabilities

- agent-runtime：同一响应里的多个工具调用可并行执行，回填顺序仍等于调用顺序。
- 事件面：`tool.execution.start` / `tool.execution.end` 的 payload **增** `tool_call_id`
  （additive；旧消费者不受影响）。
- 公开 API：`execute_tool_calls` 新增**末尾带默认值**的 `parallel` 参数 ⇒ 既有调用点零修改。

## Impact

- 受影响文件：`include/agenticdsl/tools/tool_call_executor.h`（并行化 + 事件配对键 + RAII end 守卫）、
  `include/agenticdsl/tools/tool_coordinator_seed.h`（新增：嵌套守卫跨代际播种）、
  `include/agenticdsl/tools/tool_chain.h`（worker 链帧播种）、
  `src/common/tools/tool_coordinator.{h,cpp}`（事件 payload + 播种 API）、
  `src/common/tools/coordinator_backend.{h,cpp}`（tls 替代成员指针 + 审批互斥 + ctx 填充）、
  `src/common/policy/execution_policy.h`（`ToolCallContext::tool_call_id`）、
  `tests/test_coordinator_backend.cpp`（顺序断言 → 配对断言）、
  `tests/test_tool_parallel_execution.cpp`（新增守卫）。
- 关联 ADR：ADR-0091 §二.3 / §二.7.1 / §二.7.2 / §五 V5；ADR-0051 §决策 5（嵌套守卫）。
- **已知边界（诚实登记）**：hook 回调自身的线程安全契约**无 ADR 归属**（并行批次里 hook 会被
  并发调用）⇒ 登记在 extension-surface 提案；本 change 不擅自替 ADR 定契约。
