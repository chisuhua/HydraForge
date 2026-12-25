# ADR-0097 E3.5 回填审稿记录（arch）

- 日期：2026-12-25
- 角色：architect
- 对象：`docs/adr/adr-0097-subengine-capability-approval-audit.md` —— 头部「关联 change」「AC 映射」「审稿记录」+ Verification 段 V2 / V3 / V4 的勾选与括注（**无决策正文变更**：D1–D5、选项对比表、后果/代价章一字未动）
- 关联 change：`loop-subengine-policy-audit-v2-v4-closure`（E3.5 ✅ 归档 2026-12-25；实现 `86896fd2`，合并/收尾 `1f96892a` / `9f8a85a6`；归档 `openspec/changes/archive/2026-12-25-loop-subengine-policy-audit-v2-v4-closure/`；生效契约 `openspec/specs/loop-subengine-policy-audit-v2-v4-closure/spec.md`）
- 关联证据：验收报告 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-verify-r1.md`｜机器 verdict `.rddf/state/verifier/.ac-verdict-loop-subengine-policy-audit-v2-v4-closure.json`（`codebase_commit=86896fd2`、`ac_fingerprint=48e08d55`、`failed_acs=[]`、`verification_state=passed`）｜ABI `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`（**breaking**）｜范围裁决权威记录 `.rddf/improvements/loop-subengine-policy-audit-v2-v4-closure.md`「metis 结论」段
- 审查链：**oracle（第 1 轮，REJECT）→ 修正 → critic（第 1 轮，APPROVE_WITH_CONDITIONS / 0 BLOCKER / mergeable: yes）**
- 门禁：worktree 内 `ctest -LE must_realllm` 397/397 PASS（`housekeeping_pdk_closure` 环境 SKIP）、`ctest -N` 411、`tests/test_sync_pdk_contract.sh` 4/4、`openspec validate --specs` 140/140、独立仓 `hydraforge-pdk`（`df0dd1b`）构建+ctest+examples 全过

---

## intent / scope

- **intent**：把 ADR-0097 Verification 的 V2 / V3 / V4 按已归档 E3.5 change 的验收证据回填，使 ADR 的闭合状态不再落后于代码事实（E3 回填时 V2/V3/V4 被明确标未闭合，缺口正是 E3.5 的立项动因），且**不制造新的过度声明**。
- **scope**：仅头部元数据三行 + Verification V2/V3/V4 的勾选与括注；不改决策语义、不新增判据、不新增事件 topic、不改代码。
- **判定读法（本次裁决的核心）**：
  - V3 取「**契约层机制已证**」读法（依据：E3.5 范围裁决 (a) 与生效 spec 的条件语义），生产侧父策略通道**不在** ADR-0097 D1–D5 决策范围内 ⇒ 不构成 V3 阻塞项，但必须以强限定语前置，防止被读成「生产父策略传播已接线」。
  - V4 判据自带括号备选（「或有明确事件 sink 替代且可断言」）⇒ 走 `IAuditSink`（不依赖 bus）满足，**不新增事件 topic**。
  - V2 **不取**「两码共用同一透传通道 ⇒ 可推断全链成立」的读法 ⇒ 见下。

---

## oracle（第 1 轮）— REJECT

### 主要 finding（均已处置）

1. **【BLOCKER 级 finding】V2 存在实质证据断点，当前不能勾选**
   - AC-1 要求 `PermissionDenied` **与** `ToolNotRegistered` 都走完 harness 四层断言；实际四层用例（`examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp:194-244`）输入是 `foo/not_registered`，四处断言全为 `ToolNotRegistered`；`PermissionDenied` 那条（`:143-152`）只断言到 loop 工具 JSON。
   - ⇒ 397/397 全绿只证明**已写的断言**通过，不能补足未写的断言；不得用"两码走同一字符串通道"的推断收窄既有判据。
   - **处置**：V2 **保持 `[ ]`**，括注改为按码分列的精确缺口记录（`ToolNotRegistered` 四层已证 / `PermissionDenied` 仅到 loop JSON），并指向本记录的「V2 补证路径」小节。
2. **V3 的主要风险是闭合语义被扩大，不是生产侧 fail-open**
   - 生产装配仍显式 `policy=nullptr, transport=nullptr`（`pdk/loop_agent/src/pdk_entry.cpp:248-257`）⇒ 只能闭合"显式继承时的契约层传播机制"，不能声称"生产 `loop/*` 已接通父策略"。
   - **处置**：限定语**前置到括注开头**，逐字写明生产三路径仍 `policy=nullptr, transport=nullptr`、走 `deny_without_parent_policy` fail-closed、**父策略透传通道未建立**、不等于生产父策略传播已接线。
3. **V3 措辞不得写成"父节点自身被拒后子节点仍被拒绝"**
   - 父侧 `probe/child` 实为 `ReadOnly`，真正被拒的是子侧 Execute 调用（`tests/test_subengine_policy_matrix.cpp:556-565,603-630`）。
   - **处置**：改写为「父策略/共享 transport 对**子调用**作出拒绝 ⇒ 子内工具零执行」，并保留 `caller_source` 逐层证据（`loop/probe:parent` / `loop/run:nested-child`）。
4. **V4 走 sink 备选成立，但证据口径与 AC 映射需收紧**
   - `IAuditSink` 不依赖 bus（`src/common/policy/subengine_contract.h:77-105`），bus 只是 sink 的一种适配器 ⇒ 无需新增事件 topic。
   - `loop/execute_plan` 用例直接断言五字段（`test_subengine_error_code_e2e.cpp:248-270`），`loop/run` 用例只直接检查三项（`:272-304`）⇒ 不得写成"两条路径均有五字段显式断言"。
   - AC 映射须**追加**而非替换（保留 E3 的 `AC-E3-4` / `AC-E3-8`）。
   - **处置**：V4 括注按真实覆盖范围写（execute_plan 五字段齐备 / run 三项直接断言 + 其余两项由统一记录构造保证）+ 补一句「未注入时仍是调用期内部 sink（父侧不可读）」；L9 AC 映射改为追加式（V2↔AC-E3-2+AC-1、V3↔AC-E3-3+AC-E3-7+AC-2、V4↔AC-E3-4+AC-E3-8+AC-3）。
5. **头部不得裸写"V1–V6 已闭合"**（ADR-0093 D1 的"避免状态副本漂移"原则）
   - **处置**：头部状态摘要写「V1/V5/V6 已闭合；V3/V4 按 Verification 标明范围闭合；V2 待补 `PermissionDenied` 的 harness 四层全链断言」；头部只保留归档路径 / 实现 commit / 验收报告 / verdict / ABI 五类指针，ABI 明确写 **breaking**。

### 已排除的替代方案（oracle）

- **V3 保持 `[ ]` 只收窄缺口措辞**：在本次"契约层机制"读法下更差 —— 把已验证的机制继续伪装成未验证，并把"未来是否要生产父策略通道"这一**新能力**与当前安全契约混在一起，可能永久阻塞 V1–V6。
- **另加未勾的 V3b / 改写 V3 判据原文**：不选 —— 前者变相增加验收项，后者属决策变更，均超范围。
- **V4 改走 bus / 新事件 topic**：不选 —— 显式 `IAuditSink` 已符合判据的括号备选。
- **直接信任 verdict 把三条全勾**：不选 —— AC-1 的源码证据与"两码全链断言"不一致，机器 verdict 的 `verification_state=passed` 不能消除覆盖缺口。

---

## critic（第 1 轮，修正后 delta）— APPROVE_WITH_CONDITIONS

- `mergeable: yes`；`scope_exceeded: false`；profile: `arch`。
- **BLOCKER：无**。逐项核对：D1–D5 未被改写；无与 ADR-0092（fail-closed）/ ADR-0023 amendment（canonical `meta.error_code`）的冲突；未出现「顺带声称 ADR-0023 amendment 的更多错误码 V1–V5 已闭合」。
- **SHOULD_FIX（已处理）**
  1. V4 首句标签强度与范围不一致（"✅ 已闭合"强于其自身的限定语）⇒ 首句改为「**E3.5 ✅ 按范围限定闭合 2026-12-25**」，与 V3 的「按范围裁决 (a) 限定闭合」同式。
  2. 复审记录必须与本次回填**同批落盘**且**实际包含 V2 补证路径**（否则 ADR 里"补证路径见…"是空指针）⇒ 本文件与 ADR 同批提交，且下一节给出可直接执行的补证路径。
- **NITS**
  1. V3 首句可改写为「父策略拒绝时子调用被拒绝（子内工具零执行）」以消除孤立阅读歧义（措辞优化，不改判据语义）—— **未采纳**：V3 首句是**判据原文**，改写判据原文易被读成决策变更；本次保留判据原文 + 破折号澄清（critic 判为"当前可接受"）。
  2. （critic 验证建议）已逐条对照 verify-r1 / verdict / 行号证据 —— 一致。

### 审后追加的准确性修正（已记录、非 BLOCKER）

- V4 括注里"全局 `DSLEngine` 默认 auto-approve"的代码位置由 `engine.cpp:471-476` 扩为 **`engine.cpp:113,471-476`**（两处：构造器与 `set_execution_policy`）—— 只增指针，不改语义。

---

## V2 补证路径（可直接执行 · critic SHOULD_FIX 2 的落点）

**缺什么**
- `PermissionDenied` 经 **harness 四层**的全链断言：`ToolResult.meta.error_code` / tool message / `tool.execution.end` args.error_code / `tool.audit.completed` args+meta.error_code。
- 现状：四层用例（`examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp:194-244`）输入 `foo/not_registered` ⇒ 四处断言全为 `ToolNotRegistered`；`PermissionDenied` 仅到 loop 工具 JSON（`:143-152`）。

**为什么不能用推断代替**
- AC-1 明文要求**两码**走完全链；ADR-0097 D4 的要点正是「权限拒绝 vs 工具不存在」的语义区分 ⇒ 只证一码的全链，不足以证明该区分在全链上成立。

**怎么补（实现侧）**
1. 在 `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp` 复制现有 harness 用例，新增一个 `TEST_CASE`：**输入改为 `llama-default`**（子引擎 registry 中 `has_tool=true` 但无注册元数据 ⇒ `missing_metadata` ⇒ `PermissionDenied`，见 `:143-152` 注释），四处断言改为 `PermissionDenied`；**保留**原 `ToolNotRegistered` 四层用例（两码各一，互不替代）。
2. ⚠️ **不得为造码开放 `fs/*` / `shell/*` 宿主转发**（ADR-0097 D4 保持）；不得改生产代码路径。
3. 验收：`ctest -R test_subengine_error_code_e2e` + 全量 `ctest -LE must_realllm`（基线 **411 总数 / 397** 不减少）+ `bash tests/test_sync_pdk_contract.sh` 4/4。

**规模与归属**
- 改动面 = 1 个测试文件、1 个 `TEST_CASE`；**不触及发布面**（不改 `ToolCallContext` ⇒ 无 ABI 变化）⇒ 建议走 `rdd-quick`（小改动，无需新 openspec change / worktree），完成后由 architect 再回填 V2（勾选 + AC 映射 + 证据指针）。
- 归属：**实现侧（builder）**；architect 不改实现。V2 回填需切 architect。

---

## 结论

- **V2 保持未闭合**（`[ ]`）—— 机制已证（两码共用 `child_result_error_code()` 单一透传通道），但**证据按码分列**，`PermissionDenied` 的 harness 四层断言未覆盖 ⇒ 不做推断性勾选（这正是 E3.5 要消除的"假绿模式"的同一条纪律）。
- **V3 按范围裁决 (a) 限定闭合**（`[x]`）—— 闭合范围 = 显式继承时的契约层审批传播；生产父策略通道未建立，已前置限定语 + 登记残余。
- **V4 按范围限定闭合**（`[x]`）—— 走 `IAuditSink` 备选；父侧可读以按 invocation 显式注入 `subengine_audit_sink` 为前提；全局默认 auto-approve 保留为范围外限定。
- **头部口径**：V1/V5/V6 已闭合；V3/V4 按 Verification 标明范围闭合；V2 待补全链断言 —— **不写"V1–V6 已闭合"**。
- **AC-5（E3.5 的 ADR 回填项）状态**：**部分完成** —— 回填动作已落地并经 oracle→critic 审稿；但 AC-5 的原始文本要求"回填 V2/V3/V4 + 落 critic APPROVE 记录"，因 V2 诚实判为未闭合（补证路径已登记、待 builder 实施），故 AC-5 记为 **partial**，留待 V2 补证后由 architect 补勾。

### 对已归档 verdict 的更正（如实记录）

- verifier 轮（`.ac-verdict-loop-subengine-policy-audit-v2-v4-closure.json`）的 AC-1 判词写的是"错误码透传实现与四层端到端断言齐备"，实际四层断言只覆盖 `ToolNotRegistered` ⇒ **该判词对"两码全链"这一要素给宽了**（oracle 第 1 轮发现）。归档已 push，历史 verdict cache 不改写；此处如实记录，并以本记录的 V2 判定（未闭合）+ ADR V2 括注为准。

---

## 遗留与后续（待办，不属本次回填）

1. **V2 补证用例**（本文件「V2 补证路径」小节）⇒ builder（建议 `rdd-quick`）⇒ architect 回填 V2。
2. **生产 `loop/*` 父策略透传通道**（E3.5 范围裁决的选项 b）⇒ 另立 ADR/change；不在 ADR-0097 D1–D5 范围；立项属 planner。
3. **全局 `DSLEngine` 默认 auto-approve**（`engine.cpp:113,471-476`）⇒ 本 ADR 范围外，另案跟踪。
4. **独立仓发布**：已执行（`hydraforge-pdk` `df0dd1b` 已 push `origin/main`）；发布面 ABI = **breaking**（`ToolCallContext` 追加成员 ⇒ `sizeof` 变），已如实记录。
5. **主仓 push**：`9f8a85a6` 已 push（`85437bf3..9f8a85a6`）。
