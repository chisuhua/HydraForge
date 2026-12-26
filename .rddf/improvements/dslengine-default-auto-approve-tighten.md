---
last_feedback_id: feedback-20261225-001
last_feedback_at: '2026-12-25T14:00:10+00:00'
feedback_status: noted
---

# dslengine-default-auto-approve-tighten

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: ADR-0097 V4 范围外残余：全局 DSLEngine 默认 auto-approve 收紧（须先立 ADR + 迁移清单）
**Baseline items**: （无）
**架构依据**: [ADR-0092](../../docs/adr/adr-0092-external-tool-security-defaults.md)（无可答复 transport ⇒ fail-closed；D6 审批判据只由策略 + 注册元数据 + transport 决定）、[ADR-0097](../../docs/adr/adr-0097-subengine-capability-approval-audit.md)（D3 默认安全、旧测试夹具不得被非测试路径继承；V4 括注：全局 `DSLEngine` 默认 auto-approve 仍在 `engine.cpp:113,471-476`，**本 ADR 范围外** ⇒ 本提案承接）、[ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md)（run 级作用域与显式注入原则）
**delta**: modified execution-policy（默认审批面：全局默认由「自动批准」改为「默认无审批通道 ⇒ fail-closed」+ 唯一代码层显式 opt-in）
**语义要求**: 默认审批面 MUST fail-closed | 未显式注入审批通道时，需审批调用（`requires_approval_in_agent=true` / `force_approval_always=true`）MUST 被拒（canonical `meta.error_code` = `PermissionDenied`，`invoked == 0`）；ReadOnly 工具的既有放行面 MUST NOT 被误伤 | 显式 opt-in MUST 唯一且仅限代码层 | 只允许一个代码层 API（如 `set_approval_callback(ApprovalCallback)`）作为审批 opt-in；MUST NOT 出现环境变量 / 配置文件 / CLI flag / 全局豁免名单形式的第二入口 | MUST NOT 引入审批逃生口 | 不得存在 `auto_approve` / `uncensored` 形态的通用开关或豁免机制（ADR-0097 D3/D5）；既有 `PolicyMode::Yolo` 语义不在本提案变更范围，且不得被当作审批 opt-in | 回滚 MUST 只能退到更严格 | 任何回退路径都不得重新打开全局自动批准 | 迁移 MUST 可机判 | 受影响调用点（`文件:行` + 处置）MUST 有可机判清单；全量 `ctest --test-dir build-test -LE must_realllm` 基线（总数 411 / 有效 397）MUST 不减少

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-26：ADR-0098 D1–D6 实施完成 —— 默认 callback 置空 fail-closed + 唯一 opt-in `set_approval_callback` + 结构化 `ApprovalOutcome` / typed `PermissionDenied` 信封；AC-B1..B9 验收 PASS；实现 `1bf6fcd5` + `b5640ded`，治理回填 `b667342e`；归档 `openspec/changes/archive/2026-12-26-dslengine-default-auto-approve-tighten/`；verdict cache `.rddf/state/verifier/.ac-verdict-dslengine-default-auto-approve-tighten.json`；全量 ctest -LE must_realllm 398/398 PASS；sync-pdk contract 4/4）

## metis 结论（2026-12-25 · 立项 gap 分析，预算 1 轮；本轮同时覆盖 `loop-parent-policy-propagation-channel`）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 真目标不是「把 `make_test_auto_callback(true)` 改成 `false`」这一行改动，而是**建立「默认无审批通道 + 唯一显式 opt-in API」的契约**，并产出一份**可机判的迁移清单**（含 `tests/`·`examples/`·真 LLM 面） | 写入 Why 与 AC-B3/AC-B5；AC-B1 要求运行时断言而非 grep |
| 实测面 | `src/core/engine.cpp:113`（构造器）与 `:471-476`（`set_execution_policy`）都把测试夹具装成全局默认；`set_execution_policy` **全仓零调用者** ⇒ 收紧它迁移成本≈0（但必须测）；`examples/pdk_chat_demo` 走自建 `ToolCoordinator` + `make_demo_approval_gate`（`main.cpp:1022-1092`）⇒ **不在受影响面**，但须在清单登记 | 清单分三类登记：受影响调用点 / 显式注入点（ToolCoordinator） / 不受影响但须登记 |
| 最大歧义 P0 | 「收紧」三解：(1) 默认 `ApprovalHandler` 回调置空；(2) 默认 policy 换 `FailClosedReadonlyPolicy`；(3) 默认不建 `approval_handler_`（走 fallback）；归因（`no_transport` vs `denied_by_approval`）；opt-in 形式（新 API / env / 构造参数）；「非测试路径」定义 | **默认裁决**：选 (1) 最小形态（回调置空，默认 policy 仍 `PolicyFactory::create(Agent)`）—— 与 ADR-0092「无可答复 transport ⇒ fail-closed」逐字对齐，且不额外改策略语义（(2) 会连 ReadOnly/写工具行为一起变 ⇒ 须单独 ADR 决策 + 扩大迁移面）；(1) 与 (3) 的行为差异（工具放行面 + 归因）MUST 在 ADR 内**二选一**并写测试，不得顺手选 |
| 归因陷阱 | 保留非空 handler + 空 callback ⇒ 走 `node_executor.cpp:918-943` 分支 ⇒ 归因落到 `denied_by_approval`，而真相是「无审批通道」应归 `no_transport`（`node_executor.cpp:981-986` 的 fallback 才归 `no_transport`） | 列为 ADR 必裁项（归因口径），并由 AC-B2 在两条路径（构造器 / `set_execution_policy(Agent)`）各测一次 |
| opt-in 形式 | 「显式 opt-in」可以是新 API / env / 构造参数 / 配置 | **默认裁决**：仅代码层显式 API（`DSLEngine` 现无 callback setter，`engine.h:197` 只暴露 `set_execution_policy(PolicyMode)`）；**禁 env / 配置文件 / CLI flag**（CI 静默开启 = 逃生口）；`PolicyMode::Yolo` 不是 opt-in（仍有 `force_approval_always` floor，`yolo_mode_policy.cpp:9-20`） |
| 边界/误伤面 | 置空 callback vs 不建 handler ⇒ **放行面与错误码都不同**；`examples/agent_basic`、`agent_loop`、`agent_simple`、`meta_loop` 是否触发需审批工具须**逐条实测**（不能凭注释判定）；真 LLM 用例 CI 主动跳过 ≠ 通过 | AC-B1 的 ReadOnly 正向对照（未误伤）+ AC-B6 examples 逐个 exit 0 + AC-B9 真 LLM 面逐条登记 |
| 迁移可行性 | 一次性切默认会产生不可 bisect 的中间红态 | **四段分期**：① 先加 opt-in API（行为不变）→ ② 迁移调用点显式注入 → ③ 切默认 → ④ 全量回归；每段独立 commit 且全绿（写入 What Changes 的实施分期） |
| AI slop 风险 | `bool auto_approve` / `set_auto_approve(bool)` / `--allow-auto-approve` / env 变量「保持既有测试绿」；全局豁免名单；静默改既有断言或删失败测试；只把 `true` 换 `false` 而不建 opt-in API（后人必加回开关）；只改构造器不改 `set_execution_policy`（或反之）；改 `ApprovalHandler` 全局默认而非在 `DSLEngine` 构造点收口；用 bus 事件替代 callback | 全部进「不做」禁止清单；AC-B4 用 grep 静态守卫（`uncensored|auto_approve` 命中 ≤ 基线 0；`AUTO_APPROVE` 环境变量 0；`engine.cpp` 的 `make_test_auto_callback` 0 命中）+ AC-B8 回滚边界 |
| 优先级 | 现状 = **生产默认路径自动批准**，与 ADR-0092/0097 D3 直接冲突的活口子 ⇒ 建议从 🟠 P2 上调 | **采纳**：优先级定为 **🟠 P1**（本仓 P1 的主用词形；metis 建议的 `🔴 P1` 非本仓既有词形） |
| 缺失的验收标准 | 原草案只有「收紧默认」这类软判据 | 补 9 条机判 AC（见下），含运行时负向（B1/B2）、唯一 opt-in（B3）、静态守卫（B4）、迁移清单 + 基线（B5）、examples/真 LLM 面（B6/B9）、豁免可审计（B7）、回滚边界（B8） |

## Why

- **活口子的实测位置**：`src/core/engine.cpp:110-114`（构造器）与 `src/core/engine.cpp:471-477`（`set_execution_policy`）都把**测试夹具** `make_test_auto_callback(true)` 装成全局默认审批回调 ⇒ 非测试路径下，`PolicyMode::Agent` 中 `requires_approval_in_agent=true` / `force_approval_always=true` 的工具调用**被自动放行**。
- **与既有 ADR 直接冲突**：ADR-0092「无策略 / 无注册元数据 / 无可答复 transport ⇒ fail-closed」；ADR-0097 D3「旧测试夹具的 `make_test_auto_callback(true)` 不得被非测试路径继承」。ADR-0097 的 V4 判据原文自带限定「**限已注入契约的子引擎路径**」，其括注也把全局默认登记为「**本 ADR 范围外**」⇒ 这条是**已登记的残余**，不是新发现。
- **规模是实测的**：`make_test_auto_callback` 全仓 49 处 —— `src/core` 1 处（引擎自身，2 个调用点）、`src/common/policy` 2 处（定义）、`tests/` 11 处、`examples/pdk_chat_demo/tests/` 5 处；测试/示例中 `DSLEngine::from_markdown` 直接构造 **105** 处 ⇒ 受影响面真实但有界（真正受影响的只是「不注入 ToolCoordinator、直接构造引擎且触发需审批工具」的用例）。
- **为什么现在做**：这是 ADR-0097/ADR-0092 两份已签批 ADR 共同留下的最后一个「生产默认不安全」的缺口；且 `loop-parent-policy-propagation-channel`（A）一旦开始传播父侧审批结论，**默认夹具若不先收紧就会被带进子引擎**（见 A 的 metis 结论）⇒ B 是 A 的前置。

## What Changes

**In Scope**：

1. **先立 ADR（architect）**，必须裁定：(i) 收紧形态三选一（默认空 callback / `FailClosedReadonlyPolicy` / 不建 handler 走 fallback）+ 拒绝归因口径（`no_transport` vs `denied_by_approval`）；(ii) 唯一显式 opt-in API 的形状（代码层，禁 env/禁 bool 开关）；(iii) `PolicyMode::Yolo` 的处置（不删、不视为 opt-in）；(iv) `make_test_auto_callback` 的去留与 test-only 豁免登记规则；(v) 迁移分期与回滚边界（只退更严）。
2. **实现（builder，四段分期，每段独立 commit 且全绿）**：
   - ① 加唯一 opt-in API（**行为不变**）；
   - ② 迁移受影响调用点为显式注入（出可机判迁移清单）；
   - ③ 切默认（回调置空 / 或 ADR 选定的形态）；
   - ④ 全量回归 + examples + 真 LLM 面登记。
3. **测试**：默认负向（需审批拒 / ReadOnly 未误伤）+ opt-in 正向 + 静态守卫 + 迁移清单完整性。

**不做（禁止清单）**：

- ❌ 新增 `bool auto_approve` / `set_auto_approve(bool)` / `--allow-auto-approve` / `HFS_AUTO_APPROVE` 等任何**逃生口**（ADR-0097 D3/D5）。
- ❌ 全局豁免名单（按工具名 / 文件路径 / test target 放行）；豁免只允许「测试代码显式注入 callback」，且仅 `tests/**`·`examples/*/tests/**` 可见 + 登记日期。
- ❌ 静默改既有断言 / 删除失败测试（AGENTS.md ANTI-PATTERNS）。
- ❌ 只把 `true` 换 `false` 而**不交付**唯一 opt-in API（否则后人必加回开关）。
- ❌ 只改构造器不改 `set_execution_policy`（或反之）—— 两条路径都改且都测。
- ❌ 改 `ApprovalHandler` 的全局默认构造语义（影响面不可控）—— 收口在 `DSLEngine` 构造点。
- ❌ 用 bus 事件替代 callback 做审批；不改 `ToolCoordinator` 语义；不改 `FailClosedReadonlyPolicy`；不删 `PolicyMode::Yolo`；不新增 env/flag。

## Acceptance Criteria

- [ ] **AC-B1 默认无自动批准（运行时断言）**：新建 `DSLEngine` 且未显式注入审批回调时，`requires_approval_in_agent=true` 或 `force_approval_always=true` 的工具调用被拒：`ok=false`、canonical `meta.error_code` = `PermissionDenied`、`invoked == 0`；**正反例各一**（ReadOnly 工具仍放行 ⇒ 未误伤）。
- [ ] **AC-B2 归因与两条默认路径**：未注入 ⇒ `DenialReason::no_transport`（或 ADR 选定的归因）+ `meta.error_code == PermissionDenied`；`set_execution_policy(PolicyMode::Agent)` 之后同样成立 —— **两条路径都测**（`set_execution_policy` 现零调用者，不得"改了没人验证"）。
- [ ] **AC-B3 唯一显式 opt-in**：存在**唯一**显式注入 API；用例：注入 allow-all callback ⇒ 工具执行成功；注入 deny callback ⇒ 拒绝且 reason=`denied_by_approval`；未注入 ⇒ 拒绝（AC-B1）。
- [ ] **AC-B4 无新增逃生口（静态守卫）**：`grep -rn "uncensored\|auto_approve" src/ pdk/ include/` 命中数 ≤ 基线（基线 0）；`grep -rn "make_test_auto_callback" src/ pdk/ include/` 只余定义处（`src/common/policy/approval_callbacks.*`），`src/core/engine.cpp` **0 命中**；`grep -rn "AUTO_APPROVE" .` == 0（无新增环境变量）。
- [ ] **AC-B5 迁移清单可机判**：change 内 `<migration-manifest>.md` 含每条受影响调用点（`文件:行` + 处置 = 显式注入 callback / 改用拒绝夹具 / 测试面豁免 + 登记日期）；完整性判据 = 全量 `ctest --test-dir build-test -LE must_realllm` 总数 ≥ **411**、有效 PASS ≥ **397**（基线不减少），`bash tests/test_sync_pdk_contract.sh` 4/4；新增测试数写入验收报告。
- [ ] **AC-B6 examples 面**：`examples/` 全部可运行示例改动后逐个运行 exit 0（或在迁移清单登记显式注入）；`examples/pdk_chat_demo` 的 ToolCoordinator 路径 PASS 且未被误改。
- [ ] **AC-B7 test-only 豁免可审计**：若保留 `tests/` 豁免，`make_test_auto_callback(true)` 只允许出现在 `tests/**` 与 `examples/*/tests/**`，非测试面命中 0；每条例外带登记日期；由守卫脚本/ctest 用例判定。
- [ ] **AC-B8 回滚边界**：不存在任何配置/开关能重新开启全局自动批准；回滚只能退到更严格（反向 grep 守卫）。
- [ ] **AC-B9 真 LLM / 集成面登记**：`[must_realllm]` 用例逐个枚举登记（CI 主动跳过 ≠ 通过），不因收紧而静默删除或跳过；本地可跑清单写入验收报告。

## Capabilities

- 从「全局默认自动批准（非测试路径也会放行需审批调用）」变成「默认无审批通道 ⇒ fail-closed + 唯一显式 opt-in」。
- 从「哪些用例依赖默认自动批准靠人记」变成「可机判的迁移清单 + 静态守卫」（逃生口不可能被悄悄加回）。
- ADR-0092 的「无可答复 transport ⇒ fail-closed」从**子引擎路径**的局部事实变成**全局默认**的事实。
- 为 A（生产父策略传播）去掉「默认夹具被带进子引擎」的前置风险。

## Impact

- **改动面**：`docs/adr/adr-0098-*.md`（新 ADR，architect）｜`src/core/engine.h/.cpp`（构造器 + `set_execution_policy` 收口 + 唯一 opt-in API）｜`tests/`·`examples/`（按迁移清单显式注入）｜`<migration-manifest>.md`（清单）｜`src/common/policy/approval_callbacks.*`（是否 test-only 化由 ADR 裁）
- **风险**：① **误伤** —— 收紧后 ReadOnly/写工具的放行面与错误码都可能变（(1) 与 (3) 的差异）⇒ ADR 二选一 + AC-B1 正反例；② **迁移噪音** —— 必须区分「ToolCoordinator 显式注入点」与「直接构造 `DSLEngine` 的受影响用例」，否则清单被噪音淹没；③ **不可 bisect** —— 一次性切默认会产生中间红态 ⇒ 四段分期；④ **静默改断言** —— 迁移期最容易滑向"改断言让它绿" ⇒ 禁止清单 + 清单登记日期；⑤ **真 LLM 面** —— CI 主动跳过 ≠ 通过 ⇒ AC-B9 逐条登记；⑥ **与 A 的顺序** —— B 先于 A。
- **估时**：ADR（双审）1–2 天；①加 API 0.5 天；②迁移 = 清单条目数 × 每条处置（实测待估，先出清单再估）；③切默认 0.5 天；④全量回归 + examples 0.5–1 天 ⇒ **先出清单再定总量**（迁移面未枚举前不拍脑袋）。
- **依赖**：ADR-0092 / ADR-0097（不改其决策语义）；**A（`loop-parent-policy-propagation-channel`）依赖本提案先落地**（否则默认夹具会被传播进子引擎）。

## Feedback

### feedback-20261225-001

- **source**: rdd-builder
- **kind**: noted
- **created_at**: 2026-12-25T14:00:10+00:00
- **resolution**: open

#### Body

载体缺陷登记（不阻断本 change）：improvement 第 9 行 **语义要求** 为 10 个 | 分段的散文，违反 D3 载体契约（每条恰好 5 段、多条以 ;; 分隔）⇒ 官方生成器 fail-loud（实测「第 1 条（第 9 行）实际 10 段，期望 5 段」）；第 8 行 **delta**: modified execution-policy（默认审批面：…）的尾注被并入 capability 名 ⇒ 官方脚本算出的落点目录名被污染。处置：本 change 的 delta 由 builder 在 change 内直产（specs/execution-policy/spec.md），已过官方形态守卫 + 场景守恒；improvement 的决策内容未被改动。请求 planner 后续把载体拆成 ;; 分隔的 5 段需求、**delta** 值收敛为纯 capability 名。
