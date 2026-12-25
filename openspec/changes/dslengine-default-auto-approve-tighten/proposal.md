# dslengine-default-auto-approve-tighten

**ac_sharing**: full
**source_improvement**: dslengine-default-auto-approve-tighten
**siblings**: []
**ac_convergence**: ADR-0098 D1–D6 / V1–V7（本 change 的 AC 以 ADR 为准；与 improvement 草稿 AC 的逐条差异见文末「P0 收敛记录」）

## Why

- **活口子的实测位置**：`src/core/engine.cpp:110-114`（构造器）与 `src/core/engine.cpp:471-477`（`set_execution_policy`）都把**测试夹具** `make_test_auto_callback(true)` 装成全局默认审批回调 ⇒ 非测试路径下，`PolicyMode::Agent` 中 `requires_approval_in_agent=true` / `force_approval_always=true` 的工具调用**被自动放行**。
- **与既有 ADR 直接冲突**：ADR-0092「无策略 / 无注册元数据 / 无可答复 transport ⇒ fail-closed」；ADR-0097 D3「旧测试夹具的 `make_test_auto_callback(true)` 不得被非测试路径继承」。ADR-0097 的 V4 判据原文自带限定「**限已注入契约的子引擎路径**」，其括注也把全局默认登记为「**本 ADR 范围外**」⇒ 这条是**已登记的残余**，不是新发现。
- **规模是实测的**：`make_test_auto_callback` 全仓 49 处 —— `src/core` 1 处（引擎自身，2 个调用点）、`src/common/policy` 2 处（定义）、`tests/` 11 处、`examples/pdk_chat_demo/tests/` 5 处；测试/示例中 `DSLEngine::from_markdown` 直接构造 **105** 处 ⇒ 受影响面真实但有界（真正受影响的只是「不注入 ToolCoordinator、直接构造引擎且触发需审批工具」的用例）。
- **为什么现在做**：这是 ADR-0097/ADR-0092 两份已签批 ADR 共同留下的最后一个「生产默认不安全」的缺口；且 `loop-parent-policy-propagation-channel`（A）一旦开始传播父侧审批结论，**默认夹具若不先收紧就会被带进子引擎**（见 A 的 metis 结论）⇒ B 是 A 的前置。
- **决策已签批**：[ADR-0098](../../docs/adr/adr-0098-global-approval-default-tighten.md) ✅ Approved（2026-12-25，作者显式覆盖 24h cooling-off；审稿记录 `.rddf/reviews/adr-0098-global-approval-default-tighten-review.md`）—— D1–D6 已定稿、V1–V7 已给判据 ⇒ 本 change 不再需要「先立 ADR」这一步，直接按 ADR 实施。

## What Changes

**In Scope**:

- **① 加唯一显式 opt-in API（行为不变）**（ADR-0098 D3）：宿主直接 handler 路径的唯一 transport 注入 API = `DSLEngine::set_approval_callback(ApprovalCallback)`；引擎侧另存显式 callback 副本（`set_execution_policy` 重建 handler 时回填，不扩 `IApprovalHandler` 抽象接口）；组合规则逐条实现 —— 契约绑定的引擎上调用宿主 setter / `set_execution_policy` ⇒ 失败且不改状态（有在途 `run()` 期间同样失败且不改状态；载体：`set_approval_callback` 返回 `bool`，`set_execution_policy` 抛 `std::logic_error`）。
- **② 迁移受影响调用点为显式注入**（出可机判迁移清单，四类构造点全覆盖）。
- **③ 切默认**（ADR-0098 D1）：构造器与 `set_execution_policy` 两处默认 callback **置空**；默认 policy 仍为 `PolicyFactory::create(Agent)`；`approval_handler_` 仍创建（保留 `should_execute`（Plan 模式）与策略判定语义），仅第四步由「自动批准」变为「无通道 ⇒ 拒绝」。
- **③ 附带的 D2 改造面（结构化 outcome + typed 拒绝信封）**：`IApprovalHandler::process_request` 改返回**结构化 outcome**（`approved` / `denied_by_policy` / `no_transport` / `denied_by_approval`）；`DenialReason::denied_by_policy` 作 **additive** 枚举（追加在枚举末尾以保既有数值不变，`map_denial_to_error_code` ⇒ `PermissionDenied`）；宿主路径 `node_executor.cpp:1085-1098` 的裸 `std::runtime_error` ⇒ typed `ToolCallDeniedError`（`node_executor.h:58-62`）⇒ 引擎层 `ExecutionResult.error_code == PermissionDenied`；既有 bool 实现经**适配器**映射（`true ⇒ approved`；`false ⇒ denied_by_approval`，即不放行）⇒ 过渡期只有一个权威 outcome 来源；子引擎既有三格判定序（`deny_without_parent_policy ⇒ no_transport` / `!has_transport ⇒ no_transport` / `!has_policy ⇒ no_policy`）**逐字不变**；执行器只消费 outcome，MUST NOT 重算 policy（避免 ADR-0092 D6 禁止的第三处判据）。
- **④ 全量回归 + examples + 真 LLM 面登记**（ADR-0098 D5/V6）+ **回滚演练**（V7：实际执行一次允许的回滚并重跑默认负向测试）。
- **D6 必须同步的过期文本**（随本 change 更新，**不静默删除**）：`src/core/engine.h:199-206` 与 `src/core/engine.cpp:479-481` 仍写「全局默认不动 / auto-approve 保持原样」；`tests/test_subengine_security_defaults.cpp:80-92` 仍断言默认自动批准成功；`:211-214` 仍要求生产面「恰好两处命中」⇒ 四处均以**新安全断言 / 新注释**替换并进迁移清单。
- **spec delta**：`openspec/changes/dslengine-default-auto-approve-tighten/specs/execution-policy/spec.md`（MODIFIED 4 条 requirement + ADDED 2 条；已过官方形态守卫与场景守恒校验）。
- **四段分期落成 tasks.md 的分期勾选项**（每段独立 commit 且全量绿；第 ② 段**不是**合法部署回滚点）。

**Out of Scope**:

- ❌ 新增 `bool auto_approve` / `set_auto_approve(bool)` / `--allow-auto-approve` / `HFS_AUTO_APPROVE` 等任何**逃生口**（ADR-0097 D3/D5）。
- ❌ 全局豁免名单（按工具名 / 文件路径 / test target 放行）或 per-tool 白名单；豁免只允许「测试代码显式注入 callback」，且仅 `tests/**`·`examples/*/tests/**` 可见 + 登记日期。
- ❌ 静默改既有断言 / 删除失败测试（AGENTS.md ANTI-PATTERNS）。
- ❌ 只把 `true` 换 `false` 而**不交付**唯一 opt-in API（否则后人必加回开关）。
- ❌ 只改构造器不改 `set_execution_policy`（或反之）—— 两条路径都改且都测。
- ❌ 改 `ApprovalHandler` 的**全局默认构造语义**（影响面不可控）—— 收口在 `DSLEngine` 构造点；不改 `FailClosedReadonlyPolicy`；不删 / 不改 `PolicyMode::Yolo` 语义（Yolo 不是审批 opt-in，保留 `force_approval_always` floor）；不改 `ToolCoordinator` 语义。
- ❌ 用 bus 事件替代 callback 做审批；不新增 env / 配置文件 / CLI flag。
- ❌ 不改 ADR-0092 / ADR-0097 的决策语义。
- ❌ **不实施 A**（`loop-parent-policy-propagation-channel`，ADR-0099）—— A 依赖本 change 先落地（B 不落地 ⇒ A 不得实施）。
- ❌ 不回填 ADR-0098 的「关联 change」指针与 AC 映射（`docs/adr/**` 属 architect 写集，builder 不得单方面改已签批 ADR 正文）。
- ❌ **不代 architect 加 ADR-0098 的 `adr_lint` tracking 标记**：本 change 的目录名不含 `0098` ⇒ ADR-0098 过 24h 后 `tools/adr_lint.py` 会报 `ADR-TRACKING-01`（实测：0095/0096/0097 已如此告警）⇒ 修复项 = architect 在 ADR-0098 头部加 `⏳ tracking: pending` 或 `代码 ship: N/A (docs-only)`（**builder 不得改已签批 ADR 正文**）⇒ 登记为 architect 侧动作。
- ❌ 本期不区分「拒绝 / 超时 / 不可答复」三种 callback 结果（一律归 `denied_by_approval`，登记为**残余**）；不引入硬超时 / watchdog。
- ❌ 不开放宿主工具转发（ADR-0097 D4 仍另立 ADR）。

## Capabilities

- 从「全局默认自动批准（非测试路径也会放行需审批调用）」变成「默认无审批通道 ⇒ fail-closed + 唯一显式 opt-in」。
- 从「哪些用例依赖默认自动批准靠人记」变成「可机判的迁移清单 + 静态守卫」（逃生口不可能被悄悄加回）。
- 拒绝归因由**单一权威来源**（结构化 outcome）提供 ⇒ 执行器不猜、不重算 policy。
- 宿主路径也产出 canonical `PermissionDenied`（ADR-0023 v1.1 错误信封在宿主路径同样成立）。
- ADR-0092 的「无可答复 transport ⇒ fail-closed」从**子引擎路径**的局部事实变成**全局默认**的事实。
- 为 A（生产父策略传播）去掉「默认夹具被带进子引擎」的前置风险。

## Impact

- **改动面**：`src/core/engine.h/.cpp`（构造器 + `set_execution_policy` 收口 + 唯一 opt-in API + 显式 callback 副本）｜`include/agenticdsl/policy/iapproval_handler.h` + `src/common/policy/approval_handler.h/.cpp`（结构化 outcome）｜`src/core/types/tool_result.h`（`DenialReason::denied_by_policy` additive）｜`src/modules/executor/node_executor.h/.cpp`（typed `ToolCallDeniedError`）｜`src/common/tools/tool_coordinator.cpp`、`src/common/policy/mutation_governor.cpp`（调用点适配）｜`tests/`·`examples/`（按迁移清单显式注入）｜`<migration-manifest>.md`（清单）｜`docs/adr/adr-0098-*.md`（**architect 侧**回填，本 change 不写）。
- **发布面 / 兼容风险**：D2 的接口变更落在**内部接口**（`IApprovalHandler` 不在 `PDK_CONTRACT_DEPS` / `PDK_EXTRA_PUBLIC_HEADERS` / `PDK_HEADER_DEPS` 三清单 ⇒ 17 头清单不变），但 `include/agenticdsl/pdk/cross_cutting/icross_cutting_pattern.h:17,38` **公开持有** `IApprovalHandler*` ⇒ `AGENTICDSL_INSTALL_SDK=ON` 会安装该头 ⇒ 该路径下为**源码破坏性变更**；仓内 `bool ... override` 桩与 `tool_coordinator.cpp:759` / `mutation_governor.cpp:164` / `node_executor.cpp:981` 调用点须逐条适配。
- **行为变更**：宿主路径拒绝由裸 `std::runtime_error` 改为 typed `ToolCallDeniedError` ⇒ 既有捕获 `std::runtime_error` 的代码路径须复核（子引擎路径已是 typed ⇒ 不受影响）；**`is_retryable` 翻转是预期迁移**（`nullopt` ⇒ 可重试 → `PermissionDenied` ⇒ 不可重试）⇒ 依赖「可重试」的既有断言逐条登记。
- **风险**：① **误伤** —— 收紧后 ReadOnly/写工具的放行面与错误码都可能变 ⇒ AC-B1 正反例；② **迁移噪音** —— 必须区分「ToolCoordinator 显式注入点」与「直接构造 `DSLEngine` 的受影响用例」，否则清单被噪音淹没；③ **不可 bisect** —— 一次性切默认会产生中间红态 ⇒ 四段分期；④ **静默改断言** —— 迁移期最容易滑向「改断言让它绿」⇒ 禁止清单 + 清单登记日期；⑤ **真 LLM 面** —— CI 主动跳过 ≠ 通过 ⇒ AC-B9 逐条登记；⑥ **与 A 的顺序** —— B 先于 A。
- **估时**：①加 API 0.5 天；②迁移 = 清单条目数 × 每条处置（实测待估，先出清单再估）；③切默认 + D2 改造面 1–2 天；④全量回归 + examples + 真 LLM 面登记 0.5–1 天 ⇒ **先出清单再定总量**（迁移面未枚举前不拍脑袋）。
- **依赖**：ADR-0092 / ADR-0097（不改其决策语义）；ADR-0098（决策依据，已签批）；**A（`loop-parent-policy-propagation-channel`）依赖本 change 先落地**。

## Acceptance

- [ ] **AC-B1 默认无自动批准（运行时断言；↔ ADR-0098 V1 路径矩阵）**：构造器与 `set_execution_policy(PolicyMode::Agent)` **各跑一遍**路径矩阵，覆盖 ① 普通 ReadOnly 放行且 callback 调用 **0** 次 ② forced ReadOnly **拒绝**且 `invoked == 0` ③ 非 ReadOnly 免批放行 ④ 需审批工具**拒绝**且 `invoked == 0` ⑤ 显式 allow / deny 各一次且 callback 恰好调用 **1** 次 ⑥ Plan / Yolo / `ToolCoordinator` / 子引擎契约四条路径作对照且**行为不变**。
- [ ] **AC-B2 归因与 wire code（两条独立断言 + 消融；↔ ADR-0098 V2）**：① **原因**断言：`no_transport`（未注入 / 空 transport）、`denied_by_approval`（非空 callback 返回 false）、`denied_by_policy`（策略判定拒绝）三值分别可触发；② **wire code** 断言：引擎层 `ExecutionResult.error_code == PermissionDenied`（宿主路径 MUST 抛 typed `ToolCallDeniedError`，MUST NOT 再抛裸 `std::runtime_error`）；`ToolResult.meta.error_code` / harness / 事件侧 MUST 走 `ToolCoordinator` 路径**另立一条**断言（两投影点不混写）；③ **消融**：把原因改回 `denied_by_approval` ⇒ 原因测试必须红；把 typed 信封改回裸异常 ⇒ 全链测试必须红；④ 子引擎 MUST 重跑 ADR-0097 T1–T26 + 父拒绝 / 无策略 / 审计失败用例（子引擎既有真值表不被覆盖）。
- [ ] **AC-B3 唯一显式 opt-in（↔ ADR-0098 V3 / D3）**：唯一显式注入 API = `DSLEngine::set_approval_callback(ApprovalCallback)`；对 `DSLEngine` 公开 API 与构造入口做**基线 diff** ⇒ 不存在**第二个直接 handler** transport 入口（`set_tool_coordinator` 与子引擎契约 `apply_subengine_contract(contract.transport)` 不计入此判定）；组合规则逐条测：注入 allow-all ⇒ 执行成功 / 注入 deny ⇒ `denied_by_approval` / 注入空 callback ⇒ 重置为「无通道」/ `set_execution_policy` 在已有显式 callback 时**保持**该 callback / 重复注入 = 覆盖 / **在途 `run()` 期间注入** ⇒ 失败且状态不改 / 契约绑定引擎上调用宿主 opt-in ⇒ 失败且状态不改。
- [ ] **AC-B4 无新增逃生口（静态守卫；↔ ADR-0098 V4 / D4）**：扫描面 MUST 为**白名单**（`src/`、`pdk/`、`include/`、`scripts/`、`tools/` 中的源码 / env / 配置解析面）且 MUST **排除**文档与守卫脚本自身（避免「守卫 grep 命中自己」的**自匹配死判据**）；`make_test_auto_callback` 非测试面**调用点计数 = 0**（定义处 `src/common/policy/approval_callbacks.*` 不计调用）、`src/core/engine.cpp` 命中 = 0；`AUTO_APPROVE` 形态命中 = 0；`auto_approve` / `uncensored` 形态新开关命中 = 0（基线 0）。
- [ ] **AC-B5 迁移清单可机判（↔ ADR-0098 V5 / D5）**：change 内 `<migration-manifest>.md` MUST 覆盖四类构造点（`from_markdown` / `from_file` / 默认构造 / vector 构造），每条含「文件 + 稳定符号或测试名 + 处置 + 登记日期 + 运行时证据」（行号仅作生成信息）；清单 MUST 分三类（受影响调用点 / 显式注入点 / 不受影响但须登记）；**D6 点名的 4 处过期文本 / 既有断言**（`src/core/engine.h:199-206`、`src/core/engine.cpp:479-481`、`tests/test_subengine_security_defaults.cpp:80-92`、`:211-214`）MUST 在清单中逐条登记处置；ctest 判据 MUST 比较**排序后的测试名集合** + exit code（禁止用新增测试数掩盖删除旧测试），总数 ≥ **411**、有效 PASS ≥ **397**；`bash tests/test_sync_pdk_contract.sh` 4/4；发布面头清单 MUST 不变。
- [ ] **AC-B6 examples 面（↔ ADR-0098 V6 / D6）**：`examples/` 全部可运行示例改动后**逐个运行 exit 0**（登记「显式注入」是**迁移处置**，**不是**免运行理由）；`examples/pdk_chat_demo` 的 `ToolCoordinator` 路径 PASS 且未被误改。
- [ ] **AC-B7 test-only 豁免可审计（↔ ADR-0098 V4 / V5）**：`make_test_auto_callback(true)` 只允许出现在 `tests/**` 与 `examples/*/tests/**`，非测试面**调用点计数 = 0**（`tests/test_subengine_security_defaults.cpp:211-214` 的「基线 == 2」断言 MUST 换成「调用点 == 0」口径）；每条例外带登记日期；由守卫脚本 / ctest 用例判定。
- [ ] **AC-B8 回滚边界与回滚演练（↔ ADR-0098 V7 / D5）**：不存在任何配置 / 开关 / 环境变量能重新开启全局自动批准；回滚 MUST 只能退到**同等或更严格**（允许「保持空默认 callback 不变，仅回滚 D2 的接口 / 信封实现」或「禁用 opt-in」）；MUST **实际执行一次**允许的回滚并重跑默认负向测试 ⇒ 证明回滚制品**没有**恢复隐式自动批准；**第 ② 段不是合法部署回滚点**（它恢复了隐式自动批准）；**无演练 ⇒ 不得声称已具备回滚路径**。
- [ ] **AC-B9 真 LLM / 集成面登记（↔ ADR-0098 V6）**：`[must_realllm]` 用例逐个枚举登记（`passed` / `environment_blocked` / `not_run` + 命令 + 证据；**登记 ≠ 通过**），不因收紧而静默删除或跳过；本地可跑清单写入验收报告。

---

## P0 收敛记录（与 improvement 草稿的差异）

> **依据**：ADR-0098 头「AC 映射」行 ——「提案文本仍为立项时口径 —— 与本文 D/V 冲突时**以本文 D/V 与 V1–V7 为准**，上游 AC 文本收敛在 change 的 P0」。本节记录 P0 收敛的**逐条差异**，供 reviewer 与 verifier 对照。improvement 原稿（`.rddf/improvements/dslengine-default-auto-approve-tighten.md`）**未被修改**（planner single-writer 面）。

| # | improvement 草稿口径 | 本 change 收敛口径（= ADR-0098） | 依据 |
|---|---|---|---|
| 1 | AC-B2 归因写「`no_transport`（**或 ADR 选定的归因**）」—— 归因口径未定 | 归因写死为结构化 outcome 四值单点映射；**原因断言与 wire code 断言拆成两条**，并加两项消融 | D2 / V2 |
| 2 | AC-B4 用 `grep -rn "AUTO_APPROVE" .` == 0（全仓口径） | 改为**白名单扫描面 + 排除文档与守卫脚本自身**；判据改「非测试面**调用点计数** = 0（定义处不计）」 | D4 / V4（实测：全仓口径当前命中 6，全部为散文 ⇒ 不可满足） |
| 3 | AC-B8 只写「回滚只能退到更严格」 | 升为**动作型**判据：MUST 实际执行一次允许的回滚 + 重跑默认负向测试；并明确**第 ② 段不是合法部署回滚点** | D5 / V7 |
| 4 | 四段迁移只有散文描述（`## What Changes` 第 2 条） | 四段分期**落成 tasks.md 分期勾选项**；D6 点名的 4 处过期文本 / 既有断言进迁移清单 | D5 / D6 / V5 |
| 5 | In Scope 含「**先立 ADR**（architect）」；D2 的接口改造面未列 | ADR-0098 已签批（2026-12-25）⇒ 删除该步；**新增 D2 改造面**（结构化 outcome + typed 信封 + `DenialReason` additive + 适配器 + 子引擎三格不变）及其连带影响面（`icross_cutting_pattern.h` 公开持有 `IApprovalHandler*` ⇒ 条件安装 SDK 头下源码破坏性变更；`is_retryable` 翻转） | D2 / D6 / 后果章 |

### 载体缺陷与 delta 产出方式（登记给 planner）

- **缺陷 1**：improvement 第 9 行 `**语义要求**` 是 10 个 `|` 分段的散文，违反 D3 载体契约（每条恰好 5 段、多条以 `;;` 分隔）⇒ 官方生成器 fail-loud（实测 `第 1 条（第 9 行）实际 10 段，期望 5 段`）。
- **缺陷 2**：improvement 第 8 行 `**delta**: modified execution-policy（默认审批面：…）` 的**尾注被并入 capability 名** ⇒ 官方脚本算出的落点目录名为 `execution-policy（默认审批面：…）`（实测）。
- **处置**：本 change 的 delta 由 builder **在 change 内直产**（`specs/execution-policy/spec.md`），并以官方**同一套守卫**校验（形态守卫 `describe_degradation` = 0 退化；4 条 MODIFIED requirement 的场景守恒 2/2、3/3、2/2、2/2）；improvement 文件**未改**。载体缺陷已通过 `rddf feedback` 登记给 planner（kind=noted，不阻断本 change）。
- **P0 脚本执行偏差（留痕）**：官方 `phase0_approval.sh` 的 delta 生成步因上述缺陷 1 fail-loud（rc=1，脚本自行清理临时文件、未留半成品）；其后的 proposal / builder-handoff / iteration 三步以**相同代码路径**执行完毕。
