# 任务 — V5 并行工具执行

## 1. 执行回路并行化

- [x] 1.1 `include/agenticdsl/tools/tool_call_executor.h`：抽出 `detail::BatchContext` +
      `detail::execute_one_call`（单次调用）+ `detail::execute_one_call_guarded`（异常兜底）
- [x] 1.2 `detail::parallel_tool_workers`：worker 数 = `min(调用数, clamp(hw, 2, 8))`；
      `parallel=false` ⇒ 1（与并行前逐字等价）
- [x] 1.3 原子游标认领 index + **每调用一个结果槽位** ⇒ 回填顺序 == 调用顺序
- [x] 1.4 `detail::EndEmitGuard`：start 已发 ⇒ end 必发（含异常路径，与 Coordinator 同构）
- [x] 1.5 批次级**递归**审批互斥（无后端路径的 gate 也被串行化 ⇒ 不会出现两个并发审批提示）
- [x] 1.6 `execute_tool_calls` 新增末尾带默认值的 `parallel` 参数（既有调用点零修改）

## 2. 事件配对键（§二.7.1）

- [x] 2.1 `src/common/policy/execution_policy.h`：`ToolCallContext` 增 additive 字段 `tool_call_id`
- [x] 2.2 `src/common/tools/coordinator_backend.cpp`：`ctx.tool_call_id = call.id`
- [x] 2.3 `src/common/tools/tool_coordinator.cpp`：`emit_tool_execution_event` +
      `ExecutionEndGuard` 携带 `tool_call_id` ⇒ start/end 同值
- [x] 2.4 `include/agenticdsl/tools/tool_call_executor.h`：回路自己的 `emit_tool_event`
      同样带 `tool_call_id`（无后端 / 本地拒绝路径）

## 3. 并发安全三条款（§二.7.2）

- [x] 3.1 `current_call_`（数据成员）⇒ **namespace 作用域 `thread_local` 指针** +
      RAII save/restore（`CurrentCallScope`）；公开只读访问器 `current_thread_tool_call()`
- [x] 3.2 审批回调：`std::recursive_mutex` 同时覆盖 `gate_` 与 `host_callback_`
- [x] 3.3 审批超时不含等锁时间：回调内拿锁后刷新 `ApprovalRequest::created_at`
- [x] 3.4 嵌套守卫跨代际播种：`include/agenticdsl/tools/tool_coordinator_seed.h`（新增）
      + `src/common/tools/tool_coordinator.cpp` 的 capture/apply/RAII 实现
- [x] 3.5 链帧跨线程播种：`include/agenticdsl/tools/tool_chain.h` 的 `WorkerScope`
      （worker 独占用量槽位 ⇒ 无并发写；join 后父帧统一上汇）

## 4. 测试

- [x] 4.1 新增 `tests/test_tool_parallel_execution.cpp`（6 例 / 53 断言）
      - V5-1 2×200ms 同批次 ⇒ 耗时 < 1.5× 单个 sleep（自校准）+ 同时在飞数 == 2；
            消融对照 `parallel=false` ⇒ ~2× 且从不重叠
      - V5-2 回填顺序 == 调用顺序（慢调用在前、快调用在后，内容各自对应）
      - V5-3 每个 `tool_call_id` 恰好 1 start + 1 end（含未注册 / hidden / 审批拒绝）
      - V5-4 含 hook 的并行批次（pre/post 各 4 次）
      - V5-5 审批同线程重入不自死锁（gate 最大嵌套层数 == 2）+ 每线程当前调用**恢复**
      - V5-6 worker 继承父线程深度预算与调用栈；播种作用域退出后状态复原
- [x] 4.2 `tests/test_coordinator_backend.cpp`：跨调用事件顺序断言 ⇒ 按 call id 配对 + 计数
      （**不得整段删掉** —— 全仓唯一一处断言跨调用顺序的地方）
- [x] 4.3 `tests/test_tool_annotations.cpp`：审批门记录加互斥（并行下会被并发调用）

## 5. 门禁

- [x] 5.1 `cmake --build build-test -j4` ⇒ exit 0 / 0 error
- [x] 5.2 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`
      ⇒ **300/300 PASS**
- [x] 5.3 `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm` ⇒ **39/39 PASS**
- [x] 5.4 `build-tsan` 树定向复跑 10 个受影响二进制（tool_parallel_execution /
      coordinator_backend / llm_tool_protocol / protocol_labeling / tool_annotations /
      tool_exposure_tiering / tool_result_chain / tool_output_truncation /
      agent_harness / agent_harness_capability）⇒ 全部 exit 0，**0 warning**
- [x] 5.5 `openspec validate --strict` ⇒ valid
