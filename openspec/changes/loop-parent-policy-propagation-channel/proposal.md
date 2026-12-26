# loop-parent-policy-propagation-channel

**ac_sharing**: full
**source_improvement**: loop-parent-policy-propagation-channel
**siblings**: []
**ac_convergence**: ADR-0099 D1–D8 / V1–V8（本 change 的 AC 以 ADR 为准；与 improvement 草稿 AC 的逐条差异见文末「P0 收敛记录」）

## Why

- **生产侧缺口是实测的**：`pdk/loop_agent/src/pdk_entry.cpp:255-257` —— `apply_loop_subengine_contract` 对三条子引擎创建路径统一写 `approval_mode = deny_without_parent_policy`、`contract.policy = nullptr`、`contract.transport = nullptr` ⇒ 生产 `loop/meta_loop`·`loop/run`·`loop/execute_plan` 的子引擎**拿不到父侧策略与审批通道**，任何需审批调用只能以 `no_transport` 拒绝。
- **ADR-0097 V3 的闭合范围就是这么写的**（2026-12-25 回填，`docs/adr/adr-0097-subengine-capability-approval-audit.md` V3 条括注）：「**限定闭合 = 仅证明显式继承（`inherit_parent_policy` + 共享 policy/transport/sink）时的契约层审批传播**；生产三路径仍为 `policy=nullptr, transport=nullptr`（走 `deny_without_parent_policy` fail-closed，**父策略透传通道未建立**），不等于生产父策略传播已接线；D1–D5 未改，E3.5 范围裁决 (a) 明确不新增该通道，**残余另立 ADR/change**」⇒ 本提案就是那条「另立 ADR/change」的落点。
- **能力缺口是真的**：子 registry 内确有需审批工具（`meta_loop` 子引擎注册 `calculate`，`pdk_entry.cpp:668` `ApprovalPolicy{true,true,false,false}`；子内还注册 `loop/execute_plan`）⇒ 生产路径今天要么无谓拒绝（`no_transport`），要么（若有人日后把宿主默认夹具传下去）变成**未经裁决的自动放行** —— 后者正是 ADR-0097 D3 要防的「假安全」。
- **为什么现在做**：ADR-0097 已签批且 V1–V6 已闭合；这条通道的**缺失**是唯一剩下的结构性缺口，不做的话「子引擎安全闭环」在生产路径上仍是半截。
- **决策已签批**：[ADR-0099](../../docs/adr/adr-0099-loop-parent-policy-propagation-channel.md) ✅ Approved（2026-12-25，作者批准；审稿记录 `.rddf/reviews/adr-0099-loop-parent-policy-propagation-review.md`）—— D1–D8 已定稿、V1–V8 已给判据 ⇒ 本 change 不再需要「先立 ADR」这一步，直接按 ADR 实施；前置 ADR-0098（默认审批面收紧 + 唯一显式 callback 注入 API）已落地。

## What Changes

**In Scope**:

1. **传播通道（ADR-0099 D2）**：`ToolCallContext` 追加**一个** additive 聚合成员（策略轴 `shared_ptr<IExecutionPolicy>`（前向声明）+ 完整 `ApprovalCallback` + 两轴 provenance + `depth` + `deadline` + 传播链）；发布头 `execution_policy.h` 前置声明 `struct ApprovalRequest;` 并定义 `ApprovalCallback` 别名（`approval_types.h` 复用，单一定义）；`NodeExecutor` 构造 per-invocation `ToolCallContext` 处填充；`binding_from_tool_context` 只读不写；沿嵌套链 per-invocation 复制（不用 TLS / 静态 / 全局注册表）。
2. **两轴独立传播 + 显式 provenance（D1 / D3）**：宿主 `DSLEngine` 维护 `policy_explicit_`（仅 `set_execution_policy` 置位）与 `transport_explicit_`（仅 `set_approval_callback(非空)` 置位；空 callback = 重置）；`propagation_requested = policy_explicit || transport_explicit`；`!propagation_requested` ⇒ 维持 `deny_without_parent_policy` + `nullptr`（与现状逐字节一致）；`apply_loop_subengine_contract` 是三条 `loop/*` 路径共用的唯一映射点；`apply_subengine_contract` 追加非发布面可选出参 `std::string* out_reason = nullptr`，loop/* 按 `out_reason` 分支（`no_policy` / `max_nesting_depth` ⇒ JSON `error_code=PermissionDenied` + `reason=<out_reason>`）。
3. **归因与错误信封（D4）**：`denied_by_approval`（非空 callback false / 抛异常）/ `denied_by_policy`（策略 `should_execute=false`）/ `no_transport`（空 transport 或缺 transport 轴）/ `no_policy`（创建期只显式 transport 轴）；wire code 四处一致（loop/* 工具 JSON 顶层 `error_code`、`ToolResult.meta.error_code`、`tool.execution.end` args、`tool.audit.completed` args+meta）；既有三格优先级先于 outcome 映射（`node_executor.cpp:935-943` 不改）。
4. **嵌套深度上限（D5）**：`kMaxLoopSubengineDepth = 4`（编译期常量，根宿主 = 0）；所有 `loop/*` 创建生效（含默认链）；创建期拒绝 `max_nesting_depth` + 写审计；检查顺序 = 先深度 ⇒ 再 `validate_subengine_contract`；不得 runtime/env 放宽。
5. **request_id 唯一化 + 审计复合键（D6）**：`ApprovalHandler` 全路径用 `generate_request_id("req")`，废止 `session_id + "-" + call_count_this_session` 分支；`caller_source` 携带完整传播链（含深度），`trace_id = run_scope_id`，`tool_call_id = node_path`；同步更新 `approval_types.h:48` 过期注释。
6. **协作式超时（D7）**：传播载荷携带绝对 `deadline`（`steady_clock`），每层 `new_deadline = min(parent_deadline, now + layer_limit)`；子 `default_timeout_ms = max(0, min(contract.approval_timeout_ms, remaining))`；不提供硬超时 / watchdog 保证。
7. **测试（D1–D7 逐条判据）**：真实需审批子注册工具（`calculate`，禁 mock-only）的正反例；生产路径 E2E；2 级真实嵌套 + 深度三态；并发（`std::barrier` + 短 timeout ≤200ms + 总耗时 <5s）；归因四处一致 + 消融；默认不变负向；工具面零变更回归。
8. **发布面 / ABI（D2 / D8）**：`ToolCallContext` 加成员 = ABI breaking（源码兼容）；`.rddf/reviews/<change>-abi.md` 判定 + 独立仓编译探针（C′ 形态）+ `bash tests/test_sync_pdk_contract.sh` 4/4（`PDK_CONTRACT_DEPS` 17 头不变）+ `python3 tools/check_pdk_closure.py` + `bash scripts/verify_pdk_contract_face.sh` + 独立仓构建 / ctest / examples。
9. **spec delta**：`openspec/changes/loop-parent-policy-propagation-channel/specs/loop-subengine-policy-audit/spec.md`（`## MODIFIED Requirements` 5 条 + `## ADDED Requirements` 5 条；已过 `openspec validate --strict` + `describe_degradation` = 0 + 5/5 场景守恒）。

**Out of Scope（不做 · 禁止清单）**:

- ❌ 通用「策略透传注册表」/ `PolicyPropagationRegistry` / 全局 current-policy / TLS 权威（违 ADR-0096 D5）。
- ❌ 只塞 `contract.policy` 而把 `approval_mode` 留在 `deny_without_parent_policy`（**静默 no-op**，AC-A1 以运行时行为堵死）。
- ❌ 新增审批事件 topic / 用 bus 事件「传审批」（bus 只是 sink 适配器，ADR-0097 D3）。
- ❌ 平行新契约结构（另建 `ParentPolicyChannel` / 通用「父上下文转发框架」）；不改 `SubEngineContract` 的既有语义。
- ❌ 改 `ToolFaceMode` 顺便开转发；`restricted`/`inherit` 仍确定性拒绝；宿主 `fs/*`·`shell/*` 仍不转发（ADR-0097 D4/V5 保持）。
- ❌ 空 transport 当「无审批即放行」兜底；把父策略对象 `static_cast` 到子工具面。
- ❌ 只改 `loop/run` 一条路径（三条共用 `apply_loop_subengine_contract`，必须同源生效）。
- ❌ 本提案**不改**全局默认审批夹具（那是 `dslengine-default-auto-approve-tighten` 的范围）；但**必须**保证默认夹具不成为传播源（AC-A4）。
- ❌ callback 结果类型扩展（区分拒绝 / 超时 / 不可答复）⇒ 登记为残余（另立决策）；不引入硬超时 / watchdog。
- ❌ 不开放宿主工具转发（ADR-0097 D4 仍另立 ADR）；不回填 ADR-0099 的「关联 change」指针与 AC 映射（architect 侧动作，归档时由 architect 收口）。
- ❌ 不改 ADR-0097 / ADR-0098 / ADR-0092 / ADR-0096 的决策语义。

## Capabilities

- 从「生产 `loop/*` 的子引擎拿不到父策略 ⇒ 需审批调用一律 `no_transport` 拒绝」变成「宿主显式注入时，子内需审批调用由父侧策略 + 父侧审批通道逐次裁决，结论与归因可断言」。
- 审批结论的**归属**从「子引擎自己的默认」变成「父侧的裁决」；拒绝原因（`denied_by_approval` vs `denied_by_policy` vs `no_policy`/`no_transport`）不再靠猜。
- 「默认不变」从约定变成机判守卫（默认路径与默认夹具都不可传播）。
- 子引擎安全闭环在生产路径上从「半截」变成「契约 + 证据 + ADR 三层齐备」。

## Impact

- **改动面**：`pdk/loop_agent/src/pdk_entry.cpp`（`apply_loop_subengine_contract` + 三条调用点的注入通道）｜`src/core/engine.h/.cpp`（显式注入标志与 opt-in 收口、`apply_subengine_contract` 的 `out_reason`）｜`src/common/policy/execution_policy.h`（`ToolCallContext` additive 成员 + `ApprovalCallback` 别名）｜`include/agenticdsl/policy/approval_types.h`｜`src/common/policy/approval_handler.cpp`（request_id 唯一化）｜`src/modules/executor/node_executor.cpp`（归因 / caller chain）｜`tests/`（新增生产路径 E2E + 并发 + 多层嵌套）。
- **风险**：① **A/B 耦合** —— 若传播了宿主默认夹具 ⇒ 等于把全局 auto-approve 引入子引擎（正面撞 ADR-0097 D3/V4）⇒ AC-A4 必测；② **静默 no-op** —— 只塞 `policy` 不改 `approval_mode` 时 `validate_subengine_contract` 不报错 ⇒ AC-A1 以运行时行为堵死；③ **request_id 撞号**（`approval_handler.cpp:62-64`）⇒ 并发下审批可能互相错配；④ **递归套娃**（子 registry 注册 `loop/execute_plan`）⇒ 深度上限 4；⑤ **发布面/ABI**（`ToolCallContext`）⇒ 独立仓需同步 + 编译探针；⑥ 与 B 的顺序（B 已落地）。
- **估时**：实现（注入通道 + 嵌套复制 + 唯一化 + 深度上限）1–2 天；测试（生产路径 E2E + 并发 + 多层）1–2 天。
- **依赖**：ADR-0098 已落地（D3 依赖其唯一显式 callback 注入 API 与 `DenialReason::denied_by_policy`）+ ADR-0099 已签批；依赖 ADR-0097（不改 D1–D5 决策）；依赖 ADR-0092/0096/0023 的既有口径。

## Acceptance

- [ ] **AC-A1 防空转（正向运行时行为；↔ ADR-0099 V1 / D1）**：父侧显式提供 policy+transport 时，同一**需审批**子注册工具（`calculate`，`ApprovalPolicy{true,true,false,false}`，禁 mock-only）：父策略允许且父 transport 返回 true ⇒ 工具执行成功；父策略或父 transport 返回 false ⇒ 拒绝（两条断言缺一不通过；不接受「`contract.policy != nullptr`」这类字段赋值断言）；另须覆盖只显式策略轴（需审批 ⇒ `no_transport`；`requires_approval=false` / `can_skip=true` ⇒ 放行）、只显式 transport 轴（创建期 `no_policy` 拒绝）、两轴都未注入（`no_transport`、`invoked==0`）。
- [ ] **AC-A2 拒绝归因与错误信封；↔ ADR-0099 V2 / D4**：父拒绝 ⇒ `DenialReason::denied_by_approval`（**非** `no_policy`/`no_transport`）；返回 `PermissionDenied`，且 canonical `meta.error_code` 在 `loop/*` 工具返回 JSON、`ToolResult.meta.error_code`、`tool.execution.end` args、`tool.audit.completed` args+meta **四处一致**；审计记录 `policy_result != executed`；消融：把某例归因改回 `denied_by_approval` ⇒ 对应原因测试必须红。
- [ ] **AC-A3 默认不变（负向回归；↔ ADR-0099 V3 / D3 / D8）**：未显式注入时，三条 `loop/*` 路径仍 `deny_without_parent_policy`，需审批调用被拒且 reason=`no_transport`；静态守卫基线 = **ADR-0098 落地后的零**：`grep -rn "make_test_auto_callback(true)" src/ pdk/ include/` 命中数 **= 0**，且 `src/core/engine.cpp` 命中 = 0（不再以旧基线「命中 2」为准）。
- [ ] **AC-A4 默认夹具不可传播；↔ ADR-0099 V3 / D3**：宿主以 `DSLEngine` 默认构造（两 provenance 标志 false，未显式注入审批回调）时，子引擎**不得**获得自动批准 —— 需审批子工具调用被拒且 `invoked == 0`；断言默认 callback 不可能成为传播源。
- [ ] **AC-A5 多层嵌套；↔ ADR-0099 V4 / D5**：真实 2 级嵌套（宿主 → `loop/run` 子 → 子内 `loop/execute_plan` 孙）中策略沿链生效；每层审计 `caller_source` 可辨层级（完整 caller chain）；父拒绝在**每一层**都拒绝（禁单层直连）；深度三态（≤4 允许 / 恰好到顶仍允许 / 所求 depth 5 创建期拒绝 `max_nesting_depth` + `invoked==0`）；默认链（两轴都未注入）同样受深度上限约束；创建期 `no_policy` / `max_nesting_depth` 各写一条审计记录（`policy_result` = reason）。
- [ ] **AC-A6 并发与请求标识；↔ ADR-0099 V5 / D6**：两路并行 loop 调用（`std::barrier` + 显式短 timeout ≤200ms + 总耗时上限 <5s，禁 `sleep` 轮询）⇒ 无死锁、审批询问与审计次数符合预期，且两个 `ApprovalRequest.request_id` **互不相同**（`approval_handler.cpp:62-64` 现按 `session_id + call_count_this_session` 生成，跨子引擎会撞号 ⇒ 须给唯一化判据：全路径一律用 `generate_request_id("req")`）；两组场景（同一非空 `session_id` + 相同 `call_count_this_session` 的连续两次审批；两个子引擎相同 `node_path` 的并行审批）互不相同；审计复合键 `(run_scope_id, caller chain, node_path)` 无碰撞。
- [ ] **AC-A7 transport 语义与归因拆分（按 ADR-0099 D4 / V6 修订）**：空 transport ⇒ `no_transport`；非空 callback 返回 false ⇒ `denied_by_approval`；非空 callback 抛异常 ⇒ `denied_by_approval` 且不崩溃；策略 `should_execute=false`（两轴均显式）⇒ `denied_by_policy`；以上均 `invoked == 0`；**超时**：断言回调收到的 `timeout_ms == max(0, min(parent_remaining, child_limit))` 且沿嵌套链单调不增（不虚构 wall-clock 硬超时保证）；补组合用例：只显式策略轴 + `should_execute=false` ⇒ `no_transport`（既有 `!has_transport` 优先于 outcome）。
- [ ] **AC-A8 工具面零变更；↔ ADR-0099 V7 / D8**：`ToolFaceMode::restricted`/`inherit` 仍确定性拒绝（固定错误码，不静默降级）；`pdk/loop_agent` 不新增宿主 `fs/*`·`shell/*` 转发注册；`tests/test_subengine_security_defaults` 与 `tests/test_subengine_policy_matrix` 保持 PASS；三条 `loop/*` 路径同源生效（不得只改一条）。
- [ ] **AC-A9 发布面 / ABI 判定；↔ ADR-0099 V7 / D2 / D8**：不动 `ToolCallContext` ⇒ 记录「零发布面变更」；追加成员（发布面 `src/common/policy/execution_policy.h`，`PDK_HEADER_DEPS`）⇒ 出 `.rddf/reviews/<change>-abi.md` breaking 判定并记录；独立仓编译探针（C′ 形态）结果记录在 ABI 文件；两种形态均须 `bash tests/test_sync_pdk_contract.sh` 4/4。
- [ ] **AC-A10 基线不减少 + ADR 已立；↔ ADR-0099 V8 / D8**：`ctest --test-dir build-test -LE must_realllm` 总数 ≥ **413**、有效 PASS ≥ **399**（当前实测基线，ADR-0098 落地后；新测试数写入验收报告）；ADR-0099 已签批且其 Verification 有可机判判据 + 证据指针（含「默认夹具不成为传播源」的判据）。

---

## P0 收敛记录（与 improvement 草稿的差异）

> **依据**：ADR-0099 头「AC 映射」行 ——「AC 文本为立项口径：AC-A3 的 grep 基线、AC-A7 的归因、AC-A10 的硬编码 411/397 与本文 V3 / V6 / V8 冲突 ⇒ change 的 P0 MUST 先按本文 D/V 修订这三条 AC」。improvement 原稿（`.rddf/improvements/loop-parent-policy-propagation-channel.md`）**未被修改**（planner single-writer 面）。

| # | improvement 草稿口径 | 本 change 收敛口径（= ADR-0099） | 依据 |
|---|---|---|---|
| 1 | AC-A3 grep 基线「现基线 2，均在 `engine.cpp:113,475`」 | 基线 = **0**（ADR-0098 落地后实测 `grep -rn "make_test_auto_callback(true)" src/ pdk/ include/` = 0；`engine.cpp` 命中 = 0） | D8 / V3（实测 2026-12-26） |
| 2 | AC-A7「transport 为空 / 返回 false / 超时 ⇒ `no_transport`」 | 拆分归因：空 transport ⇒ `no_transport`；非空 callback false / 抛异常 ⇒ `denied_by_approval`；策略 `should_execute=false` ⇒ `denied_by_policy`；超时 = 协作式（`timeout_ms == max(0, min(parent_remaining, child_limit))`，沿链单调不增） | D4 / D7 / V6 |
| 3 | AC-A10 硬编码 **411/397** | 实测基线 **413/399**（2026-12-26 用户确认；`ctest -N` = 413、`ctest -N -LE must_realllm` = 399；任务 2 新增 `examples_agent_simple_smoke` 后 +1） | D8 / V8 |
| 4 | In Scope 第 1 条「**先立 ADR（architect）**」 | ADR-0099 已签批（2026-12-25）⇒ 该步已完成；本 change 直接按 ADR 实施 | ADR-0099 状态行 |
| 5 | AC 文本未挂 ADR V 编号 | 逐条挂 `↔ ADR-0099 V#` 映射（V1→A1 / V2→A2 / V3→A3+A4 / V4→A5 / V5→A6 / V6→A7 / V7→A8+A9 / V8→A10） | ADR-0099 AC 映射行 |

### 载体缺陷与 delta 产出方式（登记给 planner）

- **缺陷 1**：improvement 第 9 行 `**语义要求**` 是 10 个 `|` 分段的散文，违反 D3 载体契约（每条恰好 5 段、多条以 `;;` 分隔）⇒ 官方生成器 fail-loud（实测 `第 1 条（第 9 行）实际 10 段，期望 5 段`）。
- **缺陷 2**：improvement 第 8 行 `**delta**: modified loop-subengine-policy-audit（V3 传播语义由…）` 的**尾注被并入 capability 名** ⇒ 官方脚本算出的落点目录名为 `loop-subengine-policy-audit（V3 传播语义由…）`（实测 `OUTPUT_MODE=target-capability` 输出含括注）。
- **处置**：本 change 的 delta 由 builder **在 change 内直产**（`specs/loop-subengine-policy-audit/spec.md`），并以官方**同一套守卫**校验（`describe_degradation` = 0 退化；5 条 MODIFIED 场景守恒 5/5；`openspec validate --strict` valid）；improvement 文件**未改**。载体缺陷经 `rddf feedback add --kind noted` 登记给 planner。
- **P0 脚本执行偏差（留痕）**：官方 `phase0_approval.sh` 的 delta 生成步因上述缺陷 1 fail-loud（rc=1，脚本自行清理临时文件、未留半成品）⇒ 其后的 proposal / builder-handoff / iteration 三步以**相同代码路径**（`generate_full_proposal.py` 同一函数 / `_lib.builder_handoff` / `iteration.store`）执行完毕；proposal 随后按本 change 的 P0 收敛口径人工补齐（AC-A3/A7/A10 + 收敛记录）。
