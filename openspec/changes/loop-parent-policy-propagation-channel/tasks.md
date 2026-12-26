## Tasks

- [ ] ### Task 1: 开工清单 — 基线实测、发布面 / ABI 探针与测试清单
  - 实测 `ctest --test-dir build-test -N` = 413 与 `ctest --test-dir build-test -N -LE must_realllm` = 399，记录到验收报告基线
  - 实测 `grep -rn "make_test_auto_callback(true)" src/ pdk/ include/` = 0（`engine.cpp` 命中 = 0）
  - 独立仓编译探针（C′ 形态：`execution_policy.h` 前向声明 `ApprovalRequest` + 别名）；失败则按 ADR-0099 D2 把 `approval_types.h` 加入 `PDK_EXTRA_PUBLIC_HEADERS` 并重测
  - 落 `.rddf/reviews/loop-parent-policy-propagation-channel-abi.md` 判定（additive 成员 = ABI breaking，源码兼容；`PDK_CONTRACT_DEPS` 17 头不变）
  - 迁移 / 影响清单：`request_id` 生成点、`caller_source` 生成点、既有 `denied_by_approval` / `no_transport` 断言

- [ ] ### Task 2: D2 传播载体 — `ToolCallContext` additive 聚合成员 + 发布头 alias（C′）
  - `execution_policy.h`：前向声明 `struct ApprovalRequest;`、定义 `ApprovalCallback` 别名、`ToolCallContext` 追加单个 additive 聚合成员（策略轴 / transport 轴 / 两轴 provenance / depth / deadline / chain）
  - `approval_types.h` 复用同一别名（单一定义）；更新 `:48` 过期注释
  - 不新增 include 内部头（前向声明即可）

- [ ] ### Task 3: D3 两轴 provenance — `DSLEngine` 标志 + setter 组合规则
  - 新增 `policy_explicit_`（仅 `set_execution_policy` 置位）与 `transport_explicit_`（仅 `set_approval_callback(非空)` 置位；空 callback = 重置并清 false）
  - 组合规则逐条：契约绑定引擎上 setter/`set_execution_policy` 拒绝且不改状态；`set_execution_policy` 保持已有显式 callback；有在途 `run()` 拒绝；重复注入 = 覆盖
  - 默认构造两标志 false ⇒ `propagation_requested=false`

- [ ] ### Task 4: D1 / D5 契约映射点 — `apply_loop_subengine_contract` 两轴真值表 + 深度上限
  - `apply_subengine_contract(contract, out_reason=nullptr)`（非发布面出参）
  - `apply_loop_subengine_contract` 按 D1 真值表写 `approval_mode` / `policy` / `transport`（两轴显式 ⇒ `inherit_parent_policy` + 两轴；只策略轴 ⇒ `inherit_parent_policy` + 策略；只 transport 轴 ⇒ 创建期 `no_policy`；都未注入 ⇒ 现状）
  - `kMaxLoopSubengineDepth = 4` 编译期常量；先深度检查（`max_nesting_depth`）再 `validate_subengine_contract`；创建期拒绝写审计（`policy_result` = reason）
  - loop/* 按 `out_reason` 分支：`no_policy` / `max_nesting_depth` ⇒ JSON `error_code=PermissionDenied` + `reason=<out_reason>`

- [ ] ### Task 5: D2 / D5 填充与嵌套复制 — `NodeExecutor` per-invocation `ToolCallContext`
  - 宿主：填两轴（来自 provenance）+ `depth=0` + 空链；`deadline` 仅 transport 轴显式时填
  - 子引擎：填两轴（来自 `SubEngineRuntimeContext` / 契约注入）+ `depth`/`chain`（来自 `SubEngineOrigin`）
  - `binding_from_tool_context` 只读不写；沿嵌套链 per-invocation 复制

- [ ] ### Task 6: D4 归因与错误信封
  - 父回调 false / 抛异常 ⇒ `denied_by_approval`；父策略 `should_execute=false`（两轴均显式）⇒ `denied_by_policy`；空 transport / 只策略轴需审批 ⇒ `no_transport`；创建期只 transport 轴 ⇒ `no_policy`
  - 既有三格优先级（`node_executor.cpp:935-943`）不改；`denied_by_policy` 仅在四条件都成立且 `outcome=denied_by_policy` 时取
  - 错误码四处一致（loop/* JSON / `ToolResult.meta.error_code` / `tool.execution.end` / `tool.audit.completed`）

- [ ] ### Task 7: D6 `request_id` 唯一化 + 审计复合键
  - `ApprovalHandler` 全路径用 `generate_request_id("req")`；废止 `session_id + "-" + call_count_this_session` 分支
  - `caller_source` 完整传播链（含深度）；`trace_id = run_scope_id`；`tool_call_id = node_path`
  - 复用既有 per-node memo 去重，不新增第三套

- [ ] ### Task 8: D7 协作式超时（deadline 沿链取较小者）
  - 传播载荷携带 `deadline`；每层 `new_deadline = min(parent_deadline, now + layer_limit)`
  - 子 `default_timeout_ms = max(0, min(contract.approval_timeout_ms, remaining_until_deadline))`
  - 不承诺硬超时 / watchdog

- [ ] ### Task 9: 测试 — V1 两轴真值表 + V2 归因四处一致 + 消融（AC-A1 / AC-A2）
  - 真实需审批子注册工具（`calculate`，禁 mock-only）逐行真值表（含只策略轴 / 只 transport 轴 / 两轴未注入）
  - 归因拆分 + 四处一致 + 审计 `policy_result`；消融：改回归因 ⇒ 原因测试必红

- [ ] ### Task 10: 测试 — V3 默认不变 + 默认夹具不可传播（AC-A3 / AC-A4）
  - 三条 `loop/*` 路径默认 `deny_without_parent_policy` + `no_transport`
  - 静态守卫基线 = 0；默认构造子引擎不得自动批准（`invoked==0`）

- [ ] ### Task 11: 测试 — V4 多层嵌套与深度上限 + V5 并发 / request_id + V6 超时语义（AC-A5 / AC-A6 / AC-A7）
  - 真实 2 级嵌套（`loop/run` → `loop/execute_plan`）+ 每层拒绝 + 完整 caller chain + 深度三态 + 默认链同样受限
  - 并发：`std::barrier` + 短 timeout ≤200ms + 总耗时 <5s；`request_id` 两组场景互不相同；审计复合键无碰撞
  - 超时：`timeout_ms == max(0, min(parent_remaining, child_limit))` 且沿链单调不增；空 transport / false / 抛异常 / 组合用例

- [ ] ### Task 12: 测试 — V7 工具面零变更 + 发布面守卫 + 全量回归与 verifier（AC-A8 / AC-A9 / AC-A10）
  - `ToolFaceMode::restricted`/`inherit` 仍确定性拒绝；无新增宿主 `fs/*`·`shell/*` 转发
  - `bash tests/test_sync_pdk_contract.sh` 4/4；`python3 tools/check_pdk_closure.py`；`bash scripts/verify_pdk_contract_face.sh`
  - 独立仓构建 + ctest + examples；全量 `ctest --test-dir build-test -LE must_realllm`（总数 ≥ 413、有效 PASS ≥ 399）
  - 验收报告 `.rddf/reviews/loop-parent-policy-propagation-channel-verify.md`（新测试数 + 基线对比）
