# loop-subengine-policy-audit

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: 子引擎工具面与审批面两轴隔离 + 审批传播与审计契约（ADR-0097 V1–V6）
**Baseline items**: （无）
**架构依据**: [ADR-0097](../../docs/adr/adr-0097-subengine-capability-approval-audit.md)（✅ Approved 2026-12-21；D1–D5 / V1–V6 为本提案依据）、[ADR-0092](../../docs/adr/adr-0092-external-tool-security-defaults.md)（审批判据归属：`IExecutionPolicy` + 注册表元数据 + transport，fail-closed）、[ADR-0094](../../docs/adr/adr-0094-meta-loop-harness-bridge.md)（as-built 签批；D5 工具可见性 / V6 无宿主工具转发白名单 = 本提案的迁移对象）、[ADR-0023 v1.1](../../docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md)（错误信封 lossless wire code `meta.error_code`）、[ADR-0068](../architecture/loop-contracts-observability-2026-12.md)（事件族 `tool.execution.*` / `tool.audit.*`）；objective：[objective-loop-runtime-hardening](../roadmap/objectives/objective-loop-runtime-hardening.md)（E1→E2→E3 顺序与 Gate 1–5；**Gate 2 已满足 2026-12-23**）
**delta**: added loop-subengine-policy-audit
**语义要求**: 工具面与审批面 MUST 是两条独立轴 | 工具面三态（isolated/restricted/inherit）与审批面（继承父策略/无策略/无可答复 transport）MUST NOT 合并为单一三态；`exposure` 只负责可见性、不承担审批判据 | 同一子引擎调用在两轴组合下的判定 | 子引擎内的工具调用被判定 | 工具面与审批面各自给出结论，MUST NOT 由其中一轴代替另一轴 ;; 工具面默认 MUST 为 `isolated` | `restricted` 与 `inherit` 本轮存在但一律确定性拒绝（固定错误码 + 可读原因），MUST NOT 静默回落 `isolated` | 子引擎契约显式声明 restricted 或 inherit | 子引擎被创建且声明非 isolated 工具面 | 以固定错误码拒绝，MUST NOT 静默降级为 isolated ;; 审批判定 MUST 只由策略与注册元数据与 transport 可答复性决定 | 判定入口唯一为 `IExecutionPolicy::requires_approval` 加注册表 `ToolMetadata.approval`；`exposure` MUST NOT 参与审批 | 无策略或无注册元数据或无可答复 transport | 子引擎内发生需审批的工具调用 | 一律 fail-closed 拒绝，MUST NOT 因默认值看起来可执行而放行 ;; 子引擎路径 MUST NOT 继承 `make_test_auto_callback(true)` | 子引擎审批面 MUST 经显式注入的契约获得；全局 `DSLEngine` 默认 auto-approve 保持不变，仅子引擎路径改 | 子引擎内触发需审批调用 | 无可答复 transport | 调用被拒绝且审计记录 policy_result 为拒绝，MUST NOT 存在自动批准回调生效 ;; 生成图自声明 `permissions` MUST NOT 放大能力 | 授权 MUST 只读注册表元数据与父策略，`permissions` 仅作声明与兼容检查 | 生成图声明 `permissions: ["tool:fs/read"]` 而注册表或策略未授权 | 生成图内的工具调用 | 仍被拒绝，MUST NOT 因图内自声明而放行 ;; 错误码 MUST 按有效注册表存在性裁决 | 未在有效注册表 MUST 返回 `ToolNotRegistered`，已注册但被工具面或审批面或策略拒绝 MUST 返回 `PermissionDenied`，二者 MUST 携带 ADR-0023 canonical `meta.error_code` | 子引擎调用宿主 `fs/read`（本轮不转发，子 registry 未注册） | 该调用被拒 | 返回 `ToolNotRegistered` 且 wire code 与结果码一致，MUST NOT 降级为 `Unknown` ;; 无 bus 不等于免审计 | 子引擎的危险或被拒调用 MUST 产出含 caller/source、tool、policy_result、trace_id、tool_call_id 的审计记录；审计写失败时危险操作 fail-closed | 子引擎无 `IInteractionBus` 但配置了审计 sink | 触发危险调用 | 仍产出字段齐备的审计记录，sink 写失败则拒绝执行 ;; 回滚 MUST 只能退到更严格的 `isolated` 与 fail-closed | MUST NOT 恢复 auto-approve、inherit 或 `uncensored`；MUST NOT 引入 `uncensored` 逃生口 | 回滚到上一版本配置 | 子引擎路径被回滚 | 工具面仍为 `isolated`、审批面仍 fail-closed，且无自动批准回调

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-24：E3 P2 完成（Task 1–11 全绿）→ rdd-verifier 10/10 AC pass（verdict cache 收敛至实现提交 c0f525e6，`verification_state=passed`）→ P3 archived；实现 commit c0f525e6，closeout/archive/收尾/补全 commit 92f0e506 / 434c9469 / 3d2f0572；归档 openspec/changes/archive/2026-12-24-loop-subengine-policy-audit/；全量 ctest -LE must_realllm 396/396 PASS（housekeeping_pdk_closure 环境 SKIP）；sync-pdk contract 4/4 + PDK_SYNC_NO_GIT=1 通过；ABI 判定 .rddf/reviews/loop-subengine-policy-audit-abi.md=compatible；ADR-0097 回填 V1/V5/V6 勾选，V2/V3/V4 未闭合如实保留；残留债务由 improvement loop-subengine-policy-audit-v2-v4-closure 承接）

## metis 结论（2026-12-24 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 交付物不是「补几条测试」，而是**一份可勾选的子引擎安全契约真值表 + 不变量 + 迁移/审计落点**，并配套最小产品收口；ADR-0097 的 V1–V6 全是散文判据，与 E2 立项前形态同类（E2 已固化「真值表只在 design.md 定义一次、improvement 只锁边界」）。E3 **不是纯测试/治理**，必须含产品改动 | AC-E3-1 把「表」本身列为交付物（行数下限 + 维度 + 列定义）；真值表**只在 design.md 定义一次**，本提案只锁边界与维度；In Scope 含产品收口（注入 seam + 3 处装配点 + 错误码单点映射 + 审计 sink） |
| 歧义（P0） | ① `restricted`/`inherit` 本轮不开放如何表达；② 审批面「继承/不继承」由谁声明、在哪个接口表达；③ 白名单现状返回 `ToolNotRegistered` 与 ADR-0097 D4/V2 字面张力；④ 生成图 `permissions` 自签 vs 注册表元数据的判定边界 | ① 契约定义枚举，但**非 `isolated` 一律确定性拒绝**（固定错误码），AC-E3-1 含 `restricted`/`inherit` 负向行，**不留 TODO 式静默回落** ② 由「子引擎契约对象」显式携带 `approval_mode` + 父策略 + transport 能力，**禁 TLS/全局作权威**（ADR-0096 已否决 TLS 权威路径）；判定入口唯一（ADR-0092 D1）③ 按**有效注册表存在性**裁决：现状 isolated 子引擎 `fs/*` 未注册 ⇒ 保持 `ToolNotRegistered`（兼容既有断言 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:711-724`）；`PermissionDenied` 由「**注册但不允许**」用例覆盖，**不得**靠给子引擎注册宿主工具来构造（那等于偷开转发，违反 D4）④ `permissions` 只作声明/兼容检查，**不得**放大能力（AC-E3-4 负向） |
| 歧义（P1） | ⑤ 「无 bus 仍需审计」的事件 sink 落点；⑥ 子引擎「来源/作用域」标识从哪来；⑦ transport「不可答复」如何判定；⑧ `loop/run` / `loop/execute_plan` 的工具面与 `loop/meta_loop` 不一致 | ⑤ 定义最小 `audit_sink`（bus 适配其一），**审计写失败对危险操作 fail-closed**；禁「静默丢弃」⑥ 由契约注入 `origin`（parent tool + 子引擎种类 + run/trace 关联），**禁从 TLS 猜** ⑦ callback 缺失 / 不可答复 / 超时 ⇒ 均视为不可答复 ⇒ fail-closed（**不新增第二套审批系统**）⑧ 迁移清单逐路径声明目标工具面；**默认 builtin 泄漏**（`src/common/tools/registry.cpp:19-72` 默认注册 `web_search`/`get_weather`/`calculate`，`loop/meta_loop` 会清理而 `loop/run`/`loop/execute_plan` **不清理**）列入 AC-E3-6 |
| AI slop 风险 | ① 手写几十条零散用例冒充矩阵；② 只测正例；③ 用 `grep uncensored` 冒充运行时断言；④ 「父拒绝则子拒绝」写成一句（漏「只问一次 / 只审计一次 / 无死锁」）；⑤ 用 exposure/hidden 冒充审批或工具面；⑥ 把所有 host tool 都报 `PermissionDenied`；⑦ 审计「有字段就行」（空值/固定值也算）；⑧ 只改 `loop/meta_loop` 漏另外三处子引擎创建/注册点 | ① AC-E3-1 强制表驱动（行 id + 列定义 + 行数下限）② 每维度都要负向 ③ 静态守卫 + **运行时**双断言（无 transport 下危险工具被拒 + 无自动批准回调生效）④ AC-E3-3 拆成 4 个独立断言（传播 / 审批回调计数==1 / 审计计数==1 / 无死锁）⑤ 明确断言 exposure 变化**不改变**审批判定 ⑥ 先定错误码映射表再写用例（歧义③）⑦ 审计字段断言**非空且语义正确**，缺字段即 FAIL ⑧ AC-E3-6 迁移清单强制枚举 4 类创建/注册点 |
| 缺失的验收标准 | ADR 未写但实现必撞的 6 个缺口：错误码判定单点化；「注册但不允许」的构造方式；审批「只问一次」的去重键；默认 builtin 泄漏；审计 sink 失败策略；依赖全局 auto-approve 的既有测试迁移 | 逐条落 AC：AC-E3-2（单点映射 + 兼容既有断言）/ AC-E3-2（构造方式写死：受控测试 registry 内「注册但不允许」）/ AC-E3-3（去重键 = `tool_call_id`/`request_id`；并发不同调用互不去重）/ AC-E3-6（默认 builtin 清理）/ AC-E3-7（sink 写失败 ⇒ 危险操作拒绝）/ AC-E3-6 + AC-E3-8（既有测试迁移清单 + `git diff --numstat` 只增不减） |
| 边界情况 | 工具面×注册表存在性四态；审批面四态；元数据缺失；并行审批（禁 sleep）；嵌套子引擎逐层保留来源；审批等待中取消；transport 不可答复；生成图自签；无 bus 且无 sink；子引擎深度；工具名冲突/影子；错误码信封穿透；迁移期 legacy 例外；审计字段缺失降级 | 逐条落 AC-E3-1/2/3/4/7（四态各一行；无策略/无元数据/无 transport ⇒ fail-closed；并发用确定性 barrier；审计必填字段缺失 ⇒ FAIL/拒绝，不得伪造成功；legacy 例外只在显式 test-only 夹具且登记期限） |
| 建议修改 | P0 8 条 / P1 5 条 / P2 3 条 | 全部处置：P0-1 定义为「真值表 + 最小收口」/ P0-2 真值表只在 design 定义一次 / P0-3 锁两轴不加第三轴 / P0-4 错误码映射表 / P0-5 契约字段最小集 / P0-6 迁移清单全覆盖 / P0-7 AC 三段式 8–10 条 / P0-8 补 ADR 未写的 6 缺口；P1-1 `restricted`/`inherit` 拒绝语义 / P1-2 审计 sink 契约 / P1-3 「只问一次」定义 / P1-4 默认 builtin 泄漏裁决 / P1-5 错误码单点化；P2-1 审计 schema 版本化字段名（design 附录）/ P2-2 legacy 测试迁移批次（附录）/ P2-3 后续 ADR 衔接占位（只留钩子不实现） |

## Why

**现状事实（可复核，2026-12-24）**：

- **只有 3 条路径创建子 `DSLEngine`**，且**都不传**审批处理器 / 执行策略 / 暴露策略 / bus / tool_backend ⇒ 全部落到 `DSLEngine` 默认装配：
  - `loop/meta_loop`（`pdk/loop_agent/src/pdk_entry.cpp:674`）、`loop/run`（`:1077`）、`loop/execute_plan`（`:485`）；
  - `loop/process_task`（`:895`）、`loop/set_parent_provider`（`:754`）、`loop/run_plan`（`:1231`）、`loop/run_verify`（`:1278`）**不**创建子引擎；
  - 唯一可用的子引擎构造入口 `DSLEngine::from_markdown(md, ILLMProvider&)`（`src/core/engine.cpp:69-77`）**只借 provider**，不注入策略/审批/bus。
- **每条子引擎路径默认 auto-approve**：`src/core/engine.cpp:109-113`（构造器）与 `:468-474`（`set_execution_policy`）均写入 `ApprovalHandler(policy_, make_test_auto_callback(true), 300000)`；`make_test_auto_callback` 只是回传固定布尔（`src/common/policy/approval_callbacks.cpp:63-67`）⇒ **审批面在子引擎上被完全短路**。
- **无审计面**：`tool.execution.start` / `tool.execution.end` / `tool.audit.completed` / `tool.audit.denied` 全部由 `ToolCoordinator` 发射（`src/common/tools/tool_coordinator.cpp:539` / `:441` / `:882` / `:370`）；子引擎 `tool_coordinator_ = nullptr`（`src/core/engine.cpp:116`）、`bus_ = nullptr`（`src/core/engine.h:281`）、`SchedulerConfig` **无 bus 字段**（`src/modules/scheduler/factory.h:29-40`）⇒ 子引擎内**一条事件都不发**（`pdk_entry.cpp` 内 `emit(` 零命中）。
- **暴露策略在子引擎路径完全失效**：`ToolExposurePolicy` 只在 harness 生效（`pdk/chat_session/src/agent_harness.cpp:296,352-354`）；子引擎那次 `build_tool_declarations(registry, wanted, strict=false)`（`pdk/loop_agent/src/pdk_entry.cpp:1102-1103`）policy 实参缺省 `nullptr`。父 `exposure_policy` / `approval_gate` / `tool_backend` **三者都不继承**。
- **工具面只有 `loop/meta_loop` 有隔离**：`apply_meta_loop_tool_whitelist`（`pdk/loop_agent/src/pdk_entry.cpp:592-638`，调用点 `:678`）把白名单收缩到 `calculate`；`loop/run` / `loop/execute_plan` **无白名单**，但子 registry 是全新 `ToolRegistry` ⇒ 宿主 `fs/*` / `shell/*` 同样不可达（**未转发**）。⚠️ `ToolRegistry` 构造默认注册 `web_search` / `get_weather` / `calculate`（`src/common/tools/registry.cpp:19-72`），`loop/meta_loop` 会清理而 `loop/run` / `loop/execute_plan` **不清理** ⇒ 与「工具面默认 `isolated`」不一致。
- **生成图权限自签**：`NodeExecutor::check_permissions`（`src/modules/executor/node_executor.cpp:113-127`）只认 `tool:` 前缀 +「工具是否注册」，失败抛裸 `runtime_error`（**不是** `ErrorCode`）；图级 `permissions` 只存不判（`src/modules/parser/markdown_parser.cpp:199-205`）⇒ 生成图自声明权限不构成授权，但当前也无「自签不得放大能力」的负向守卫。
- **错误码判定分散**：`PermissionDenied` / `ToolNotRegistered` 定义在 `src/core/types/tool_result.h:45,48`；`ToolCallExecutor` 侧统一折叠为 `approval_denied ? PermissionDenied : ToolNotRegistered`（`include/agenticdsl/tools/tool_call_executor.h:360-389,600-609`），而 DSL 路径抛 `ToolNotRegisteredError`（`src/modules/executor/node_executor.cpp:445-447,504-515`）⇒ **两条路径可能返回不同码**；ADR-0023 v1.1 的 `ensure_error_envelope`（`src/core/types/tool_result.h:469-491`）只在 `ToolCoordinator` 路径被调用（`tool_coordinator.cpp:550,832,862`）⇒ 异常路径**穿不过信封**。
- **审计载荷缺归属字段**：`audit_meta()`（`src/common/tools/tool_coordinator.cpp:66-81`）含 `request_id` / `tool_name` / `category` / `caller_layer` / `session_id`，但 `trace_id` **仅 denied 路径**有（`:379`）、`tool_call_id` **仅 `execution.*` 事件**有（`:112`）、`tool.audit.completed` 两者皆无 ⇒ **无父子/来源归属**。
- **无 `uncensored` 逃生口**：`grep -rn "uncensored" src/ pdk/ include/` = **0 命中**（现状不存在，与 ADR-0097 D3 一致；后续以负向守卫钉住）。

**为什么现在做**：

- ADR-0095 **阶段 B**（默认翻转 `enable_turn_loop`）与 objective **Gate 4**（默认暴露 `loop/meta_loop`）的前置里都写着「子引擎安全闭环」；ADR-0097 D4 明确「未来开放宿主工具转发，必须先定审批/审计/权限边界」⇒ **E3 是这两个门与未来转发 ADR 的共同地基**。
- E1 / E1.5 / E2 已全部 SHIPPED（provider 权威 + 取消域 + 单账本），objective **Gate 2 已满足** ⇒ E3 可立项；且 E3 的测试需要真实 provider 注入路径 —— E1 建立的 run scope 正好提供了它。
- 拖得越久，**默认翻转的窗口越近**（ADR-0095 签批 2026-12-21，最早约 2027-01 满足 Gate 3 四条件）⇒ 若 E3 未闭合就翻默认值，等于把「父拦子放」的策略漏洞直接推到默认路径。

## What Changes

### In Scope（E3 切片 = ADR-0097 V1–V6；本提案的 AC 只覆盖本块）

1. **子引擎契约对象（最小字段集，design 定名）**：显式携带 `tool_face`（默认 `isolated`）、`approval_mode`（继承父策略 / 无父则 fail-closed）、父策略或策略解析器、transport 能力、审计 sink、`origin`（parent tool + 子引擎种类 + run/trace 关联）。**禁止** TLS/全局作权威（ADR-0096 已否决）；**禁止**把 `ILLMProvider*` 或预算字段塞进本契约（E1/E2 域）。
2. **显式注入 seam（替换「默认 auto-approve 被子引擎继承」）**：新增「子引擎配置注入」入口（`DSLEngine` 侧 setter 或构造参数），使子引擎路径**不再**落到 `src/core/engine.cpp:109-113` 的 `make_test_auto_callback(true)` 默认。⚠️ **范围裁决（作者 2026-12-24）**：**全局 `DSLEngine` 默认 auto-approve 不动**，只改**子引擎路径**；依赖全局默认的既有测试/示例按迁移清单逐条登记，test-only 例外只在显式测试夹具可见且登记期限。
3. **三处子引擎装配点显式装配**：`loop/meta_loop`（`pdk_entry.cpp:674`）、`loop/run`（`:1077`）、`loop/execute_plan`（`:485`）在 `from_markdown` 之后显式注入第 1 条的契约；`register_react_support_tools_for_child`（`:236-330`）派生的子引擎路径同样纳入。
4. **错误码单点映射**：确立「未在有效注册表 ⇒ `ToolNotRegistered`；已注册但被工具面/审批面/策略/元数据/transport 拒绝 ⇒ `PermissionDenied`」的**单一判定层**（当前 `ToolCallExecutor` 与 `NodeExecutor` 各自判定 ⇒ 两路径可能不一致）；两码 MUST 经 ADR-0023 v1.1 的 `ensure_error_envelope` 落到 `meta.error_code` 并穿透 tool message / `tool.execution.end` / `tool.audit.completed`。
5. **审计 sink（无 bus 不等于免审计）**：定义最小审计 sink（bus 是其适配器之一），危险/拒绝调用 MUST 产出记录，字段至少含 **caller/source、tool、policy_result、trace_id、tool_call_id**；**sink 写失败对危险操作 fail-closed**（禁「静默丢弃」）；必填字段缺失 ⇒ 记 `unavailable` 且**不得伪造成功**。
6. **生成图权限不得自签**：`permissions` 只作声明/兼容检查，授权只读注册表元数据 + 父策略；生成图声明 `permissions: ["tool:fs/read"]` 而注册表/策略未授权 ⇒ **仍拒绝**（AC-E3-4 负向）。
7. **默认 builtin 泄漏清理**：`loop/run` / `loop/execute_plan` 子引擎的默认 `web_search` / `get_weather` / `calculate` 注册按「isolated（最小集）」口径裁决并清理（与 `loop/meta_loop` 白名单口径一致）。
8. **迁移清单（V6）**：逐条枚举 4 类创建/注册点 + `DSLEngine` 默认构造，每条给「现状 → 目标 → 测试/证据」；ADR-0094 D5 / V6 旧断言**改写不删**（保留回归覆盖）；既有断言原文逐字保留（`git diff --numstat` 只增不减）。
9. **表驱动真值表（V1 交付物本身）**：**只在 design.md 定义一次**；行 = 输入组合（工具面 × 审批面 × 元数据 × transport × 注册表存在性），列 = 预期结果码 / 审批询问次数 / 审计记录次数 / 审计字段。本提案只锁**维度、列定义、行数下限**。

### 锁死的语义（本提案裁决，design.md 展开为表）

- **两轴不合并、不加第三轴**：工具面三态与审批面**是两个轴**；`exposure` 只管可见性、不管审批；禁新增 `safety_level` / `uncensored` 类第三套等级。
- **`restricted` / `inherit` = 存在但禁用**：契约枚举中保留这两个取值，本轮遇到即**确定性拒绝**（固定错误码 + 可读原因），不得静默回落 `isolated`。
- **错误码按注册表存在性裁决**：本轮（不开放转发）子引擎内 `fs/*` / `shell/*` 在子 registry **未注册** ⇒ `ToolNotRegistered`（**兼容**既有断言 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:711-724`）；「已注册但不允许」⇒ `PermissionDenied`，该场景由**受控测试 registry** 构造，**不得**靠给子引擎注册宿主工具来造。
- **审批「只问一次 / 只审计一次」**：去重键 = `tool_call_id` / `request_id`；并发不同调用**互不去重**；嵌套调用继承父决策但**仍产出子引擎来源审计**。
- **transport 不可答复的判定**：callback 缺失 / 不可答复 / 超时 ⇒ 一律视为不可答复 ⇒ fail-closed；**不新增第二套审批系统**。
- **回滚边界**：只许退到更严格的 `isolated` / fail-closed；不得恢复 auto-approve / inherit / `uncensored`。

### Out of Scope（明确不做）

- **不开放宿主工具转发**（ADR-0097 D4/E 明确本轮不开放）⇒ 不给子引擎注册 `fs/*` / `shell/*`；不新增 capability 授权模型。
- 不夹带 ADR-0096 域（预算 / provider / 取消 / 用量 / 单账本）与 ADR-0023 v1.1 域（wire code 契约本身已落地）—— 本提案只保证错误码**穿透**信封。
- 不做 ADR-0095 **阶段 B 默认翻转**（`enable_turn_loop` 默认值仍为 `false`）；不默认暴露 `loop/meta_loop`（Gate 4 未开）。
- 不改已签批 ADR 正文（ADR-0097 / 0092 / 0094 / 0023 v1.1 的指针回填属 **architect 侧动作**）。
- 不引入 `uncensored` 逃生口；不改 ADR-0004 的 `Deny` 编码语义；不改 `ToolMetadata::approval` 四字段编码。
- 不做结构化并发 / `DomainWorkerPool` 行为变更；不重构事件族命名；不做审计 schema 版本化字段名（design 附录，不阻塞主线）。
- 不动全局 `DSLEngine` 默认 auto-approve（见 In Scope 第 2 条的范围裁决）；不批量重写依赖该默认的既有测试（只登记迁移清单，分批进行）。
- 不自动执行 `scripts/sync-pdk.sh` 的 commit/push 分支（独立仓发布需用户确认）。
- 不支持同一 `ChatSession` 并发 `chat()`（与 E1/E2 同口径，非本轮范围）。

## Acceptance Criteria

- [ ] **AC-E3-1 两轴真值表（V1；交付物本身）**：design.md 存在**一张**规范表（真值表**只在此处定义一次**），列为：工具面（`isolated` / `restricted` / `inherit`）× 审批面（继承父策略 / 无策略 / 无可答复 transport）× 元数据（有 / 无审批要求）× transport（可答复 / 不可答复）× 工具在有效注册表（已注册 / 未注册）× 预期结果码 × 审批询问次数 × 审计记录次数 × 审计必填字段；**表行数 ≥ 20**，且 `restricted` / `inherit` 两行的预期值**全部为「拒绝且错误码固定」**。载体：`tests/test_subengine_policy_matrix.cpp`（**表驱动**：按表行迭代并断言行 id）。命令：`ctest --test-dir build-test -R test_subengine_policy_matrix --output-on-failure`。
- [ ] **AC-E3-2 错误码语义与单点映射（V2）**：① 判定层**单一**：`ToolCallExecutor` 路径与 DSL/生成图路径对同一场景返回**同一**码（当前两处各自判定 ⇒ 须收敛到一处）；② 未在有效注册表 ⇒ `ToolNotRegistered`；已注册但被工具面/审批面/策略拒绝 ⇒ `PermissionDenied`；③ 两码 MUST 携带 ADR-0023 canonical `meta.error_code`（优先级 `meta.error_code` → 顶层 `error_code` → legacy `error.code`），并穿透 tool message / `tool.execution.end` / `tool.audit.completed`（MUST NOT 降级为 `Unknown`）；④ 兼容既有断言：现状 isolated 子引擎内 `fs/read` ⇒ `ToolNotRegistered`（`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:711-724` 原文保留，只增不减）；⑤ 「已注册但不允许」场景由**受控测试 registry** 构造并断言 `PermissionDenied`；⑥ **不得**通过给子引擎注册宿主工具来制造该场景。命令：`ctest --test-dir build-test -R "test_subengine_policy_matrix|test_meta_loop_bridge" --output-on-failure`。
- [ ] **AC-E3-3 审批传播（V3）**：四个独立断言 —— ① 父拒绝 ⇒ 子拒绝（子引擎调用返回同一 wire code）；② 需审批调用**审批回调计数 == 1**；③ 同一 `tool_call_id` **审计记录计数 == 1**（不同 `tool_call_id` 互不去重）；④ 并行 / 嵌套子引擎审批**无死锁**（测试超时内完成，用确定性 barrier，**禁 sleep**）；⑤ 无策略 / 无注册元数据 / 无可答复 transport ⇒ **fail-closed**（不得因「默认值看起来可执行」而放行）。载体：同 AC-E3-1 的表驱动用例 + 嵌套场景用例。
- [ ] **AC-E3-4 默认安全 / 无逃生口（V4）**：负向断言 —— ① 子引擎路径**不得**拿到自动批准回调（运行时断言：无可答复 transport 时危险工具调用被拒，**不是**仅靠 grep）；② 生成图声明 `permissions: ["tool:fs/read"]` 而注册表/策略未授权 ⇒ **仍拒绝**（不得自签放大）；③ 仓内**不存在** `uncensored` 开关或配置名；④ 无 bus 但配置了 audit sink 时**仍产出审计记录**（有 bus 时 bus 收到同语义记录）。静态守卫：`grep -rn "uncensored" src/ pdk/ include/` 命中数 == 0（基线同为 0）；`grep -rn "make_test_auto_callback(true)" src/ pdk/ include/ examples/ tests/` 的命中**不得新增**非测试路径命中（基线清单写进 design 附录）。载体：`tests/test_subengine_security_defaults.cpp`。
- [ ] **AC-E3-5 宿主工具默认关闭（V5）**：① `fs/*`、`shell/*` 在子引擎内**默认不可达**（负向）；② `loop/meta_loop` 白名单行为保持（`calculate` 可用、宿主工具不可用）；③ 本轮**不开放**转发：不得出现子引擎可调用宿主工具的用例；④ 未来开放须另有 ADR 与测试（本轮不实现，design 只留「默认拒绝」钩子）。
- [ ] **AC-E3-6 迁移与兼容（V6）**：design.md 的迁移清单**逐条**覆盖 4 类子引擎创建/注册点 —— `run_meta_loop`（`pdk/loop_agent/src/pdk_entry.cpp:669-690`）、`run_execute_plan`（`:481-492`）、`loop/run`（`:1073-1163`）、`register_react_support_tools_for_child`（`:236-330`）—— 外加 `DSLEngine` 默认构造（`src/core/engine.cpp:109-113`）的「现状 → 目标 → 测试」三列；每条至少有一条测试或一条显式「本轮不暴露宿主工具」的负向证据。旧断言**改写不删**：被改写的旧 SECTION 标题逐字仍存在（如 `ToolNotRegistered: generated graph calls a host tool (fs/read)`）；`git diff --numstat -- examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` **只增不减**。同时登记：默认 builtin（`web_search`/`get_weather`/`calculate`）在 `loop/run` / `loop/execute_plan` 子引擎的裁决与清理证据，及依赖全局 auto-approve 的既有测试迁移批次清单。
- [ ] **AC-E3-7 审计字段契约（D3 / V3）**：每条危险调用或拒绝调用的审计记录**至少**含 `caller/source`（子引擎来源：parent tool + 子引擎种类）、`tool`（实际工具名）、`policy_result`（具体拒绝原因，非固定值）、`trace_id`、`tool_call_id`/`request_id`；字段缺失或空值 ⇒ **FAIL**（不得以空串/固定值充数）；审计 sink 写失败时危险操作**拒绝执行**（fail-closed）；必填字段不可得时记 `unavailable` 且**不得伪造成功**审计。
- [ ] **AC-E3-8 回滚边界（D5）**：静态守卫 —— 子引擎构造路径**不得**出现 `make_test_auto_callback(true)`（仅显式 test-only 夹具命名空间可出现，且登记期限）；任何配置项都**不得**启用 auto-approve / `inherit` / `uncensored`；回滚只能退到 `isolated` / fail-closed。
- [ ] **AC-E3-9 构建与依赖**：`bash tests/test_sync_pdk_contract.sh` 通过；`ctest --test-dir build-test -LE must_realllm` 全绿且新增用例**无** `must_realllm` 标签；新增发布头（如有）须同步 `PDK_CONTRACT_DEPS` 与该脚本的发布头清单断言；独立仓本地构建 + ctest + examples 通过（`PDK_SYNC_WORK_DIR=... PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh`，**不** commit/push 独立仓）。
- [ ] **AC-E3-10 治理回填**：ADR-0097 的「关联 change」由 `backlog: loop-subengine-policy-audit` 改为实际 change 名 + V1–V6 ↔ AC-E3-* 映射（**architect 侧动作**；builder 只登记待办，不改已签批 ADR 正文）；objective §11 台账追加 E3 归档条目；ship commit 按 AGENTS.md 带 `[Reverse Indicator]` 段（正向 = V1–V6 获得机判证据；反向 = 既有子引擎能力退化量 `drop_ratio` ≤ 5%）。

## Capabilities

- **子引擎两轴安全默认**：工具面默认 `isolated` + 审批面 fail-closed，**不再**是「父拦子放」。
- **审批可传播且可断言**：父拒绝 ⇒ 子拒绝、只问一次、只审计一次、无死锁，全部有守卫。
- **错误语义可区分**：权限拒绝（`PermissionDenied`）与工具不存在（`ToolNotRegistered`）不再混同，且统一穿透 ADR-0023 信封。
- **审计可追溯**：子引擎危险调用产出含来源、工具、策略结果、trace_id、tool_call_id 的记录；**无 bus 也不免审计**。
- **生成图不可自签权限**：声明式 `permissions` 不再可能被误当作授权。
- **契约先行**：为未来「开放宿主工具转发」ADR 提供已裁决的前置清单（能力授权 / 审批归属 / 防递归 / 并发与生命周期）。
- **为 Gate 3 / Gate 4 铺路**：ADR-0095 阶段 B 默认翻转与默认暴露 `loop/meta_loop` 的安全前置从此有机器可判的基线。

## Impact

- **改动面**（design.md 定稿后按实际收敛）：`src/core/engine.{h,cpp}`（子引擎配置注入 seam + 子引擎不再继承 auto-approve 默认）、`src/modules/scheduler/factory.h`（`SchedulerConfig` 增审计/事件 sink 字段）、`src/modules/executor/node_executor.{h,cpp}`（错误码单点映射 + 生成图自签拒绝 + 信封穿透）、`src/common/tools/tool_call_executor.h`（错误码折叠点收敛）、`src/common/tools/tool_coordinator.cpp`（审计载荷补 caller/source + trace_id/tool_call_id）、`pdk/loop_agent/src/pdk_entry.cpp`（3 处子引擎装配 + `register_react_support_tools_for_child`）、`src/common/tools/registry.cpp`（默认 builtin 口径，仅在需要时）；测试：新增 `tests/test_subengine_policy_matrix.cpp` + `tests/test_subengine_security_defaults.cpp`，改写 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（**只增不减**）。⚠️ 若新增/修改**发布头**（`include/agenticdsl/**`）⇒ 必须走 AC-E3-9 的 contract 同步 + ABI 判定。
- **风险**：① 全局 `DSLEngine` 默认 auto-approve 保持不变 ⇒ 子引擎与宿主引擎行为**不一致**（刻意的范围裁决，需在 design 与 Capabilities 中写明，避免被误读为「已全局收紧」）② 子引擎默认拒绝 ⇒ 依赖 auto-approve 的既有子引擎测试/示例可能变红 ⇒ 迁移清单 + test-only 夹具登记 ③ 错误码单点收敛可能改变既有断言的错误码 ⇒ 旧断言改写不删 + 兼容行显式化 ④ 审计字段新增可能触及事件 schema ⇒ 只做**加法**、不改既有字段名 ⑤ 工具面收紧可能影响真实任务可用性（宿主工具在子引擎不可用）⇒ 这是 ADR-0097 明确的阶段性安全取舍 ⑥ 若把 `restricted` / `inherit` 实现成「运行时静默回落」⇒ 产生假安全 ⇒ AC-E3-1 负向行锁定。
- **估时**：**5–8 天**（契约对象 + 注入 seam + 3 处装配 + 错误码单点映射 + 审计 sink + 生成图自签拒绝 + 默认 builtin 清理 + ≥20 行表驱动矩阵 + 迁移清单 + 全量回归 + 独立仓本地验证）。与 E1（5 天）/ E1.5（2.5–3.5 天）/ E2（5–8 天）同量级；独立 commit（objective Gate 5：E1/E2/E3 各自独立 change 与 commit）。
- **依赖**：E1 / E1.5 / E2 **已 SHIPPED**（provider 权威 + 取消域 + 单账本）⇒ E3 的策略测试有真实 provider 注入路径可用；ADR-0097 已 ✅ Approved（2026-12-21）；ADR-0092 组 B 已闭合（仅剩 C2 前瞻守卫）；ADR-0023 v1.1 的 `meta.error_code` 已落地（commit `19313ef9`）。
- **后续**：E3 验收通过 ⇒ objective Gate 2/ADR-0097 闭合 ⇒ 解除 ADR-0095 **阶段 B**（Gate 3 四条件另计：签批后 ≥1 Sprint + 观察 ≥5 工作日 + V1/V2/V3 默认配置全绿 + 迁移清单与独立仓构建通过）与 objective **Gate 4**（默认暴露 `loop/meta_loop`）的**技术**前置（时间窗条件仍需独立满足）。
