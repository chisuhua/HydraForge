# ADR-0099: 生产 loop 子引擎路径的父审批传播通道（显式注入 + 两轴独立 + 完整保真 transport）

**日期**: 2026-12-25
**状态**: ✅ Approved（2026-12-25 作者批准（用户指令收口；显式覆盖 24h cooling-off）；审稿记录见 `.rddf/reviews/adr-0099-loop-parent-policy-propagation-review.md`；关联 change 已立项并归档）
✅ tracking: shipped（2026-12-27 归档：`openspec/changes/archive/2026-12-27-loop-parent-policy-propagation-channel/`）
**作者**: HydraForge Solo Dev（build agent 代拟）
**父决策**: [ADR-0097](adr-0097-subengine-capability-approval-audit.md)（D1 两轴分离 / D3 默认安全无逃生口 / D4 转发默认关闭 / V3 括注登记的残余）、[ADR-0092](adr-0092-external-tool-security-defaults.md)（无可答复 transport ⇒ fail-closed；D6 不得出现第三处审批判据）、[ADR-0098](adr-0098-global-approval-default-tighten.md)（**前置**：默认审批面收紧 + 唯一显式 callback 注入 API；`DenialReason::denied_by_policy` 结构化归因）
**关联文档**: [ADR-0023 v1.1](adr-0023-v1-1-amendment-tool-error-envelope.md)（canonical `meta.error_code` 信封）、[ADR-0096](adr-0096-loop-execution-scope-authority.md)（D5 已否决 TLS 权威 ⇒ 通道须显式注入）；提案 `.rddf/improvements/loop-parent-policy-propagation-channel.md`（metis 1 轮 gap 分析落「metis 结论」段）
**关联 change**: `openspec/changes/archive/2026-12-27-loop-parent-policy-propagation-channel/`（2026-12-26 立项；实现 `6d5690df` + `b1ede97e` + `9a4b7ba8` 分支 `openspec/loop-parent-policy-propagation-channel`；治理回填 `9c9ca642`；验收 `.rddf/reviews/loop-parent-policy-propagation-channel-verify.md`；ABI `.rddf/reviews/loop-parent-policy-propagation-channel-abi.md`；verdict `.rddf/state/verifier/.ac-verdict-loop-parent-policy-propagation-channel.json`）
**AC 映射**: D1 ↔ AC-A1｜D2 ↔ AC-A9｜D3 ↔ AC-A3 + AC-A4｜D4 ↔ AC-A2｜D5 ↔ AC-A5｜D6 ↔ AC-A6｜D7 ↔ AC-A7｜D8 ↔ AC-A8 + AC-A10（AC 定义见 `openspec/changes/archive/2026-12-27-loop-parent-policy-propagation-channel/proposal.md` §Acceptance）。✅ **change 的 P0 已按本文 D/V 修订 AC-A3 / AC-A7 / AC-A10 三条冲突口径**（基线 0；归因拆分为 `no_transport` / `denied_by_approval` / `denied_by_policy`；基线 413/399 ⇒ 实测 414/400）⇒ 冲突消解完毕，**以 change 的 AC 文本为准**。
**审稿记录**: `.rddf/reviews/adr-0099-loop-parent-policy-propagation-review.md`

---

## 背景与问题

- **实测的生产缺口**：`pdk/loop_agent/src/pdk_entry.cpp:248-265` —— 三条子引擎创建路径（`loop/meta_loop`·`loop/run`·`loop/execute_plan`）统一 `apply_loop_subengine_contract` 写 `approval_mode = deny_without_parent_policy`、`contract.policy = nullptr`、`contract.transport = nullptr` ⇒ 生产路径的子引擎**拿不到父侧策略与审批通道**，任何需审批调用只能以 `no_transport` 拒绝。
- **ADR-0097 V3 的闭合范围就是这么写的**（2026-12-25 回填）：「**限定闭合 = 仅证明显式继承（`inherit_parent_policy` + 共享 policy/transport/sink）时的契约层审批传播**；生产三路径仍为 `policy=nullptr, transport=nullptr`（走 `deny_without_parent_policy` fail-closed，**父策略透传通道未建立**），D1–D5 未改，E3.5 范围裁决 (a) 明确不新增该通道，残余另立 ADR/change」⇒ 本 ADR 就是那条「另立 ADR」的落点。
- **能力缺口是真的**：子 registry 内确有需审批工具（`meta_loop` 子引擎注册 `calculate`，`pdk_entry.cpp:662-668` `ApprovalPolicy{true,true,false,false}`；子内还注册 `loop/execute_plan`）⇒ 生产路径今天要么无谓拒绝（`no_transport`），要么（若日后把宿主默认回调传下去）变成**未经裁决的自动放行** —— 后者正是 ADR-0097 D3 要防的「假安全」。
- **传输载荷必须完整保真**：现有真实 transport 会读 `ApprovalRequest.meta.approval.force_approval_always`（`src/common/policy/approval_transport.cpp:27-33`）；窄字段桥若丢失该位（默认 `false`），父侧 Yolo 回调会**不询问直接放行**（`session.destroy` 带强制审批位，`src/core/engine.cpp:140-141`；`meta_loop` 路径的 `apply_meta_loop_tool_whitelist` 会剔除 `session.*`（`pdk_entry.cpp:655-661`），但 `loop/run`（`pdk_entry.cpp:1149,1159`）与 `loop/execute_plan`（`pdk_entry.cpp:543,549`）子引擎走 `clear_default_builtin_tools`（`pdk_entry.cpp:271-278`）**不剔** `session.*`，经 `from_markdown` 全量构造携带该工具）；若适配器对未知字段全取保守值，则退化成「什么都问/什么都拒」。两种都不是「少写一个适配器」的代价，而是未裁决的授权语义变化 ⇒ 不接受有损桥。
- **发布面实情（已核对）**：`ToolCallContext` 定义在 `src/common/policy/execution_policy.h`，经 `PDK_HEADER_DEPS` **已发布**（`scripts/sync-pdk.sh:62-72`）。`ApprovalRequest`/`ApprovalCallback` 在 `include/agenticdsl/policy/approval_types.h`、`IExecutionPolicy` 在 `include/agenticdsl/policy/iexecution_policy.h` —— **两者当前都不在发布清单**（不在 `PDK_CONTRACT_DEPS` 的 17 个 contract 头，也不在 `PDK_EXTRA_PUBLIC_HEADERS` 或 `PDK_HEADER_DEPS`）。「17 头」= **`PDK_CONTRACT_DEPS` 的 contract 头数**（`tests/test_sync_pdk_contract.sh` 断言 1 锁定），**不是**独立仓总发布头数；独立仓另有 `PDK_EXTRA_PUBLIC_HEADERS`（当前 6 条，`scripts/sync-pdk.sh:74-92`）。`src/common/policy/execution_policy.h` 只是值类型（`ToolMetadata`/`ToolCallContext`/...），不含 `IExecutionPolicy` 接口定义。
- **正在用 `ToolCallContext` 的加法先例**：`llm_provider_resolver` / `run_ledger` / `subengine_audit_sink` 等都是同一结构的 additive 成员（`execution_policy.h:291-306`），最近一次（`subengine_audit_sink`）已判过 ABI breaking（`.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`）。
- **契约/执行的既有真值表必须对齐**：`approval_mode = deny_without_parent_policy` 时执行器把任何拒绝优先归为 `no_transport`（`src/modules/executor/node_executor.cpp:934-943`）；`inherit_parent_policy` + `policy == nullptr` 会在**创建期**被 `validate_subengine_contract` 以 `out_reason="no_policy"` 拒绝（`src/common/policy/subengine_contract.h:158-169`）⇒「只注入 transport」必须选定是创建期还是执行期拒绝，不能混写。
- **策略三方法的语义（实现为准）**：`requires_approval=false` = **无需审批 ⇒ 放行**（`approval_handler.cpp:51-54`）；`can_skip=true` = **跳过审批 ⇒ 放行**（`:45-49`）；`should_execute=false` = **策略拒绝执行**（Plan 模式，`:40-43`）。
- **`ApprovalCallback` 是布尔返回**：非空回调返回 `false` 无法区分「显式拒绝 / 超时 / 不可答复（nullopt）」；空回调（`!callback_`）是「无 transport」的唯一可判信号（`approval_handler.cpp:56-59`）。
- **嵌套是真实生产形态**：仓库已有「`loop/run` 子引擎 → 子内 `loop/execute_plan` 孙引擎」两级用例（`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1575-1623`）⇒ 深度上限不得小于 2。
- **现有超时是协作式的**：`ApprovalHandler` 只把 `timeout_ms` 传给同步回调，无 watchdog（`src/common/policy/approval_handler.cpp:75`）；transport 契约要求实现方「用该整数给自己的等待封顶」（`src/common/policy/approval_transport.h:39-46`）。⇒ 不配合的永久阻塞回调不会被现有机制救回。
- **现有 `request_id` 生成有重复面**：子引擎 `NodeExecutor` 每次新建 `ToolCallContext` 且**不填 `session_id`**（`node_executor.cpp:883-895`）⇒ 走 `generate_request_id("req")`（进程内时间戳 + 原子计数）；非空 session 分支是 `session_id + "-" + call_count_this_session`，而 `call_count_this_session` 的生产点只有 `NodeExecutor`（`:884`），`ToolCoordinator` 沿用调用方 context（`tool_coordinator.cpp:460-464,759`）⇒ 非空 session 且计数不变的连续审批可重复得到 `session-0`。全仓无基于 `request_id` 的响应关联基础设施（`approval_types.h:68-82`）⇒ 确认风险是**审计关联冲突**。
- **审计归因键目前会撞**：`caller_source` = `origin.parent_tool + ":" + subengine_kind`（`node_executor.cpp:1058-1061`），`tool_call_id` 只取节点路径（`:1068`）⇒ 多层同名 `execute_plan` 或相同 `/main/...` 路径会撞键。
- **与 ADR-0098 的前置互锁**：0098 落地后非测试面 `make_test_auto_callback(true)` 调用点归零、`engine.cpp` 零命中；本 ADR 不得以旧基线（命中 2）为「不新增」基线，ctest 基线也必须取 0098 落地后的实测值。0098 的唯一显式 callback 注入 API 与 `set_execution_policy` 会重建 handler（`engine.cpp:471-476`）⇒ 两轴的显式 provenance 与 setter 顺序必须在此定死。
- **需要裁决的**：① 两轴传播语义与缺轴的创建期/执行期语义；② 通道选型（完整保真）与发布面/ABI；③ 显式注入 provenance 与 setter 组合；④ 拒绝归因与错误码；⑤ 多层嵌套与深度上限；⑥ 并发下 `request_id` 与审计复合键；⑦ 协作式超时归属；⑧ 工具面零变更与实施前置。

## 决策

### D1 — 两轴独立传播；缺轴语义分「创建期 / 执行期」两段定死

- 传播**两个互不替代的轴**：策略轴（`IExecutionPolicy` ⇒ `requires_approval`/`can_skip`/`should_execute`）与 transport 轴（`ApprovalCallback`，完整保真）。
- **任一轴缺失 ⇒ 该轴 fail-closed**，另一轴不得补齐。**创建期**与**执行期**的语义按下表逐行定死（`apply_loop_subengine_contract` 是三条路径共用的唯一映射点；禁止只塞 policy 不改 `approval_mode` 的静默 no-op）：

| 父侧显式注入状态（D3） | 子契约 `approval_mode` | `contract.policy` | `contract.transport` | 创建子引擎 | 子内需审批调用 |
|---|---|---|---|---|---|
| 两轴都未显式注入（默认） | `deny_without_parent_policy` | `nullptr` | `nullptr` | 成功 | 拒绝，归因 `no_transport`（与现状逐字节一致） |
| 策略轴 + transport 轴都显式 | `inherit_parent_policy` | 父 policy | 父 callback（完整保真） | 成功 | 走父三步策略；需审批 ⇒ 调用父 callback：`true` ⇒ 执行；`false`/抛异常 ⇒ 拒绝 `denied_by_approval` |
| 只显式策略轴（transport 缺） | `inherit_parent_policy` | 父 policy | 空 | 成功 | 策略判定：`can_skip`/`requires_approval=false` ⇒ 放行；需审批 ⇒ 第四步无 callback ⇒ 拒绝 `no_transport` |
| 只显式 transport 轴（策略缺） | `inherit_parent_policy` | `nullptr` | 父 callback | **拒绝**（`validate_subengine_contract` ⇒ `out_reason=no_policy`） | 子引擎未创建（`invoked==0`）；loop/* 工具 JSON `error_code=PermissionDenied` + `reason=no_policy` |

- 「显式注入状态」由 D3 的两轴 provenance 标志计算：`propagation_requested = policy_explicit || transport_explicit`；`!propagation_requested` ⇒ 第一行（默认不变）。
- **创建期拒绝的 reason 外传与错误码分支**：`DSLEngine::apply_subengine_contract` 只回 `bool`（`engine.cpp:482-487` 的 `out_reason` 仅 LOG_WARN）⇒ 追加**非发布面**可选出参 `std::string* out_reason = nullptr`（`engine.h` 为内部头，源码兼容）。loop/* 工具按 `out_reason` 分支：`no_policy` / `max_nesting_depth`（授权/安全拒绝）⇒ JSON `error_code=PermissionDenied` + `reason=<out_reason>`；其余注入失败（缺审计 sink 等配置错误）⇒ 保持既有 `InvalidParams`（`pdk_entry.cpp:545,741,1152`）。
- 策略三方法的含义按实现定死：`should_execute=false` ⇒ 拒绝；`can_skip=true` ⇒ 放行；`requires_approval=false` ⇒ **放行**（不是拒绝）。
- 传播**只影响审批面**；工具面判定完全不在本 ADR 范围（D8）。

### D2 — 通道 = `ToolCallContext` 追加**一个** additive 成员，载荷**完整保真**（前向声明 + 发布头 alias）

- 载体 = `ToolCallContext`（既有 per-invocation 通道；三条 `loop/*` 路径已用 `register_tool_function_contextual` + `binding_from_tool_context` 捕获，`pdk_entry.cpp:220-228,725,1078`），追加**一个**聚合成员（一次 ABI breaking，而非多次）。
- 载荷（`parent_approval` 组件的语义字段，具体字段名由实现定）：
  1. 策略轴：`std::shared_ptr<IExecutionPolicy>`（`IExecutionPolicy` 可**前向声明**，无需发布 `iexecution_policy.h`）；
  2. transport 轴：**完整** `ApprovalCallback`（`std::function<bool(const ApprovalRequest&, int timeout_ms)>`）；
  3. 两轴各自的显式 provenance 标志（D3）；
  4. 嵌套深度（D5）；
  5. 截止时间（D7）；
  6. 传播链标识（D6 审计复合键）。
- **完整保真**：子 `ApprovalHandler` 构造的 `ApprovalRequest`（tool_name / 完整 `meta` / 完整 `ctx` / preview / request_id / created_at）**原样**到达父回调；父侧裁决看到与宿主直接调用同一保真度的请求。不做任何字段摘要/重建。
- **发布面 = C′ 形态**：在已发布的 `execution_policy.h` 中 **前向声明** `struct ApprovalRequest;`，并把 `ApprovalCallback` 别名定义在该头（`approval_types.h` 复用同一别名，保持单一定义）；`ToolCallContext` 只保存/转发放置该别名。插件侧不解构 `ApprovalRequest` 时**无需**新增 include。
  - `PDK_CONTRACT_DEPS` 17 条**不变**（`test_sync_pdk_contract.sh` 4/4）。
  - 若独立仓消费者需要**实现**回调（需解构 `ApprovalRequest`）⇒ 把 `approval_types.h` 加入 `PDK_EXTRA_PUBLIC_HEADERS`（它不在 17 头清单内，加它不改变 17）；是否加入由**独立仓编译探针**的结果决定。
  - **实施前置探针**：builder 必须先跑独立仓编译探针确认 C′ 形态在 standalone 仓可编译；探针失败 ⇒ 按上面「加入 extra-public」处理并重测；探针结果写入 change 的 ABI 判定文件。
  - 若 `IExecutionPolicy` 前向声明在独立仓不成立 ⇒ 同样经 `PDK_EXTRA_PUBLIC_HEADERS` 发布 `iexecution_policy.h`（非 contract 17 头）。
- **门控只作用于审批两轴**（D3）：策略指针 / transport / 两轴 provenance 仅在对应轴显式注入时填充；**`depth` / `chain` 是结构元数据，不受门控** —— 每次 `loop/*` 调用都携带（根宿主 depth=0），默认链同样受 D5 深度上限与 D6 审计复合键约束。`deadline` 仅当 transport 轴显式时填充（无 transport 时无审批调用可超时）。
- **填充点**：`NodeExecutor` 构造 per-invocation `ToolCallContext` 处（`node_executor.cpp:883-895`）—— 宿主引擎填两轴（来自自身 provenance 标志/显式通道）与 `depth`/`chain`（宿主 depth=0、空链）；子引擎填两轴（来自契约注入时记录的 `SubEngineRuntimeContext`）与 `depth`/`chain`（来自 `SubEngineOrigin`，契约注入时写入）；`binding_from_tool_context`（`pdk_entry.cpp:220-228`）只读不写。
- **沿嵌套链复制**：子引擎把收到的载荷原样传给它的下一层（per-invocation 复制，不共享可变状态）。

### D3 — 两轴各自的显式 provenance；默认夹具永不可成为传播源；与 ADR-0098 的 setter 组合

- 宿主 `DSLEngine` 维护两个独立 provenance 标志：
  - `policy_explicit_`：**仅**由显式调用 `set_execution_policy(PolicyMode)` 置位（构造器默认 `PolicyFactory::create(Agent)` **不算**显式）；
  - `transport_explicit_`：**仅**由 ADR-0098 D3 的唯一显式 callback 注入 API（`set_approval_callback(ApprovalCallback)`）传入**非空** callback 置位；传入空 callback = 重置为无通道且标志清 `false`。
- **默认夹具永不可传播**：默认构造（两标志均 `false`）⇒ `propagation_requested=false` ⇒ 不传播（子契约 `deny_without_parent_policy` + `policy=nullptr` + `transport=nullptr`）；ADR-0098 落地后默认 callback 为空，旧测试夹具不在非测试面 ⇒ 双重保险。
- **组合规则（与 ADR-0098 D3 的 4 条逐条对齐/补全）**：
  1. 契约绑定的引擎（`subengine_ctx_` 非空）上调用宿主 setter / `set_execution_policy` ⇒ **失败且不改状态**；
  2. `set_execution_policy` 在已有显式 callback 时**保持**该 callback，并置 `policy_explicit_=true`；
  3. 重复注入 = 覆盖；空 callback = 重置（`transport_explicit_=false`）；
  4. 只允许在**无在途 `run()`** 时修改；
  5. **顺序**：先 `set_approval_callback(cb)` 后 `set_execution_policy(mode)`、或反之，最终两标志都须为 `true` 才能同时传播两轴（`set_execution_policy` 不覆盖 callback，见规则 2）；
  6. **只显式 callback、未显式 policy**：策略轴缺 ⇒ 按 D1 第四行**创建期拒绝** `no_policy`（不得静默回落到构造器默认策略）；
  7. **只显式 policy、未显式 callback**：按 D1 第三行，需审批 ⇒ 执行期 `no_transport`。
- **门控边界**：`propagation_requested` 只门控**审批两轴**；`depth`/`chain` 结构元数据始终携带（见 D2）⇒ 深度上限 / 审计复合键对默认链（两轴都未注入）同样生效 —— 防止「默认模式可无限套娃」的静默失效。
- `PolicyMode::Yolo` **不视为** opt-in（仍有 `force_approval_always` floor）；本 ADR 不改 Yolo 语义。
- **前置**：本 ADR 依赖 ADR-0098 落地（唯一显式 callback 注入 API + 非测试面默认夹具归零）；**若 ADR-0098 未落地 ⇒ 本 ADR 不得实施**。

### D4 — 归因与错误码：逐行定死（空 transport / false / 异常 / 策略拒绝 / 创建期）

| 触发条件 | 层 | `DenialReason` | wire `error_code` | 审计 `policy_result` |
|---|---|---|---|---|
| 两轴都未显式注入（默认） | 执行期 | `no_transport`（既有 ADR-0097 真值表） | `PermissionDenied` | `no_transport` |
| 只显式 transport 轴（策略缺） | **创建期** | 无（子引擎未创建；`out_reason=no_policy`） | loop/* JSON `PermissionDenied` + `reason=no_policy` | `no_policy`（创建期写父侧 `binding.audit_sink`） |
| 只显式策略轴（transport 缺）+ 需审批 | 执行期 | `no_transport` | `PermissionDenied` | `no_transport` |
| 只显式策略轴（transport 缺）+ `should_execute=false` | 执行期 | `no_transport`（既有三格优先级先于 outcome：`!has_transport` 先命中） | `PermissionDenied` | `no_transport` |
| 父回调返回 `false`（含超时 / 不可答复 —— 布尔回调无法区分） | 执行期 | `denied_by_approval` | `PermissionDenied` | `denied_by_approval` |
| 父回调抛异常 | 执行期 | `denied_by_approval`（捕获，视为拒绝；子引擎不得崩溃） | `PermissionDenied` | `denied_by_approval` |
| 父策略 `should_execute=false`（两轴均显式） | 执行期 | `denied_by_policy`（ADR-0098 D2 的 additive 归因；`DenialReason::denied_by_policy`） | `PermissionDenied` | `denied_by_policy` |
| 父策略 `can_skip=true` 或 `requires_approval=false` | 执行期 | 放行（不调用 callback） | — | `executed` |

- **不虚构 `no_transport`**：非空 callback 返回 `false` 一律归 `denied_by_approval`；区分「拒绝 / 超时 / 不可答复」需扩展 callback 结果类型 ⇒ 登记为**残余**（不在本 ADR 内）。
- **错误码四处一致**（口径同 ADR-0097 V2）：`loop/*` 顶层 JSON `error_code`、`ToolResult.meta.error_code`、`tool.execution.end` args、`tool.audit.completed` args+meta 均为 `PermissionDenied`；raw loop JSON 检查顶层 `error_code`，转为 `ToolResult` 后再检查 canonical `meta.error_code`（两个投影点不混写）。
- **子引擎既有三格优先级先于 outcome 映射**（`deny_without_parent_policy ⇒ no_transport`、`!has_transport ⇒ no_transport`、`!has_policy ⇒ no_policy`，`node_executor.cpp:935-943` **不改**）；`denied_by_policy` 仅在 `approval_mode=inherit_parent_policy` + `has_policy` + `has_transport` 都成立（三格均不命中）且 `outcome=denied_by_policy`（即父策略 `should_execute=false`）时取；其余格语义不动（ADR-0098 D2 同口径）。
- **创建期两类拒绝的审计口径一致**：`no_policy`（D1 第四行）与 `max_nesting_depth`（D5）都向 `binding.audit_sink`（若提供；否则新建 per-invocation `InMemoryAuditSink`）写 `SubEngineAuditRecord`：`tool` = 当前 `loop/*` 工具名、`policy_result` = reason、`caller_source` = 完整链（D6）、`trace_id` = `run_scope_id`、`tool_call_id` = `node_path`；sink 写失败 ⇒ 仍 fail-closed（返回错误、不创建子引擎）。

### D5 — 嵌套传播 + 深度上限（N=4，根计数，三态，创建期拒绝）

- 传播载荷携带 `depth`（宿主 = 0；每个创建的子引擎 = 父 depth + 1）与传播链标识（D2：结构元数据，**不受两轴门控**）；三条路径同源生效（共用 `apply_loop_subengine_contract`）。
- **适用范围**：对**所有** `loop/*` 子引擎创建生效 —— 不论两轴是否显式注入（默认链同样受限）；缺 `depth`（非经 `NodeExecutor` 构造的直调路径）按 depth=0 处理。**检查顺序**：先深度检查（`max_nesting_depth`），再 `validate_subengine_contract`（`no_policy` 等）。
- **`kMaxLoopSubengineDepth = 4`**（编译期常量，写入实现与 ADR）：根宿主 = 深度 0 ⇒ 允许创建的子引擎深度 ≤ 4；深度 4 的引擎再调用 `loop/*` 创建下一层（所求 depth 5）⇒ **拒绝**。
  - N=4 ≥ 2：既有生产两级用例（`loop/run` → `loop/execute_plan`）必须继续可用（不得回归）。
  - 调整 N = **改本 ADR 的决策**（更新 ADR / 另立 ADR）；不得提供 runtime 配置/env 放宽。
  - 与 `max_subgraph_depth` 的预算语义**不同**：后者耗尽时 `success=true` 优雅收尾（`execution_result.h`）；本上限是**创建期 fail-closed 拒绝**，不得复用预算语义。
- **创建期拒绝**：`apply_loop_subengine_contract` 返回固定 reason `max_nesting_depth`；loop/* 工具 JSON `ok:false`、`error_code:"PermissionDenied"`、`reason:"max_nesting_depth"`；**不创建**下一层子引擎（`invoked==0`）。
- **审计**：向 `binding.audit_sink`（若提供；否则新建 per-invocation `InMemoryAuditSink`）写一条 `SubEngineAuditRecord`：`tool` = 当前 `loop/*` 工具名、`policy_result` = `max_nesting_depth`、`caller_source` = 完整传播链（D6）、`trace_id` = `run_scope_id`、`tool_call_id` = `node_path`；sink 写失败 ⇒ 仍 fail-closed（返回错误、不创建子引擎）。

### D6 — `request_id` 唯一化 + 审计复合键

- **`request_id`**：`ApprovalHandler` 的**所有**路径（含非空 session）一律用进程内唯一生成器 `generate_request_id("req")`（`steady_clock` + 原子计数，`approval_handler.cpp:15-22`）；**废止** `session_id + "-" + call_count_this_session` 分支。`session_id` / `run_scope_id` / 传播链作为**独立归因字段**保留，不作唯一性来源。
- **审计复合键** = `(run_scope_id, caller chain, node_path)`：`caller_source` 须携带**完整传播链**（含深度，如 `loop/run:run#1 -> loop/execute_plan:execute_plan#2`），而非现有 `parent_tool + ":" + subengine_kind` 两段拼接；`trace_id` = `run_scope_id`；`tool_call_id` = `node_path`。多层同名 `execute_plan` + 相同 `/main/...` 节点路径不得撞键。
- 审批去重沿用既有 per-node memo（`in_flight` / `audit_in_flight`，`node_executor.cpp:858-880,1036-1070`），**不新增**第三套去重机制。
- 范围：进程内唯一（sync callback 同进程）；跨进程不受本 ADR 约束。
- 实现时同步更新 `include/agenticdsl/policy/approval_types.h:48` 的过期注释（`request_id` 生成口径：「executor 层生成（UUID 或 policy-call_count_this_session）」在 D6 废止该分支后已过期）。

### D7 — 超时是**协作式**（effective timeout 取父剩余与子上限的较小者），不保证 watchdog

- 传播载荷携带绝对 `deadline`（`steady_clock` time_point）：每层传播时 `new_deadline = min(parent_deadline, now + layer_limit)`；子 `ApprovalHandler` 的 `default_timeout_ms = max(0, min(contract.approval_timeout_ms, remaining_until_deadline))`。
- transport 实现 MUST 遵守传入的 `timeout_ms` 上界（既有契约，`approval_transport.h:39-46`）；**不配合、永久阻塞的回调不会被超时救回** —— 本 ADR **不**提供硬超时/watchdog 保证；若需要拦截不配合回调 ⇒ 另立 ADR（watchdog、迟到结果处理、生命周期）。
- 父回调抛异常 ⇒ 捕获并视同拒绝（D4），子引擎不得崩溃。

### D8 — 工具面零变更 + 实施前置 + 基线

- **工具面不动**：`ToolFaceMode::restricted`/`inherit` 仍确定性拒绝；宿主 `fs/*`·`shell/*` 仍**不转发**（ADR-0097 D4/V5 保持）；本 ADR 不新增 `ToolFaceMode` 取值。
- **发布面/ABI**：D2 的成员追加 ⇒ **ABI breaking**（`sizeof(ToolCallContext)` 变；源码兼容）⇒ 出 `.rddf/reviews/<change>-abi.md` 判定并记录；`PDK_CONTRACT_DEPS` 17 头不变（`test_sync_pdk_contract.sh` 4/4）；独立仓编译探针 + 独立仓构建/ctest/examples；`tools/check_pdk_closure.py` 与 `scripts/verify_pdk_contract_face.sh` 通过。
- **实施前置**：ADR-0098 已落地（D3 依赖其唯一显式 callback 注入 API 与 `DenialReason::denied_by_policy`）+ 本 ADR 已签批（V1–V8 有可机判判据）。
- **基线**：`make_test_auto_callback(true)` 非测试面守卫基线 = **ADR-0098 落地后的零基线**（`src/`·`pdk/`·`include/` 调用点 = 0、`engine.cpp` = 0），不是旧的“命中 2”；全量 ctest 基线取 ADR-0098 落地后的**实测 N/P**（只增不减），实测值写入验收报告。

## 选项对比

| 选项 | 结论 | 理由 |
|---|---|---|
| **A（= C′）. `ToolCallContext` 追加单个 additive 组件；载荷 = 策略指针 + 完整 `ApprovalCallback`（发布头前向声明 `ApprovalRequest` + alias）；两轴 provenance + depth + deadline + chain** | ✅ 采纳 | 完整保真（不丢 `meta.approval` 等 ⇒ 无 fail-open/过度拒绝）；contract 17 头不变；一次 ABI breaking；独立仓编译探针前置 |
| B. 窄桥（字符串/字段摘要重建请求；旧草案 A） | ❌ 否决 | 丢失 `force_approval_always` 等字段 ⇒ 合法配置下 **fail-open**（`loop/run`/`loop/execute_plan` 子引擎携带 `session.destroy`；`approval_transport.cpp:27-33`）或全保守化拒绝 ⇒ 授权语义被改写 |
| C. 直接把 `approval_types.h` 加入 `PDK_CONTRACT_DEPS`（17→18） | ❌ 否决 | 扩大 contract 头清单；C′ 已避免该代价（需发布类型时走 `PDK_EXTRA_PUBLIC_HEADERS`，不改 17） |
| D. 新增策略透传注册表 / 全局 current-policy / TLS 权威 | ❌ 否决 | 违 ADR-0096 D5（已否决 TLS）+ ADR-0097 D5；通用框架型 slop |
| E. 新增审批事件 topic / bus 事件传审批 | ❌ 否决 | 无同步 request/response 关联原语（`approval_types.h:68-82`）；bus 只是 sink 适配器 |
| F. 新增平行契约结构（`ParentPolicyChannel` / 通用父上下文转发框架） | ❌ 否决 | 制造第二套子引擎契约 ⇒ 校验/审计/生命周期重写一遍 |
| G. 改 `ToolFaceMode` 顺便开转发 / `static_cast` 父策略到子工具面 | ❌ 否决 | 撞 ADR-0097 D4/V5 与 D1 两轴分离 |
| H. 自动传播宿主现有策略（无需 opt-in） | ❌ 否决 | 把默认策略变成子引擎新授权面 ⇒ 撞 ADR-0097 D3/D5；与 D3 显式注入互斥 |
| I. 只改 `loop/run` 一条路径，另两条「之后补」 | ❌ 否决 | 三条共用 `apply_loop_subengine_contract` ⇒ 必须同源生效，否则语义分叉 |
| J. 复用已发布的 `ToolApprovalGate` 单独承担 | ❌ 否决 | 保留完整 `ToolMetadata`（`contract/tool_approval.h:30-31`）但缺完整 `ToolCallContext`、preview、request_id、timeout ⇒ 不满足 D4/D6/D7 |
| K. `shared_ptr<void>` + 不透明句柄 | ❌ 否决 | 句柄不携带可调用行为，需私有 cast / 函数指针 / 字符串协议；类型安全/生命周期/独立仓编译问题被隐藏，并不比 C′ 简单 |

## 后果 / 代价

**正面**
- 生产 `loop/*` 的需审批调用**由父侧完整裁决**，结论与归因可断言；生产路径与契约层测试路径**同源**（同一 `apply_loop_subengine_contract`）。
- 父侧看到的是完整 `ApprovalRequest`（无有损降级）⇒ 与宿主直接路径的审批保真度一致。
- 「默认不变」从约定变成机判守卫（默认路径 + 默认夹具都不可传播）；归因逐行可判。
- `request_id` 与审计复合键唯一化 ⇒ 并发与多层嵌套的可观测不再撞号。

**负面 / 风险**
- **发布面 ABI breaking**（`ToolCallContext` 加成员 ⇒ `sizeof` 变；源码兼容）⇒ 独立仓需同步重编。
- **策略/transport 两轴都要显式**：只给 callback 不给策略 ⇒ 创建期 `no_policy` 拒绝；只给策略不给 callback ⇒ 需审批调用仍 `no_transport`。
- **回调布尔结果无法区分拒绝/超时/不可答复** ⇒ 均归 `denied_by_approval`（残余）。
- **超时是协作式的**：不配合的回调可无限阻塞 ⇒ 无硬超时保证（残余，需另立 ADR）。
- **深度上限改变可达行为**：超过 4 层的嵌套被拒（现有生产最深 2 层，不受影响）。
- **`request_id` 唯一化**改公共 `ApprovalHandler` ⇒ 影响面超出子引擎路径（须回归审批相关用例）。
- **前置依赖**：ADR-0098 未落地 ⇒ 不得实施。
- **不解决宿主工具转发**：本 ADR 不开放 `fs/*`·`shell/*` 转发（ADR-0097 D4 另立 ADR）。

**回滚**
- **保留**已发布的 ABI 成员（不回退 `ToolCallContext` 的 additive 成员，避免二次 ABI breaking），只**停止填充 / 停用**传播 ⇒ 回到 `deny_without_parent_policy` + `no_transport`（更严）。
- **不得**以「保留传播但放宽默认」的方式回滚；深度上限只能经改本 ADR 调整，不得 runtime 配置放宽。

## Verification（可勾选验收判据）

> **闭合（2026-12-27）**：change `openspec/changes/archive/2026-12-27-loop-parent-policy-propagation-channel/` 已实施并验收（报告 `.rddf/reviews/loop-parent-policy-propagation-channel-verify.md`，AC-A1..A10 全部 PASS；新测 `test_loop_parent_policy_propagation` 13 cases / 224 assertions；全量 `ctest --test-dir build-test -LE must_realllm` **400/400 PASS**（414 total）；verdict cache `.rddf/state/verifier/.ac-verdict-loop-parent-policy-propagation-channel.json`）⇒ V1–V8 勾选。
>
> **证据指针**：AC-A1↔V1 / AC-A2↔V2 / AC-A3+AC-A4↔V3 / AC-A5↔V4 / AC-A6↔V5 / AC-A7↔V6 / AC-A8+AC-A9↔V7 / AC-A10↔V8 —— 逐条证据行见验收报告「AC 逐条判定」表与「V1–V8 对照」表；归因消融（`denied_by_policy`→`denied_by_approval` 映射篡改 ⇒ 红 2 assertions / 恢复 ⇒ 绿 224/224）证明 V2 的判别力。

- [x] **V1 两轴真值表（逐行可判）**（↔ AC-A1）：用一个**真实需审批**子注册工具（`calculate`，`ApprovalPolicy{true,true,false,false}`；禁 mock-only）：① 两轴都显式 + `can_skip=false`/`requires_approval=true`/`should_execute=true` + 回调 true ⇒ 执行成功；回调 false ⇒ 拒绝 `denied_by_approval`、`invoked==0`；② 只显式策略轴 + 需审批工具 ⇒ `no_transport`；`requires_approval=false` 的工具 ⇒ 放行；`can_skip=true` ⇒ 放行；③ 策略 `should_execute=false` ⇒ 拒绝 `denied_by_policy`、`invoked==0`；④ 只显式 transport 轴 ⇒ **创建期**拒绝 `no_policy`（loop/* JSON `error_code=PermissionDenied`、`reason=no_policy`、子未创建、`invoked==0`）；⑤ 两轴都未注入 ⇒ `no_transport`、`invoked==0`。
- [x] **V2 归因与错误信封（拆分断言 + 消融）**（↔ AC-A2）：空 transport ⇒ `no_transport`；显式 false ⇒ `denied_by_approval`；抛异常 ⇒ `denied_by_approval`（不崩溃）；策略 `should_execute=false` ⇒ `denied_by_policy`；各例 `invoked==0`、错误码 `PermissionDenied`；四处一致：`loop/*` 顶层 JSON `error_code`、`ToolResult.meta.error_code`、`tool.execution.end` args、`tool.audit.completed` args+meta（raw JSON 与 ToolResult 两投影点分列断言）；审计 `policy_result` 等于对应 reason 文本（非 `executed`）；**消融**：把某例归因改回 `denied_by_approval` ⇒ 对应原因测试必须红。
- [x] **V3 默认不变 + 默认夹具不可传播**（↔ AC-A3 + AC-A4）：未显式注入 ⇒ 三条 `loop/*` 路径仍 `deny_without_parent_policy`、需审批调用被拒 `no_transport`；静态守卫基线 = **ADR-0098 落地后的零**（非测试 `make_test_auto_callback(true)` 调用点 = 0、`engine.cpp` = 0）；宿主默认构造（两 provenance 标志 false）⇒ 子引擎不得获得自动批准（`invoked==0`）。
- [x] **V4 多层嵌套 + 深度上限**（↔ AC-A5）：① 真实 2 级嵌套（宿主 → `loop/run` 子 → 子内 `loop/execute_plan` 孙）允许第 1 层编排工具、拒绝最深层叶子 ⇒ 证明传播跨两级；② 另两个用例分别在第 1 层、第 2 层拒绝 ⇒ 更深层不创建/不执行；③ 审计断言**完整 caller chain**（非仅两段非空字符串）；④ 深度三态：未到顶成功 / 恰好到顶仍允许 / 超一层拒绝（`max_nesting_depth`、`error_code=PermissionDenied`、`invoked==0`）；⑤ 既有 2 级生产用例保持绿；⑥ **默认链**（两轴都未注入）同样受深度上限约束 —— 每层 `loop/*` 的 depth 行为与所选修法一致（上限生效，非静默失效）；⑦ 创建期 `no_policy` / `max_nesting_depth` 各写出审计记录（`policy_result` 等于 reason）。
- [x] **V5 并发与请求标识**（↔ AC-A6）：两路并行 loop 调用（`std::barrier` + 显式短 timeout ≤200ms + 总耗时 <5s，禁 `sleep` 轮询）⇒ 无死锁、询问/审计次数符合预期；request_id 在（i）同一**非空** `session_id` 且相同 `call_count_this_session` 的连续两次审批、（ii）两个子引擎相同 `node_path` 的并行审批 两组场景**互不相同**（保留空 session 分支作对照）；审计复合键 `(run_scope_id, caller chain, node_path)` 无碰撞。
- [x] **V6 transport 语义（协作式超时）**（↔ AC-A7）：空 transport ⇒ `no_transport`；非空回调 false ⇒ `denied_by_approval`；抛异常 ⇒ `denied_by_approval` 且不崩溃；均 `invoked==0`；**超时**：断言回调收到的 `timeout_ms == max(0, min(parent_remaining, child_limit))` 且沿嵌套链单调不增（不虚构 wall-clock 硬超时保证）；补组合用例：只显式策略轴 + `should_execute=false` ⇒ `no_transport`（既有 `!has_transport` 优先于 outcome）。
- [x] **V7 工具面零变更 + 发布面判定**（↔ AC-A8 + AC-A9）：`ToolFaceMode::restricted`/`inherit` 仍确定性拒绝；`pdk/loop_agent` 不新增宿主 `fs/*`·`shell/*` 转发注册；三条路径同源生效；`.rddf/reviews/<change>-abi.md` 记录 `ToolCallContext` additive 成员 = ABI breaking；`bash tests/test_sync_pdk_contract.sh` 4/4（contract 17 头不变）；`python3 tools/check_pdk_closure.py` + `bash scripts/verify_pdk_contract_face.sh`；独立仓构建 + ctest + examples；独立仓编译探针（C′ 形态）结果记录在 ABI 文件。
- [x] **V8 基线不减少 + ADR 已立**（↔ AC-A10）：全量 `ctest --test-dir build-test -LE must_realllm` 总数 ≥ **ADR-0098 落地后实测 N**、有效 PASS ≥ **实测 P**（新测试数写入验收报告）；本 ADR 已签批且 Verification 判据均有证据指针。

## 后续（不在本 ADR 内）

- 宿主工具转发开放 ⇒ 仍按 ADR-0097 D4 另立 ADR（能力授权模型 / 审批审计归属 / 防递归 / 并发与生命周期 / 错误语义区分）。
- 全局默认审批面收紧 + 唯一显式 callback 注入 API + `DenialReason::denied_by_policy` ⇒ [ADR-0098](adr-0098-global-approval-default-tighten.md)（**前置**）。
- callback 结果类型扩展（区分拒绝 / 超时 / 不可答复）⇒ 另立决策（本期归 `denied_by_approval`）。
- 硬超时 / watchdog（拦截不配合回调）⇒ 另立决策（本期只保证协作式 timeout 上界）。
- 跨层审批的可观测/事件化（若需）⇒ 另立决策；本 ADR 只沿用既有 `tool.execution.*` / `tool.audit.*` 事件族。
- 真 LLM 测试面登记 ⇒ 随 change 交付。
