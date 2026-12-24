# ADR-0097 E3 回填审稿记录（arch）

- 日期：2026-12-24
- 角色：architect
- 对象：`docs/adr/adr-0097-subengine-capability-approval-audit.md`（头部「关联 change」「AC 映射」+ Verification V1–V6 勾选/括注；**无决策正文变更**）
- 关联证据：`.rddf/reviews/loop-subengine-policy-audit-verify.md`（第 2 轮 10/10 AC pass）、`.rddf/state/verifier/.ac-verdict-loop-subengine-policy-audit.json`（`verification_state=passed`、`codebase_commit=c0f525e6`）、`.rddf/reviews/loop-subengine-policy-audit-abi.md`（`compatible`）、`openspec/changes/loop-subengine-policy-audit/design.md`（§4 T1–T26、§3 D6 M1–M7、§6 附录）
- 审查链：**oracle（1 轮，REJECT）→ 修正 → critic（1 轮，APPROVE_WITH_CONDITIONS / 无 BLOCKER，SHOULD_FIX 已处理）**

## intent / scope

- intent：把已验收 E3 change 的证据如实回填到 ADR-0097，区分「change AC 通过」与「ADR Verification V 整条闭合」，避免过度勾选。
- scope：仅 `docs/adr/adr-0097-subengine-capability-approval-audit.md` 头部元数据与 Verification V1–V6 勾选/括注；不改 D1–D5、选项对比、后果章。

## oracle（第 1 轮）— REJECT

主要 finding（均已处置）：

1. **V2 不可勾**：`loop/execute_plan` / `loop/run` 子引擎失败仍硬编码 `Unknown`（`pdk_entry.cpp:552-554,1240-1244`）；矩阵测试自行调用 `map_denial_to_error_code()` 生成观测码，缺 `PermissionDenied`/`ToolNotRegistered` 经 harness tool message / `tool.execution.end` / `tool.audit.completed` 的三端点 E2E。
2. **V3 不可勾**：T16/T19 仅单 `NodeExecutor` 设 origin 标签，未构造真实父子嵌套调用链；T18 为四个独立 executor + `join()`，无确定性 barrier/超时；三条 loop 路径统一 `policy=nullptr,transport=nullptr`，缺真实父策略传播 E2E。
3. **V4 暂不可勾**：`pdk_entry.cpp:245` 临时创建 `InMemoryAuditSink` 父侧无可读引用/事件导出 ⇒「无 bus 仍审计且可断言」仅有手工注入 seam 单测；全局 `DSLEngine` 默认 auto-approve（`engine.cpp:471-476`）在本切片范围外，须限定表述。
4. **V6 括注补强**：明确 ADR-0094 D5/V6 旧 `fs/read` SECTION 保留于 `test_meta_loop_bridge.cpp:711-724` + 新增 `fs/write`/`shell/exec` 负向覆盖。
5. **措辞**：头部改为「change AC verdict 10/10 pass」，避免与 ADR V 全闭合混读；AC-E3-10 注明 「objective §11 归档条目仍待 P3」。

## 纠偏动作（已落盘）

- V1/V5/V6 保留 `[x]` 并附证据指针；**V2/V3/V4 改回 `[ ]`** 并在括注写明上述缺口与代码反证位置。
- 头部 AC 映射收敛为 V↔AC 对应 + 状态摘要（gap 细节仅在 Verification 括注维护一次，避免双处漂移）。
- 头部限定语补充「ADR V1–V6 仅部分闭合，见 Verification」与 commit 本地分支/push 待确认状态。

## critic（第 2 轮，对纠偏后 delta）— APPROVE

- `mergeable: yes`；`scope_exceeded: false`；profile: `arch`。
- **BLOCKER：无**。逐项核对：V1/V5/V6 勾选与 verify.md 证据一致；V2/V3/V4 缺口有代码级落点且核实无误；头部/AC 映射/Verification 三处口径一致；oracle finding 全闭合；仅元数据/勾选，无决策变更。
- **SHOULD_FIX（已处理）**：AC 映射单行过长且与 Verification 重复 ⇒ 已收敛为状态摘要 + 指向 Verification 括注。
- **NITS（已处理）**：头部补「ADR V1–V6 仅部分闭合」限定语 + commit 本地分支/push 待确认说明。

## 结论

回填可合入：**V1/V5/V6 闭合可追溯；V2/V3/V4 未闭合已如实标注（缺口 + 反证位置），未误勾**。

## 后续（待办，不属本次回填）

1. V2/V3/V4 闭合需重新打开实现/验收流程（修复两条 loop 路径错误码透传/固定错误码；补三端点 E2E；真实父子嵌套 + 确定性并行审批测试；loop 路径 sink 父侧可读/事件化）—— **已登记 improvement `loop-subengine-policy-audit-v2-v4-closure`（2026-12-24）**。
2. objective §11 归档条目由 planner 在 P3 归档后追加（architect 写集不含 `.rddf/roadmap/**`）—— **已完成（2026-12-24，planner）**。
3. push 需用户确认。
