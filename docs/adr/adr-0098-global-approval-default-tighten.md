# ADR-0098: 全局审批默认面收紧 —— 默认无审批通道 + 显式 opt-in

**日期**: 2026-12-25
**状态**: ✅ Approved（2026-12-25 作者批准（用户指令收口；显式覆盖 24h cooling-off）；审稿记录见 `.rddf/reviews/adr-0098-global-approval-default-tighten-review.md`）
⏳ tracking: shipped（2026-12-26 归档：`openspec/changes/archive/2026-12-26-dslengine-default-auto-approve-tighten/`）
**作者**: HydraForge Solo Dev（build agent 代拟）
**父决策**: [ADR-0092](adr-0092-external-tool-security-defaults.md)（D6 默认策略：无审批通道 ⇒ fail-closed；D6 硬约束：不得出现第三处审批判据）、[ADR-0097](adr-0097-subengine-capability-approval-audit.md)（D3 默认安全：旧测试夹具不得被非测试路径继承；V4 括注登记的残余）
**关联文档**: [ADR-0023 v1.1](adr-0023-v1-1-amendment-tool-error-envelope.md)（canonical `meta.error_code` 信封）、[ADR-0031](adr-0031-execution-policy.md)（`ToolCoordinator` 优先路径）、[ADR-0096](adr-0096-loop-execution-scope-authority.md)（显式注入原则）；提案 `.rddf/improvements/dslengine-default-auto-approve-tighten.md`（metis 1 轮 gap 分析落「metis 结论」段）
**关联 change**: `openspec/changes/archive/2026-12-26-dslengine-default-auto-approve-tighten/`（2026-12-25 立项；实现 `1bf6fcd5` + `b5640ded`；合并/治理回填 `b667342e`；验收 `.rddf/reviews/dslengine-default-auto-approve-tighten-verify.md`；ABI `.rddf/reviews/dslengine-default-auto-approve-tighten-abi.md`；verdict `.rddf/state/verifier/.ac-verdict-dslengine-default-auto-approve-tighten.json`）
**AC 映射**: D1 ↔ AC-B1｜D2 ↔ AC-B2｜D3 ↔ AC-B3｜D4 ↔ AC-B4｜D5 ↔ AC-B5 + AC-B7 + AC-B8｜D6 ↔ AC-B6 + AC-B9（AC 定义见 `openspec/changes/dslengine-default-auto-approve-tighten/proposal.md` §Acceptance；与本文 D/V 冲突时**以本文 D/V 与 V1–V7 为准**）
**审稿记录**: `.rddf/reviews/adr-0098-global-approval-default-tighten-review.md`

---

## 背景与问题

- **实测**：全局默认审批回调是**测试夹具**。`src/core/engine.cpp:110-114`（构造器）与 `src/core/engine.cpp:471-477`（`set_execution_policy`）都把 `make_test_auto_callback(true)` 装成默认 ⇒ 非测试路径下，`PolicyMode::Agent` 中需审批的工具调用**被自动放行**。
- **与已签批 ADR 冲突**：ADR-0092「无策略 / 无注册元数据 / 无可答复 transport ⇒ fail-closed」；ADR-0097 D3「旧测试夹具不得被非测试路径继承」。ADR-0097 的 V4 判据原文自带限定（「**限已注入契约的子引擎路径**」），其括注把全局默认登记为「**本 ADR 范围外**」⇒ 这是**已登记的残余**，不是新发现。
- **在树已有正确机制**：子引擎路径就是靠「`ApprovalHandler` 无 callback ⇒ 第四步拒绝」实现 fail-closed（`src/common/policy/approval_handler.cpp:56-59` 的 `if (!callback_) return false;`，由 `engine.cpp:496-499` 的 `apply_subengine_contract` 装出）⇒ 全局默认只需**复用同一机制**，不新增第三处审批判据（ADR-0092 D6）。
- **规模是实测的**：`make_test_auto_callback` 全仓 grep 行命中 49（`src/core` 2 行 = 引擎自身 2 个调用点、`src/common/policy` 2 行 = 定义/声明、`tests/` 29 行（11 个文件）、`examples/` 16 行（5 个文件，均在 `pdk_chat_demo/tests/`））；`tests/`+`examples/` 中 `DSLEngine::from_markdown` 直接构造 105 处（**清单口径还须补** `from_file` / 默认构造 / vector 构造）；`set_execution_policy` **仓内零调用者**（⇒ 仓内迁移成本≈0，但它是公开成员函数 `engine.h:196-197` ⇒ **外部兼容成本未知**）；`examples/pdk_chat_demo` 走自建 `ToolCoordinator` + 显式审批门 ⇒ **不在受影响面**，但须登记。
- **需要裁决的**（决策，不是实现细节）：① 默认收紧成什么形态 + 逐情形的放行面真值表；② 拒绝归因的**信息来源**（当前接口给不出）与 typed 拒绝/错误信封路径；③ 显式 opt-in 的唯一性口径与组合规则；④ 守卫与迁移清单口径；⑤ 可执行的回滚路径；⑥ 逃生口禁令的落法。

## 决策

### D1 — 默认形态：保留审批处理器，仅把**默认 callback** 置空

**适用域**：**宿主 `DSLEngine` 的直接 handler 路径**（无 `ToolCoordinator`、无子引擎契约）。`ToolCoordinator` 路径与子引擎契约路径**不在本 ADR 范围**（前者优先级更高，见 D3；后者自带 policy+transport，见 D6）。

- 默认仍 `PolicyFactory::create(Agent)`、`approval_handler_` 仍创建（保留 `should_execute`（Plan 模式）与策略判定语义）⇒ **仅第四步**（需要审批且 callback 存在时）由「自动批准」变为「无通道 ⇒ 拒绝」。
- **收紧前后真值表**（每行 = 一个可机判情形）：

| 情形 | 收紧前 | 收紧后 |
|---|---|---|
| Agent + ReadOnly + 无 `force_approval_always` | 放行（`can_skip`，callback 0 次） | **同**（放行，callback 0 次） |
| Agent + ReadOnly + `force_approval_always` | 第四步 ⇒ 自动批准 | 第四步 ⇒ **拒绝**（无通道） |
| Agent + 非 ReadOnly + 不需审批 | 放行（第三步） | **同**（放行） |
| Agent + 需审批 | 第四步 ⇒ 自动批准 | 第四步 ⇒ **拒绝**（无通道） |
| Plan（任意工具） | 第一步 `should_execute=false` ⇒ 拒绝 | **同**（拒绝，不变） |
| Yolo + 非 force 工具 | `can_skip` 放行 | **同**（放行） |
| Yolo + force 工具 | 第四步 ⇒ 自动批准 | 第四步 ⇒ **拒绝**（无通道） |
| 有 `ToolCoordinator` | 走 coordinator | **同**（不受影响） |
| 子引擎契约路径 | 契约自带 policy/transport | **同**（不受影响） |
| 无 coordinator 且无 handler（D6 fallback 路径，`node_executor.cpp:970-991`） | 走 `FailClosedReadonlyPolicy` fallback | **同**（不在本 ADR 适用域，不变） |

⇒ 放行面变化**仅限**「需要审批且原 callback 会批准」的那一类调用；其余逐项**不变**（本表即 V1 的判别力来源）。

- 构造器与 `set_execution_policy` **两处默认**都改；`set_execution_policy` **保留**（公开成员函数，外部消费者未知 ⇒ 删/失败化属独立 breaking 决策，本 ADR 不做）⇒ 「仓内迁移成本≈0，外部兼容成本未知」。
- **不改**默认 policy 语义、不改 `FailClosedReadonlyPolicy`、不改 `PolicyMode::Yolo` 语义（Yolo 不是审批 opt-in，见 D3）。

### D2 — 归因必须由**结构化 outcome** 提供；宿主拒绝走 typed 错误信封

- **接口层**：`IApprovalHandler::process_request` 改为返回**结构化 outcome**（四值：`approved` / `denied_by_policy` / `no_transport` / `denied_by_approval`）。理由（当前接口给不出）：执行器只拿到 `bool`，且 callback 是 `ApprovalHandler` 的私有成员 ⇒ 无法区分「Plan 第一步策略拒绝 / 无 policy / 第四步无 transport / callback 明确拒绝」。发布面口径：`IApprovalHandler` 不在 PDK 三清单（`PDK_CONTRACT_DEPS` / `PDK_EXTRA_PUBLIC_HEADERS` / `PDK_HEADER_DEPS`，`scripts/sync-pdk.sh:62-129`）⇒ **PDK 发布面清单不变**；但 `AGENTICDSL_INSTALL_SDK=ON` 会安装整个 `include/` 及部分 `src/` 头（`CMakeLists.txt:395-406`），且 `include/agenticdsl/pdk/cross_cutting/icross_cutting_pattern.h:17,38` 公开持有 `IApprovalHandler*` ⇒ 这是**条件安装 SDK 头的源码破坏性变更**：仓内既有 `bool ... override` 桩与 `if (!...process_request(...))` 调用点（`tool_coordinator.cpp:759`、`mutation_governor.cpp:164`、`node_executor.cpp:981` 等）须逐条适配；bool 适配器**依托保留的 legacy bool 接口/包装器**承接旧实现。`!policy_`（`approval_handler.cpp:37-39`）在宿主直接路径由 `engine.cpp:110,472` 保证非空 ⇒ 不可达；子引擎 `no_policy` 仍由 `subengine_ctx_->has_policy` 承担。
- **outcome → `DenialReason` 映射（单点，不猜）**：`approved` ⇒ 放行；`denied_by_policy` ⇒ `DenialReason::denied_by_policy`（`src/core/types/tool_result.h` **additive 枚举值，追加在枚举末尾以保既有数值不变**；`map_denial_to_error_code` ⇒ `PermissionDenied`，`is_retryable` ⇒ `false`）；`no_transport` ⇒ `DenialReason::no_transport`；`denied_by_approval` ⇒ `DenialReason::denied_by_approval`。`tool_result.h` 在发布面（`PDK_HEADER_DEPS`）⇒ 枚举加值属 additive（`sizeof` 不变、源码兼容）⇒ `PDK_CONTRACT_DEPS` 17 头清单不变。
- **兼容**：既有 bool 实现由**适配器**映射为保守默认（`true ⇒ approved`；`false ⇒ denied_by_approval`，即不放行）⇒ 过渡期只有**一个**权威 outcome 来源。
- **不得重算 policy**：`NodeExecutor` 只能消费 outcome，不得自行判断策略（否则形成 ADR-0092 D6 禁止的第三处判据）。
- **子引擎既有真值表优先（显式分支，去歧义）**：`subengine_ctx_` 非空时，既有三格判定序**逐字不变**（`deny_without_parent_policy ⇒ no_transport`、`!has_transport ⇒ no_transport`、`!has_policy ⇒ no_policy`，`node_executor.cpp:935-943`）；三格都不命中时改用 `outcome` 映射（`denied_by_policy ⇒ DenialReason::denied_by_policy`、`denied_by_approval ⇒ DenialReason::denied_by_approval`）。宿主直接路径完全按 outcome 映射。⇒ ADR-0097 T1–T26 与父拒绝 / 无策略 / 审计失败用例必须回归。
- **typed 拒绝 + 信封**：宿主路径的 `deny_tool_call`（`node_executor.cpp:1085-1098` 现抛裸 `std::runtime_error` ⇒ `error_code` 仍 `nullopt`）改为抛既有 **`ToolCallDeniedError`**（`node_executor.h:58-62`；`ExecutionSession` 只 `dynamic_cast<const ToolCallDeniedError*>`，`execution_session.cpp:351-359,357`）⇒ 引擎层 `ExecutionResult.error_code` = `PermissionDenied`（`map_denial_to_error_code`，`tool_result.h:266-281`）；`ToolCoordinator` 路径的 canonical `meta.error_code` = `PermissionDenied` 同理成立（ADR-0023 v1.1）。
- **观测层分清**：`DSLEngine::run` 返回 `ExecutionResult{success, error_code}`（**不是** `ToolResult`）⇒ 判据分两层立：① 引擎层 `ExecutionResult.error_code`；② `ToolResult.meta.error_code` / harness message / 事件 ⇒ 须走 `ToolCoordinator` 路径（V2 明确分层）。
- **`is_retryable` 翻转是预期迁移**：`nullopt`（`!success` ⇒ 可重试）→ `PermissionDenied`（默认 ⇒ 不可重试）⇒ 显式裁决为**预期**（拒绝不是可重试故障；ADR-0023 要求错误码显式化）⇒ 记入后果章 + 迁移清单（既有依赖「可重试」的断言逐条登记）。
- **本期不区分**「拒绝 / 超时 / 不可答复」三种 callback 结果（需扩展 callback 结果类型；且现状 `make_event_bus_callback` 发事件即 `return true` ⇒ 非空 callback 本身就不等于「可答复」）⇒ 这三种一律归 `denied_by_approval`，**登记为残余**（不得写成已由 D2 覆盖）。

### D3 — 显式 opt-in 的唯一性口径与组合规则

- **唯一性的准确口径**：**宿主直接 handler 路径的唯一 transport 注入 API**（本 ADR 固定其签名为 `set_approval_callback(ApprovalCallback)`）。明确**排除**两类既有入口：`set_tool_coordinator`（`ToolCoordinator` 路径，优先级更高，符合 ADR-0031 方向）与子引擎契约 `apply_subengine_contract(contract.transport)` ⇒ 「不存在其它合法显式路径」**不属实**；本 ADR 的说法是「直接 handler 路径没有轻量显式通道，容易迫使调用方恢复开关或接受更重迁移（`ToolCoordinator`）」。
- **组合规则**（防止契约与宿主 opt-in 脱节）：
  1. 契约绑定的引擎上调用宿主 setter / `set_execution_policy` ⇒ **失败且不改状态**（否则重建 handler 会让契约的 policy/transport 与 `SubEngineRuntimeContext.has_policy/has_transport` 脱节，违反 D6「子引擎路径不变」）。**失败载体**：`set_approval_callback` 返回 `bool`（false = 拒绝且不改状态）；`set_execution_policy` 保持 `void` 签名（不引入无谓 ABI 破坏）⇒ 在契约绑定引擎上**抛 `std::logic_error` 且不改状态**（fail-loud，不得静默忽略）。
  2. `set_execution_policy` 在已有显式 callback 时**保持**该 callback（不覆盖）。
  3. 重复注入 = 覆盖；注入空 callback = 重置为「无通道」。
  4. 只允许在**无在途 `run()`** 时修改（否则生命周期竞态）；在途期间调用 ⇒ 失败且不改状态（载体同规则 1：`set_approval_callback` 返回 `false`；`set_execution_policy` 抛 `std::logic_error`）。
  5. **callback 读回通道（D2 私有成员 × 规则 2 保留）**：`DSLEngine` 持有 concrete `unique_ptr<ApprovalHandler>`（`engine.h:299`）⇒ `set_execution_policy` 重建 handler 时须保留既有显式 callback。实现通道 = **引擎侧另存显式 callback 副本**（非发布面私有位；重建时回填）—— **不扩 `IApprovalHandler` 抽象接口**（避免扩大签名破坏面）。
- `PolicyMode::Yolo` **不视为** opt-in（仍有 `force_approval_always` floor）；本 ADR 不改 Yolo 语义。

### D4 — 逃生口禁令与守卫口径（自洽版）

- 不得以「保持既有测试绿」为名新增任何自动批准开关/豁免机制（ADR-0097 D3/D5）；不得新增 env / 配置文件 / CLI flag / 全局豁免名单 / per-tool 白名单。
- `make_test_auto_callback` 的**定义**保留在 `src/common/policy/approval_callbacks.*`，但**非测试面调用点归零**（`src/`·`pdk/`·`include/` 的**调用** = 0；定义处不计调用）⇒ 守卫按**调用点计数**写，不按「命中数」写（否则与「定义仍在 src」自相矛盾）。
- 守卫扫描面**只含**源代码 / env / 配置解析面（`src/`·`pdk/`·`include/`·`scripts/`·`tools/` 的解析面），**排除**文档与守卫脚本自身 ⇒ 避免「守卫 grep 命中自己」的**自匹配**判据（不可满足的判据等于没有判据）。
- `set_tool_coordinator` 与子引擎契约的 transport **不算**「第二个直接 handler 入口」⇒ 守卫口径写清。

### D5 — 迁移分期、可机判清单与**可执行**回滚

- **四段分期**，每段独立 commit 且全量绿：① 加显式 opt-in API（**行为不变**）→ ② 迁移受影响调用点为显式注入 → ③ 切默认（callback 置空 + D2 归因/信封）→ ④ 全量回归 + examples + 真 LLM 面登记。
- **第②段不是合法部署回滚点**：该段仍保留隐式 auto-approve 默认 ⇒ 若第③段出问题，**回退到第②段被 D5 禁止**（它恢复了隐式自动批准）⇒ 明写「第②段仅供历史 bisect 辅助，**不是**合法部署回滚点」。
- **可执行回滚**：允许「**保持空默认 callback 不变**，仅回滚 D2 的接口/信封实现」这类**同等或更严格**的回滚；**禁止**任何恢复隐式 auto-callback 的 revert；回滚只能更严（可收紧 opt-in 适用范围、缩短豁免期限）。
- **回滚演练**（V7）：实际执行一次允许的回滚（或禁用 opt-in）+ 重跑默认负向测试 ⇒ 证明回滚制品**没有**恢复隐式自动批准；**若无法演练 ⇒ 不得把回滚章写成已具备路径**。
- **清单口径**（四类构造点全覆盖）：`from_markdown` / `from_file` / 默认构造 / vector 构造 ⇒ 条目用「**文件 + 稳定符号或测试名 + 处置 + 登记日期 + 运行时证据**」，**行号只作生成信息**（行号随插入漂移）；清单须区分三类：① 受影响调用点 ② 显式注入点（`ToolCoordinator` 等，**不在影响面**）③ 不受影响但须登记。
- **ctest 判据**：比较**排序后的测试名集合** + exit code（**禁止**用新增测试数掩盖删除旧测试 ⇒ 不得只看总数）；同时要求总数 ≥ **411**、有效 PASS ≥ **397**。
- **examples**：逐个运行 exit 0（登记「显式注入」是**迁移处置**，**不是**免运行理由）。
- **真 LLM 面**：每项登记 `passed` / `environment_blocked` / `not_run` + 命令 + 证据 ⇒ **登记 ≠ 通过**（CI 主动跳过）。

### D6 — 不改动的面与必须同步的过期文本

- **不改**：`ToolCoordinator` 语义、`FailClosedReadonlyPolicy`、`PolicyMode::Yolo` 语义、`ApprovalHandler` 的全局默认构造语义（收口在 `DSLEngine` 构造点）；**不触碰** ADR-0097 的子引擎契约面（`apply_subengine_contract` 仍以契约自带 policy+transport 重建 handler ⇒ 子引擎路径行为不变）。
- **必须同步的过期文本**（随本 ADR 更新，不静默删除）：`src/core/engine.h:199-206` 与 `src/core/engine.cpp:479-481` 仍写「全局 auto-approve 保持原样」；`tests/test_subengine_security_defaults.cpp:79-92` 仍断言默认自动批准成功、`:211-214` 仍要求生产面**恰好两处**命中 ⇒ 二者以**新安全断言**替换并进迁移清单。
- 本 ADR **不开放**宿主工具转发（ADR-0097 D4 仍另立 ADR）。

## 选项对比

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. 保留 handler + 默认 callback 置空 + 结构化 outcome 归因 + typed 拒绝信封 + 宿主直接路径唯一 opt-in + 四段迁移 + 可执行回滚** | ✅ 采纳 | 复用子引擎路径已在用的「无 callback ⇒ 拒绝」机制（`approval_handler.cpp:56-59`），不新增第三处判据；`IApprovalHandler` 不在发布面 ⇒ 结构化 outcome 不扩发布面；放行面变化最小（真值表逐项可判）；归因由 outcome 单点提供（执行器不重算 policy） |
| B. 默认不建 `approval_handler_`（走 D6 既有默认路径 `FailClosedReadonlyPolicy`） | ❌ 否决 | fallback 会拒绝 Agent 原本放行的非 ReadOnly 免批工具，同时在 Plan 下**可能更宽**（Plan 原本拒绝的 ReadOnly 在 fallback 下按 D6 放行）⇒ 既可能更窄也可能更宽，不可预测 |
| C. 默认 policy 换 `FailClosedReadonlyPolicy`（handler 保留） | ❌ 否决 | 属**独立的策略收紧**（另立 ADR + 独立迁移面）；且该类的 `request_approval` 恒拒绝并不等于绝对安全（配非空 callback 仍可被 callback 批准）⇒ 不能把类名当安全保证 |
| D. 新增 `auto_approve` / `set_auto_approve(bool)` / `--allow-auto-approve` / env / 全局豁免名单 | ❌ 否决 | 新逃生口，正面违 ADR-0097 D3/D5；CI 静默开启 ⇒ 治理不可审计 |
| E. 只把 `true` 换 `false`，不交付 opt-in API | ❌ 否决 | 直接 handler 路径将没有轻量显式通道 ⇒ 迫使调用方恢复开关或接受更重迁移；但「生产无任何合法路径」的理由**不成立**（`ToolCoordinator` 已存在） |
| F. 用 bus 事件替代 callback 做审批 | ❌ 否决 | 审批是同步回调不是事件流；`make_event_bus_callback`「发事件即 `return true`」恰好证明「事件发出 ≠ 收到审批答复」 |
| G. 静默改既有断言 / 删除失败测试以保持绿 | ❌ 否决 | 违反 AGENTS.md ANTI-PATTERNS ⇒ 以清单 + 登记日期 + 守卫替代 |
| H. **复用既有 `set_tool_coordinator` 作为唯一生产 opt-in，不新增 callback setter** | ❌ 否决（但须入表） | 复用既有入口、方向与 ADR-0031 一致；但迁移调用会同时获得 layer/schema/audit 等语义 ⇒ **回归面明显大于 A** |
| I. **构造期注入 callback（依赖注入）** | ❌ 否决（但须入表） | 避开运行期替换 handler 的顺序/生命周期问题；但 105+ 构造点迁移更重，且与 `set_execution_policy` 重建 handler 的交互须额外处理 |

## 后果 / 代价

**正面**
- 生产默认路径不再自动批准；ADR-0092 的「无可答复 transport ⇒ fail-closed」从子引擎局部事实变成全局默认事实。
- 拒绝归因由**单一权威来源**（结构化 outcome）提供 ⇒ 执行器不猜、不重算 policy ⇒ 归因来源单一、执行器不猜（callback 粒度残余见 D2）。
- typed 拒绝 ⇒ 宿主路径也产出 canonical `PermissionDenied`（ADR-0023 v1.1 信封在宿主路径同样成立）。
- 显式 opt-in 口径明确（宿主直接路径唯一）+ 守卫不靠不可满足的自匹配判据 ⇒ 后续想加逃生口会被守卫拦下。

**负面 / 风险**
- **放行面收窄**：所有依赖默认自动批准的宿主路径需审批调用会拒（这是有意的安全收紧 ⇒ 须逐条登记受影响调用点）。
- **`IApprovalHandler` 契约变更**（内部接口，发布面清单不变）⇒ 仓内实现与调用点须适配；既有 bool 实现需适配器 ⇒ 过渡期须保证只有**一个**权威 outcome 来源。
- **`is_retryable` 翻转**（`nullopt` 可重试 → `PermissionDenied` 不可重试）⇒ 属行为变更，须登记依赖「可重试」的断言。
- **typed 拒绝影响面**：宿主路径拒绝从裸 `std::runtime_error` 改为 typed 错误 ⇒ 既有捕获 `std::runtime_error` 的代码路径须复核（子引擎路径已是 typed ⇒ 不受影响）。
- **归因三分之残余**：拒绝 / 超时 / 不可答复本期不区分（归 `denied_by_approval`）⇒ 须扩展 callback 结果类型才能细分（登记为残余）。
- **迁移噪音**：清单须区分「`ToolCoordinator` 显式注入点」与「直接构造 `DSLEngine` 的受影响用例」，否则清单被噪音淹没。
- **不可 bisect**：一次性切默认会产生中间红态 ⇒ 四段分期；且第②段**不是**合法部署回滚点。
- **真 LLM 面**：CI 主动跳过 ≠ 通过 ⇒ 迁移完成的判据不能只看 CI 绿灯。
- **下游影响**：[ADR-0099](adr-0099-loop-parent-policy-propagation-channel.md)（父审批传播通道）**依赖本 ADR 先落地** ⇒ 否则宿主默认夹具可能被传播进子引擎（正面撞 ADR-0097 D3/V4）。

**回滚**
- 只能退到**同等或更严格**：允许「保持空默认 callback 不变，仅回滚 D2 的接口/信封实现」；**禁止**任何恢复隐式 auto-callback 的 revert；第②段仅供历史 bisect 辅助。

## Verification（可勾选验收判据）

> **闭合（2026-12-26）**：change `openspec/changes/dslengine-default-auto-approve-tighten/` 已实施并验收（报告 `.rddf/reviews/dslengine-default-auto-approve-tighten-verify.md`，AC-B1..B9 PASS；AC-B6 含 1 条预存 `agent_simple` DSL 缺陷登记；AC-B9 为 4/14 PASS + 10/14 `environment_blocked` 登记）⇒ V1–V7 勾选。

- [x] **V1 路径矩阵（判别力，逐项可判）**（↔ AC-B1）：构造器与 `set_execution_policy(Agent)` **各跑一遍**，覆盖 ① 普通 ReadOnly 放行且 callback 调用 **0** 次 ② forced ReadOnly **拒绝**且 `invoked==0` ③ 非 ReadOnly 免批放行 ④ 需审批工具拒绝且 `invoked==0` ⑤ 显式 allow / deny 各一次且 callback 恰好调用 **1** 次 ⑥ Plan / Yolo / `ToolCoordinator` / 子引擎契约四条路径作对照且**行为不变**。
- [x] **V2 归因与 wire code **拆成两条独立断言** + 消融**（↔ AC-B2）：① **原因**断言（`no_transport` / `denied_by_approval` / `denied_by_policy` 三值分别可触发）② **wire code** 断言（引擎层 `ExecutionResult.error_code == PermissionDenied`；`ToolResult.meta.error_code` / harness / 事件侧须走 `ToolCoordinator` 路径另立一条）③ 两项**消融**：把原因改回 `denied_by_approval` ⇒ **原因测试必须红**；把 typed envelope 改回裸异常 ⇒ **全链测试必须红**；④ 子引擎须重跑 ADR-0097 T1–T26 + 父拒绝 / 无策略 / 审计失败用例（**子引擎既有真值表不被覆盖**）。
- [x] **V3 唯一性（可枚举）+ 组合规则**（↔ AC-B3）：对 `DSLEngine` 公开 API 与构造入口做**基线 diff** ⇒ 不存在**第二个直接 handler** transport 入口；另测 注入顺序 / 重复注入 / 空 callback 重置 / **在途 `run()` 期间注入**（拒绝且状态不改）/ 契约绑定引擎上调用宿主 opt-in ⇒ **契约不变且状态不改**。
- [x] **V4 守卫（口径自洽）**（↔ AC-B4）：非测试面 `make_test_auto_callback` **调用点计数 = 0**（定义处不计）；`src/core/engine.cpp` 调用 = 0；`AUTO_APPROVE` 扫描**只含**源代码 / env / 配置解析面且**排除**守卫与文档自身 ⇒ 0；无 `auto_approve` / `uncensored` 形态新开关（基线 0）。
- [x] **V5 迁移清单 + ctest 判据**（↔ AC-B5 + AC-B7 + AC-B8）：清单覆盖四类构造点（`from_markdown` / `from_file` / 默认构造 / vector 构造），条目用「文件 + 稳定符号或测试名 + 处置 + 登记日期 + 运行时证据」（行号仅生成信息）；ctest 比较**排序后的测试名集合** + exit code（不以新增数掩盖删除）；总数 ≥ **411**、有效 PASS ≥ **397**；`bash tests/test_sync_pdk_contract.sh` 4/4；**发布面头清单不变**。
- [x] **V6 examples + 真 LLM 面**（↔ AC-B6 + AC-B9）：`examples/` 可运行示例**逐个运行 exit 0**（登记显式注入**不是**免运行理由）；`examples/pdk_chat_demo` 的 `ToolCoordinator` 路径 PASS 且未被误改；真 LLM 每项登记 `passed` / `environment_blocked` / `not_run` + 命令 + 证据（**登记 ≠ 通过**）。
- [x] **V7 回滚演练**（↔ AC-B8）：实际执行一次**允许的**回滚（回滚 D2 的接口/信封实现，或禁用 opt-in）+ 重跑默认负向测试 ⇒ 证明回滚制品**没有**恢复隐式自动批准；**无演练 ⇒ 不得声称已具备回滚路径**。

## 后续（不在本 ADR 内）

- 宿主直接 handler 路径之外的两类审批入口（`ToolCoordinator` 优先路径、子引擎契约 transport）⇒ 本 ADR 只声明口径与组合规则，不改其语义。
- 宿主工具转发开放 ⇒ 仍按 ADR-0097 D4 另立 ADR。
- `PolicyMode::Yolo` 语义收紧（若需要）⇒ 另立决策；本 ADR 只记录「Yolo 不是审批 opt-in」。
- callback 结果类型扩展（区分拒绝 / 超时 / 不可答复）⇒ 另立决策（本期归 `denied_by_approval` 并登记为残余）。
- 父审批传播通道 ⇒ [ADR-0099](adr-0099-loop-parent-policy-propagation-channel.md)（**依赖本 ADR 先落地**）。
