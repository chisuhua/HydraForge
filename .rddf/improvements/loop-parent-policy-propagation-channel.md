---
last_feedback_id: feedback-20261226-001
last_feedback_at: '2026-12-26T14:21:42+00:00'
feedback_status: noted
状态: "✅ **已完成并归档**（2026-12-27 归档）"
---

# loop-parent-policy-propagation-channel

**优先级**: 🟠 P2
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: ADR-0097 V3 残余：生产 loop/* 子引擎路径缺父策略/transport 透传通道（须先立 ADR）
**Baseline items**: （无）
**架构依据**: [ADR-0097](../../docs/adr/adr-0097-subengine-capability-approval-audit.md)（D1 两轴分离 / D3 默认安全无逃生口 / D4 宿主工具转发默认关闭且开放须另立 ADR / V3 括注：闭合范围 = 契约层传播，生产父策略通道未建立）、[ADR-0092](../../docs/adr/adr-0092-external-tool-security-defaults.md)（无可答复 transport ⇒ fail-closed）、[ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md)（D5 已否决 TLS 权威 ⇒ 传播通道须显式注入）、[ADR-0023 v1.1](../../docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md)（canonical `meta.error_code` 信封）
**delta**: modified loop-subengine-policy-audit（V3 传播语义由「测试构造的契约层」扩至「生产 `loop/*` 路径的显式注入传播」）
**语义要求**: 父策略与父审批通道 MUST 分轴独立传播 | 子引擎契约的 `approval_mode` 与 `policy` MUST 同向生效（`inherit_parent_policy` ⇒ `policy` 非空；`policy` 缺失 ⇒ 策略轴 `no_policy` fail-closed；`transport` 缺失 ⇒ `no_transport` fail-closed；任一轴缺失 MUST NOT 被另一轴补齐）| 默认行为 MUST NOT 改变 | 未显式注入父策略/transport ⇒ 三条 `loop/*` 路径仍 `deny_without_parent_policy` + `no_transport` 拒绝；宿主默认审批夹具 `make_test_auto_callback(true)` MUST NOT 成为传播源 | 子引擎内需审批调用逐次走父 `IExecutionPolicy::requires_approval` 与父 transport 裁决 | 不得把「进 `loop/*` 那一次审批」当作子内调用的授权 | 工具面 MUST NOT 受影响 | `ToolFaceMode::restricted`/`inherit` 仍确定性拒绝；宿主 `fs/*`·`shell/*` 仍不转发 | 拒绝归因与错误码 MUST 与真因一致 | 父侧拒绝 ⇒ `DenialReason::denied_by_approval`（非 `no_policy`/`no_transport`）+ canonical `meta.error_code` = `PermissionDenied` 在 `loop/*` 工具 JSON、`ToolResult.meta.error_code`、`tool.execution.end`、`tool.audit.completed` 四处一致；父拒绝在多层嵌套的每一层都拒绝且 `caller_source` 逐层可辨

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-27：ADR-0099 D1–D8 实施完成 —— `ToolCallContext` additive 传播载荷 + 两轴显式 provenance（`policy_explicit_` / `transport_explicit_`）+ `apply_loop_subengine_contract` 唯一映射点 + 嵌套深度上限 `kMaxLoopSubengineDepth=4` + 归因/错误码四处一致 + `request_id` 唯一化 + 协作式超时；AC-A1..A10 验收 PASS（新测 13 cases / 224 assertions）；实现 `6d5690df` + `b1ede97e` + `9a4b7ba8`，治理回填 `9c9ca642`；归档 `openspec/changes/archive/2026-12-27-loop-parent-policy-propagation-channel/`；生效契约 `openspec/specs/loop-subengine-policy-audit/spec.md`；verdict cache `.rddf/state/verifier/.ac-verdict-loop-parent-policy-propagation-channel.json`；全量 ctest -LE must_realllm 400/400 PASS（414 total）；sync-pdk contract 4/4 + closure rc=0 + contract face 0 错误）

## metis 结论（2026-12-25 · 立项 gap 分析，预算 1 轮；本轮同时覆盖 `dslengine-default-auto-approve-tighten`）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 真目标不是「补一条测试」，而是让**生产** `loop/run`·`loop/execute_plan`·`loop/meta_loop` 三条路径上的需审批调用**能被父侧策略与父侧审批通道裁决**，而不是一律以 `no_transport` 拒绝；且「有实际作用」的判据易被漏掉 —— 子 registry 里真实存在需审批工具（`meta_loop` 的 `calculate`、`loop/execute_plan` 等），只用 ReadOnly/mock 工具跑就是假绿 | AC 用**至少一个 `requires_approval=true` 的子注册工具**做正反例；隐藏意图写入 Why 与 AC-A1 |
| 最大歧义 P0 | 「父策略」三义（`IExecutionPolicy` / 审批 transport / 两者）；「透传」= 注入还是继承、粒度 per-call 还是 run-scope；「父策略」是否指「父对子工具调用的裁决」而非「父曾批准进 loop 工具」；是否自动传播宿主现有策略 | 四项**默认裁决**（见下「默认裁决」表）：两轴覆盖但分轴独立；**按 invocation 显式注入**（沿现有 `LoopScopeBinding`/`ToolCallContext` 通道，禁 TLS/静态/全局注册表）；子内**逐次**走父判定（不得把「进 loop 那一次审批」当期票）；**不自动传播**（只在宿主显式 opt-in 时传播，否则与现状逐字节一致） |
| 与 B 的强耦合 P0 | 宿主引擎默认审批回调就是 `make_test_auto_callback(true)`（`engine.cpp:113`）⇒ 若把父的 policy+callback 传播进子引擎，等于**把全局 auto-approve 重新引入子引擎**，正面撞 ADR-0097 D3/V4 | **只传播「显式注入的」父策略/transport**；ADR 必须定「如何区分显式注入与默认夹具」（建议 `DSLEngine` 增 `approval_explicitly_injected_` 标志，仅显式注入可被传播）；**依赖段写明 B 先于 A**（或 A 的 ADR 内强制该约束） |
| AC 作用域 | `validate_subengine_contract`（`subengine_contract.h:158-170`）**只在 `inherit_parent_policy` 时检查 `policy`**，其余模式忽略它 ⇒ 只塞 `contract.policy` 而不改 `approval_mode` = **静默 no-op** | 列为首要 slop 风险；AC-A1 要求**运行时行为断言**（父允许⇒执行成功 / 父拒绝⇒拒绝），不接受字段赋值断言 |
| 并发/请求标识 | `approval_handler.cpp:62-64` 的 `request_id` = `session_id + call_count_this_session`，不同子引擎计数各自从 0 起 ⇒ **跨子引擎会撞号** | AC-A6 要求两个并行 loop 调用的 `ApprovalRequest.request_id` **互不相同**，并给出唯一化判据 |
| 嵌套/递归 | 子 registry 注册 `loop/execute_plan`（`register_react_support_tools_for_child`）⇒ 可无限套娃 | AC-A5 要求真实 2 级嵌套 + 深度上限（或 ADR 内写明「不设上限但受隔离面收敛」的论证） |
| 超时归属 | 子侧 `contract.approval_timeout_ms` 默认 300000，可能大于父侧真实超时 | 列入 ADR 必裁项（超时归谁 / 子侧能否大于父侧） |
| 发布面 | `ToolCallContext` 是发布面（`PDK_HEADER_DEPS`）⇒ 传 `shared_ptr<IExecutionPolicy>` / `ApprovalCallback` 涉及类型可见性与 ABI | AC-A9 要求发布面审查 + ABI 判定文件 + `test_sync_pdk_contract.sh` 4/4 |
| AI slop 风险 | 通用「策略透传注册表 / 全局 current-policy」；只塞 `policy` 不改 `approval_mode`（静默 no-op）；新增审批事件 topic / bus 事件传审批；平行新契约结构；改 `ToolFaceMode` 顺便开转发；只改 `loop/run` 一条路径 | 全部进「What Changes · 不做」禁止清单；AC-A8 要求三条路径同源生效（共用 `apply_loop_subengine_contract`） |
| 缺失的验收标准 | 原草案只有「有通道」类软判据 | 补 9 条机判 AC（见下），含默认不变负向（AC-A3/A4）、防空转（AC-A1）、归因（AC-A2）、多层并发超时（AC-A5..A7）、工具面/ABI（AC-A8/A9）、基线（AC-A10） |

### 默认裁决（metis 给出，逐条落进本提案）

1. 「父策略」= 父 `IExecutionPolicy` **与** 父审批 transport **两轴**，但分轴独立：缺任一轴 ⇒ 对应轴 fail-closed，另一轴不得补齐。
2. 「透传」= **按 invocation 显式注入**（沿 `LoopScopeBinding`/`ToolCallContext` 通道捕获并沿嵌套链复制）；禁 TLS / 静态 / 全局注册表（ADR-0096 D5 已否决 TLS 权威）。
3. 子内每个需审批调用**逐次**走父判定；「进 `loop/*` 那一次审批」不作为子内授权（`loop/meta_loop` 宿主侧 `force_approval_always=true`，`pdk_entry.cpp:831-835`）。
4. **不自动传播**宿主现有策略：只在宿主显式 opt-in 时传播；否则保持 `deny_without_parent_policy` + `no_transport`，与现状逐字节一致。
5. 「非测试路径」/传播源判定：只有**显式注入**的 policy/transport 可被传播；宿主默认夹具（`engine.cpp:113,475` 的 `make_test_auto_callback(true)`）永不可成为传播源。

## Why

- **生产侧缺口是实测的**：`pdk/loop_agent/src/pdk_entry.cpp:255-257` —— `apply_loop_subengine_contract` 对三条子引擎创建路径统一写 `approval_mode = deny_without_parent_policy`、`contract.policy = nullptr`、`contract.transport = nullptr` ⇒ 生产 `loop/meta_loop`·`loop/run`·`loop/execute_plan` 的子引擎**拿不到父侧策略与审批通道**，任何需审批调用只能以 `no_transport` 拒绝。
- **ADR-0097 V3 的闭合范围就是这么写的**（2026-12-25 回填，`docs/adr/adr-0097-subengine-capability-approval-audit.md` V3 条括注）：「**限定闭合 = 仅证明显式继承（`inherit_parent_policy` + 共享 policy/transport/sink）时的契约层审批传播**；生产三路径仍为 `policy=nullptr, transport=nullptr`（走 `deny_without_parent_policy` fail-closed，**父策略透传通道未建立**），不等于生产父策略传播已接线；D1–D5 未改，E3.5 范围裁决 (a) 明确不新增该通道，**残余另立 ADR/change**」⇒ 本提案就是那条「另立 ADR/change」的落点。
- **能力缺口是真的**：子 registry 内确有需审批工具（`meta_loop` 子引擎注册 `calculate`，`pdk_entry.cpp:668` `ApprovalPolicy{true,true,false,false}`；子内还注册 `loop/execute_plan`）⇒ 生产路径今天要么无谓拒绝（`no_transport`），要么（若有人日后把宿主默认夹具传下去）变成**未经裁决的自动放行** —— 后者正是 ADR-0097 D3 要防的「假安全」。
- **为什么现在做**：ADR-0097 已签批且 V1–V6 已闭合；这条通道的**缺失**是唯一剩下的结构性缺口，不做的话「子引擎安全闭环」在生产路径上仍是半截。

## What Changes

**In Scope**：

1. **先立 ADR（architect）**，至少裁定：两轴传播语义与缺失时的默认；传播通道选型（`ToolCallContext` 追加成员 vs 新 API）+ 发布面/ABI 判定；`approval_mode` 与 `policy` 的一致性守卫（禁 silent no-op）；**如何排除默认 `make_test_auto_callback(true)` 成为传播源**（建议 `approval_explicitly_injected_` 标志）；拒绝归因与错误码；嵌套深度/防递归；并发 `request_id` 唯一化；超时归属；不碰工具面。
2. **实现（builder）**：宿主侧按 invocation 显式注入父 `IExecutionPolicy` + 审批 transport；`apply_loop_subengine_contract` 在收到显式注入时产出 `approval_mode = inherit_parent_policy` 且 `policy != nullptr`，并把两轴**分别**沿嵌套链复制。
3. **测试**：真实父子（乃至 2 级嵌套）生产路径 E2E + 并发（barrier + 短 timeout）+ 归因与错误码四处一致 + 默认不变负向。

**不做（禁止清单）**：

- ❌ 通用「策略透传注册表」/ `PolicyPropagationRegistry` / 全局 current-policy / TLS 权威（违 ADR-0096 D5）。
- ❌ 只塞 `contract.policy` 而把 `approval_mode` 留在 `deny_without_parent_policy`（**静默 no-op**，AC-A1 以运行时行为堵死）。
- ❌ 新增审批事件 topic / 用 bus 事件「传审批」（bus 只是 sink 适配器，ADR-0097 D3）。
- ❌ 平行新契约结构（另建 `ParentPolicyChannel` / 通用「父上下文转发框架」）；不改 `SubEngineContract` 的既有语义。
- ❌ 改 `ToolFaceMode` 顺便开转发；`restricted`/`inherit` 仍确定性拒绝；宿主 `fs/*`·`shell/*` 仍不转发（ADR-0097 D4/V5 保持）。
- ❌ 空 transport 当「无审批即放行」兜底；把父策略对象 `static_cast` 到子工具面。
- ❌ 只改 `loop/run` 一条路径（三条共用 `apply_loop_subengine_contract`，必须同源生效）。
- ❌ 本提案**不改**全局默认审批夹具（那是 `dslengine-default-auto-approve-tighten` 的范围）；但**必须**保证默认夹具不成为传播源（AC-A4）。

## Acceptance Criteria

- [ ] **AC-A1 防空转（正向运行时行为）**：父侧显式提供 policy+transport 时，同一**需审批**子注册工具：父策略允许且父 transport 返回 true ⇒ 工具执行成功；父策略或父 transport 返回 false ⇒ 拒绝（两条断言缺一不通过；不接受「`contract.policy != nullptr`」这类字段赋值断言）。
- [ ] **AC-A2 拒绝归因与错误信封**：父拒绝 ⇒ `DenialReason::denied_by_approval`（**非** `no_policy`/`no_transport`）；返回 `PermissionDenied`，且 canonical `meta.error_code` 在 `loop/*` 工具返回 JSON、`ToolResult.meta.error_code`、`tool.execution.end` args、`tool.audit.completed` args+meta **四处一致**；审计记录 `policy_result != executed`。
- [ ] **AC-A3 默认不变（负向回归）**：未显式注入时，三条 `loop/*` 路径仍 `deny_without_parent_policy`，需审批调用被拒且 reason=`no_transport`；`grep -rn "make_test_auto_callback(true)" src/ pdk/ include/` 命中数**不新增**（现基线 2，均在 `engine.cpp:113,475`）。
- [ ] **AC-A4 默认夹具不可传播**：宿主以 `DSLEngine` 默认构造（未显式注入审批回调）时，子引擎**不得**获得自动批准 —— 需审批子工具调用被拒且 `invoked == 0`；断言默认 callback 不可能成为传播源。
- [ ] **AC-A5 多层嵌套**：真实 2 级嵌套（宿主 → `loop/run` 子 → 子内 `loop/execute_plan` 孙）中策略沿链生效；每层审计 `caller_source` 可辨层级；父拒绝在**每一层**都拒绝（禁单层直连）。
- [ ] **AC-A6 并发与请求标识**：两路并行 loop 调用（`std::barrier` + 显式短 timeout ≤200ms + 总耗时上限 <5s，禁 `sleep` 轮询）⇒ 无死锁、审批询问与审计次数符合预期，且两个 `ApprovalRequest.request_id` **互不相同**（`approval_handler.cpp:62-64` 现按 `session_id + call_count_this_session` 生成，跨子引擎会撞号 ⇒ 须给唯一化判据）。
- [ ] **AC-A7 transport 不可答复**：transport 为空 / 返回 false / 超时 ⇒ 子引擎 fail-closed 拒绝，reason=`no_transport`，`invoked == 0`；父回调抛异常等价于拒绝而非崩溃。
- [ ] **AC-A8 工具面零变更**：`ToolFaceMode::restricted`/`inherit` 仍确定性拒绝（固定错误码，不静默降级）；`pdk/loop_agent` 不新增宿主 `fs/*`·`shell/*` 转发注册；`tests/test_subengine_security_defaults` 与 `tests/test_subengine_policy_matrix` 保持 PASS；三条 `loop/*` 路径同源生效（不得只改一条）。
- [ ] **AC-A9 发布面 / ABI 判定**：不动 `ToolCallContext` ⇒ 记录「零发布面变更」；追加成员（发布面 `src/common/policy/execution_policy.h`，`PDK_HEADER_DEPS`）⇒ 出 `.rddf/reviews/<change>-abi.md` breaking 判定并记录。两种形态均须 `bash tests/test_sync_pdk_contract.sh` 4/4。
- [ ] **AC-A10 基线不减少 + ADR 已立**：`ctest --test-dir build-test -LE must_realllm` 总数 ≥ **411**、有效 PASS ≥ **397**（新增测试数写入验收报告）；ADR 已签批且其 Verification 有可机判判据 + 证据指针（含「默认夹具不成为传播源」的判据）。

## Capabilities

- 从「生产 `loop/*` 的子引擎拿不到父策略 ⇒ 需审批调用一律 `no_transport` 拒绝」变成「宿主显式注入时，子内需审批调用由父侧策略 + 父侧审批通道逐次裁决，结论与归因可断言」。
- 审批结论的**归属**从「子引擎自己的默认」变成「父侧的裁决」；拒绝原因（`denied_by_approval` vs `no_policy`/`no_transport`）不再靠猜。
- 「默认不变」从约定变成机判守卫（默认路径与默认夹具都不可传播）。
- 子引擎安全闭环在生产路径上从「半截」变成「契约 + 证据 + ADR 三层齐备」。

## Impact

- **改动面**：`docs/adr/adr-0098-*.md`（新 ADR，architect）｜`pdk/loop_agent/src/pdk_entry.cpp`（`apply_loop_subengine_contract` + 三条调用点的注入通道）｜`src/core/engine.h/.cpp`（显式注入标志与 opt-in API 收口，与 B 共用面）｜`include/agenticdsl/pdk/...` + `src/common/policy/...`（若追加 `ToolCallContext` 成员 ⇒ 发布面 + ABI）｜`tests/`（新增生产路径 E2E + 并发 + 多层嵌套）
- **风险**：① **A/B 耦合** —— 若传播了宿主默认夹具 ⇒ 等于把全局 auto-approve 引入子引擎（正面撞 ADR-0097 D3/V4）⇒ AC-A4 必测；② **静默 no-op** —— 只塞 `policy` 不改 `approval_mode` 时 `validate_subengine_contract` 不报错 ⇒ AC-A1 以运行时行为堵死；③ **request_id 撞号**（`approval_handler.cpp:62-64`）⇒ 并发下审批可能互相错配；④ **递归套娃**（子 registry 注册 `loop/execute_plan`）⇒ 需深度上限或 ADR 论证；⑤ **发布面/ABI**（`ToolCallContext`）⇒ 独立仓需同步；⑥ 与 B 的顺序（建议 B 先）。
- **估时**：ADR（含 oracle→critic 双审）1–2 天；实现（注入通道 + 嵌套复制 + 唯一化 + 深度上限）1–2 天；测试（生产路径 E2E + 并发 + 多层）1–2 天 ⇒ 合计 **3–6 天**（不含 B）。
- **依赖**：**依赖 `dslengine-default-auto-approve-tighten`（B）先落地**，或本 change 的 ADR 内强制「仅显式注入可传播」且默认夹具永不可传播；依赖 ADR-0097（不改 D1–D5 决策）；依赖 ADR-0092/0096/0023 的既有口径。

## Feedback

### feedback-20261226-001

- **source**: rdd-builder
- **kind**: noted
- **created_at**: 2026-12-26T14:21:42+00:00
- **resolution**: open

#### Body

载体缺陷（不阻断本 change，与 dslengine-default-auto-approve-tighten 同形）：(1) 第 9 行 **语义要求** 是 10 个 | 分段的散文，违反 D3 载体契约（每条恰好 5 段、多条以 ;; 分隔）⇒ 官方 generate_full_proposal.py fail-loud（实测「第 1 条（第 9 行）实际 10 段，期望 5 段」）；(2) 第 8 行 **delta**: modified loop-subengine-policy-audit（V3 传播语义由…）的尾注被并入 capability 名 ⇒ 官方脚本算出的落点目录名被污染（实测 OUTPUT_MODE=target-capability 输出含括注）。处置：本 change 的 delta 由 builder 在 change 内直产 specs/loop-subengine-policy-audit/spec.md，已过官方形态守卫 describe_degradation=0 + 场景守恒 5/5 + openspec validate --strict valid；improvement 的决策内容未被改动。请求 planner 后续把载体拆成 ;; 分隔的 5 段需求、**delta** 值收敛为纯 capability 名。
