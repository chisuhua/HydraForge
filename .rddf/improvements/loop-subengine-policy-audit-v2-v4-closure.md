# loop-subengine-policy-audit-v2-v4-closure

**优先级**: 🟠 P2
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: E3 子引擎安全闭环残留：ADR-0097 V2/V3/V4 证据缺口 + D8 判别力实验
**Baseline items**: （无）
**架构依据**: [ADR-0097](../../docs/adr/adr-0097-subengine-capability-approval-audit.md)（V2/V3/V4 未闭合项见其 Verification 括注）、[ADR-0092](../../docs/adr/adr-0092-external-tool-security-defaults.md)（审批判据/错误信封）
**delta**: added loop-subengine-policy-audit-v2-v4-closure
**语义要求**: 子引擎错误码 MUST 端到端保真 | `loop/run` 与 `loop/execute_plan` 的子引擎失败 MUST 透传子引擎 `ExecutionResult.error_code`，MUST NOT 折叠为 `Unknown`（仅 `error_code` 缺失时保留 `Unknown`）；错误码 MUST 同时出现在 loop 工具返回 JSON 的 top-level `error_code`、`ToolResult.meta.error_code`、`tool.execution.end` 的 `args.error_code` 与 `tool.audit.completed` 的 `args.error_code` / `meta.error_code` | 子引擎失败错误码全链保真 | `loop/run` 或 `loop/execute_plan` 的子引擎返回 `PermissionDenied` 或 `ToolNotRegistered` | 工具消息、harness meta、`tool.execution.end`、`tool.audit.completed` 四处错误码均为同一精确码，MUST NOT 为 `Unknown` ;; 父子引擎审批拒绝 MUST 逐层传播 | 测试 MUST 构造真实父子引擎嵌套链（父引擎 → 子引擎携带父策略与共享 transport）验证父拒绝 ⇒ 子拒绝，并逐层保留 `caller_source`；本 change MUST NOT 为生产 `loop/*` 新增宿主 → 工具策略透传通道 | 父拒绝传播到子引擎 | 父引擎对需审批调用作出拒绝判定且子引擎继承同一策略 | 子引擎调用同样被拒绝且审计记录中 `caller_source` 可辨来源层级 ;; 审批去重 MUST 只问一次且只审计一次 | 并行审批 MUST 使用确定性 barrier 与显式短超时（≤200ms）并满足总耗时上限（<5s），MUST NOT 以 `sleep` 轮询；同一 `tool_call_id` MUST 只触发一次审批询问与一次审计记录 | 并行审批只问一次只审计一次 | 两条并发路径同时触发同一需审批调用 | 审批询问与审计各发生一次、总耗时在上限内且无死锁 ;; 实际 loop 路径审计 MUST 对父侧可断言 | `apply_loop_subengine_contract` 创建的 `InMemoryAuditSink` MUST 由父侧以 `shared_ptr` 持有并按 invocation 隔离；审计记录 MUST 含 caller/source、tool、policy_result、trace_id、tool_call_id 五字段；审计明细 MUST NOT 进入模型可见 JSON | 无 bus 时父侧仍可读审计记录 | 子引擎在无 `IInteractionBus` 的实际 loop 路径触发危险或被拒绝调用 | 父侧读到五字段齐备的审计记录且工具返回 JSON 不含审计明细

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-25：E3.5 P2 完成（Task 1–9 全绿）→ rdd-verifier 判定 AC-1..AC-4 pass；AC-5（ADR 回填）由 architect 于 2026-12-25 补齐并闭合（ADR-0097 V1–V6 全闭合，V3/V4 带范围限定；回填 commit `18b72aeb`、复审记录 `.rddf/reviews/adr-0097-e3-5-backfill-review.md`、V2 补证验收 `.rddf/reviews/adr-0097-v2-evidence-verify.md`）→ P3 archived；实现 commit 86896fd2，verifier 报告 commit e018d474，合并/归档 commit 1f96892a；归档 `openspec/changes/archive/2026-12-25-loop-subengine-policy-audit-v2-v4-closure/`；全量 ctest -LE must_realllm 397/397 PASS（housekeeping_pdk_closure 环境 SKIP），ctest 总数 411；sync-pdk contract 4/4；openspec validate --specs 139/139；ABI 判定 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`=breaking（发布面 ToolCallContext 追加成员）；ADR-0097 V2/V3/V4 勾选与 AC 映射回填已由 architect 完成（2026-12-25））

## metis 结论（2026-12-24 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 目标不是「再补几条测试」，而是让 ADR-0097 V1–V6 能经 oracle/critic 复审整条闭合，消除 E3 的假绿模式（矩阵测试自造观测码、单节点标签伪装嵌套、seam 单测替代生产路径）；D8 三项突变实验是「证据不是假的」元判据 | AC-4 把 D8 实验正式列为验收项；AC-1/2/3 要求生产路径与真实嵌套/并发链路证据 |
| 最大歧义 P0 | V3「父策略传播」的「父」是谁：生产 `loop/*` 三条路径硬编码 `policy=nullptr, transport=nullptr`（`pdk_entry.cpp:236-248`）；若要求生产继承父策略需新增宿主→loop 工具策略通道（新机制），否则只能测试构造真实父子引擎链 | **默认选 (a)**：测试构造真实父子引擎嵌套链（父引擎 → 子引擎带 `inherit_parent_policy` + shared policy/transport）验证父拒绝⇒子拒绝；生产 `loop/*` 仍 `deny_without_parent_policy` 并在 V3 括注如实写明；**(b) 生产策略传播另立决策/ADR，不在本 change** |
| AC-1 作用域 | `pdk_entry.cpp` 硬编码 `Unknown` 共 13 处；本项只修 `loop/run`（:1240-1244）与 `loop/execute_plan`（:552-554）子引擎执行失败（`result.error_code` 非空），其余（含 `loop/meta_loop:751` 等）本轮不动 | AC-1 写死两路径 + 三层字段（child `ExecutionResult.error_code` → loop 工具返回 JSON `error_code`（top-level，与 `ok/success=false` 同对象）→ harness `ToolResult.meta.error_code` + `tool.execution.end` args.error_code + `tool.audit.completed` args/meta.error_code）；`nullopt` 保留 `Unknown` |
| AC-3 设计二选一 | 进程内 sink 持有 / binding 暴露 / 事件面 三选一；不能把审计明细塞进 LLM 可见 JSON | 选「`apply_loop_subengine_contract` 创建的 `shared_ptr<InMemoryAuditSink>` 存到 `LoopScopeBinding`/run-scope 可读取处（按 invocation 隔离，父侧共享所有权），工具返回 JSON 不带审计明细」；并发断言用集合/计数不用顺序 |
| 超时/并发判据 | 默认审批 timeout 300000ms 会拖死 CI；并行 ctest 可能 flaky | AC-2 显式注入短 timeout（如 200ms）+ 总耗时上限（如 <5s）+ 双路 barrier + 审批/审计计数断言；必要时标记串行或加余量 |
| AI slop 风险 | 通用策略透传通道/新事件 topic/全局注册表/自动化 mutation 框架均为 slop；改 executor 属预设结论 | 明确不做：不新增 mutation 框架（手动 3 次突变 + 命令输出存档）；不改全局 `DSLEngine` 默认 auto-approve；不新增通用 `ToolCallContext` 策略透传字段（(b) 另立）；验证链路 `execution_session.cpp:358` → `topo_scheduler.cpp:287` → `engine.cpp:441` 已透传 `error_code`，pdk_entry 只需读 `result.error_code`（`node_executor.*` 当前证据下无需改） |

## Why

E3（`loop-subengine-policy-audit`）已验收通过并归档，但 ADR-0097 回填审查（`.rddf/reviews/adr-0097-e3-backfill-review.md`）指出三条未闭合缺口与一项未执行验证：

1. **V2 错误码语义**：`loop/execute_plan`（`pdk/loop_agent/src/pdk_entry.cpp:552-554`）与 `loop/run`（`:1240-1244`）子引擎失败仍硬编码折叠为 `Unknown`；矩阵测试自行调用 `map_denial_to_error_code()` 生成观测码，缺 `PermissionDenied`/`ToolNotRegistered` 经 harness tool message / `tool.execution.end` / `tool.audit.completed` 的三端点 E2E。
2. **V3 审批传播**：matrix T16/T19 仅单 `NodeExecutor` 设 origin 标签（非真实父子嵌套调用链）；T18 为 4 个独立 executor + `join()`（无确定性 barrier/超时）；三条 loop 创建路径统一 `policy=nullptr, transport=nullptr`，缺真实父策略传播 E2E。
3. **V4 默认安全/审计**：实际 loop 路径的 `InMemoryAuditSink` 由 `pdk_entry.cpp:245` 临时创建，父侧无可读引用/事件导出 ⇒「无 bus 仍审计且可断言」仅有手工注入 seam 单测；全局 `DSLEngine` 默认 auto-approve 仍在（E3 范围外）。
4. **D8 判别力实验**：移除 seam / 折叠错误码 / 审计失败放行 三项对照未执行（E3 ship commit `ablation` 字段标注待办）。

## What Changes

- 修复 `loop/run` / `loop/execute_plan` 两路径子引擎失败的错误码透传：优先读 `result.error_code`（`error_code_to_string`），不再折叠为 `Unknown`；结果 JSON 同步 `ok/success=false` + top-level `error_code`，harness `ToolResult.meta.error_code` canonical 落值（`Unknown` 仅在 `error_code==nullopt` 时合法保留）。
- 在 `pdk_entry.cpp` 上述两路径外（含 `loop/meta_loop`）的 `Unknown` 折叠本轮不改，保持既有断言。
- 补两目标错误码（`PermissionDenied`、`ToolNotRegistered`）的 harness 三层 E2E：tool message、`tool.execution.end`（args.error_code）、`tool.audit.completed`（args/meta.error_code）断言。
- 测试构造真实父子引擎嵌套链（`inherit_parent_policy` + shared policy/transport，不依赖生产 loop_agent 传父策略）验证父拒绝⇒子拒绝、逐层 caller_source 可辨；并行审批使用确定性 barrier + 显式短超时 + 审批/审计计数断言（不用 `sleep`）。
- `apply_loop_subengine_contract` 创建的 `shared_ptr<InMemoryAuditSink>` 存入 `LoopScopeBinding`/run-scope 可读取处（共享所有权、按 invocation 隔离），父侧可读审计记录；不把审计明细写入模型可见 JSON。
- 执行并记录 D8 三项判别力实验（临时突变 → 对应 AC 必红 → 恢复实现），命令与输出记入验收报告；补既有 `error_code == "Unknown"` 断言迁移清单。
- 完成后经 oracle→critic 复审勾选 ADR-0097 V2/V3/V4 并更新 AC 映射（architect）。

**不做什么**：不改 ADR-0097 D1–D5 决策语义；不开放宿主工具转发；不恢复 auto-approve/inherit/uncensored；不改全局 `DSLEngine` 默认 auto-approve（`engine.cpp:471-476`）；不为生产 loop/* 新增宿主→工具策略透传通道（若需要另立 ADR/change）；不新增 mutation 自动化框架 / 新事件 topic / 全局注册表；不改 `node_executor.*`（除非 AC-1 测试证明另行需要）。

## Acceptance Criteria

- [ ] **AC-1 V2 错误码端到端**：`loop/run` / `loop/execute_plan` 子引擎失败（`result.error_code` 非空）不再返回 `Unknown`；`PermissionDenied` 与 `ToolNotRegistered` 经 child `ExecutionResult.error_code` → loop 工具 JSON `error_code` → harness `ToolResult.meta.error_code` / tool message → `tool.execution.end` args.error_code → `tool.audit.completed` args/meta.error_code **全链断言**（测试落点：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 或新增 `tests/test_subengine_error_code_e2e.cpp`）；`nullopt` 保留 `Unknown` 负向用例；既有 `Unknown` 断言迁移清单在 Impact 并验证全绿。
- [ ] **AC-2 V3 真实嵌套与确定性并发**：真实父子引擎嵌套链（父拒绝⇒子拒绝、逐层 `caller_source` 可辨）；并行审批用双路 barrier + 显式短 timeout（≤200ms）+ 总耗时上限（<5s）断言，无死锁；审批询问次数=1、审计次数=1；fail-closed 覆盖无策略/无元数据/无 transport（测试落点：`tests/test_subengine_policy_matrix.cpp` 或新用例，禁止 `sleep` 轮询）。
- [ ] **AC-3 V4 实际 loop 路径审计可断言**：三条/相关实际 loop 创建路径（至少 `loop/run` 与 `loop/execute_plan`）的 `InMemoryAuditSink` 由父侧 shared_ptr 持有/可读（按 invocation 隔离）；父侧断言审计记录 5 字段齐备、无 bus 仍审计；用 seam 注入 FailingSink 验证 sink 写失败 fail-closed（生产 `InMemoryAuditSink::record` 恒 true，不伪造失败）；审计明细不进模型可见 JSON。
- [ ] **AC-4 D8 判别力实验**：三突变 ↔ 用例名映射：① 移除 seam 注入 ⇒ AC-3/默认安全用例 FAIL；② 折叠 `PermissionDenied` 回 `ToolNotRegistered`（或压回 `Unknown`）⇒ AC-1 FAIL；③ 审计 sink 写失败放行 ⇒ AC-3 FAIL。三次均记录命令+输出（恢复后 `git diff` 干净），`ctest -LE must_realllm` 全绿（基线 410/396 不减少），`bash tests/test_sync_pdk_contract.sh` 通过，验收报告 `.rddf/reviews/<change>-verify.md` 落盘；ship commit 带 `[Reverse Indicator]` 五字段（`failure_traces`/`ablation` 实测，`old_down drop_ratio ≤5%`）。
- [ ] **AC-5 ADR-0097 回填**：architect 按 oracle→critic 复审后勾选 V2/V3/V4 + 更新 AC 映射/证据指针；`.rddf/reviews/` 存在新复审记录（critic APPROVE）且回填 commit 落盘（push 待用户确认，不作为本 AC 阻塞）。

## Capabilities

- 子引擎错误语义在 harness 事件/审计层端到端可断言（不再只在子引擎内部成立）。
- 审批传播的嵌套/并发边界有真实场景守卫。
- 实际 loop 路径的审计记录对父侧可见、可追溯。
- ADR-0097 V1–V6 可由机判证据整条闭合。

## Impact

- **改动面**：`pdk/loop_agent/src/pdk_entry.cpp`（两路径错误码透传、sink 持有/暴露）、`tests/` 新用例、`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（视既有断言迁移）；文档：ADR-0097 Verification 勾选（architect）。`node_executor.*` 预计无需改（`execution_session.cpp:358` → `topo_scheduler.cpp:287` → `engine.cpp:441` 已透传 `error_code`）。
- **既有断言迁移清单（开工前 grep `tests/` / `examples/` 中 loop `error_code == "Unknown"` 断言）**：`tests/` 与 `examples/pdk_chat_demo/tests/` 中含 loop/子引擎 `Unknown` 期望者需评估；只增不减，旧断言若需改须保留原文；开工第一步落清单。
- **风险**：错误码改精确码可能影响既有断言；sink 生命周期需避免悬垂；并行 barrier 在慢机需余量/串行标记；不改安全默认方向（只收紧/补证）。
- **估时**：1–2 天（补证 + 小修 + 判别力实验；不含生产父策略通道 (b)）。
- **依赖**：E3 已归档（commit `c0f525e6`）；ADR-0097 已签批；相关 change 尚未立项（待 planner/author 批准）。
