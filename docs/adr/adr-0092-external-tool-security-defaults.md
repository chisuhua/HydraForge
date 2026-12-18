# ADR-0092：外部工具的审批判据归属

## 状态

**✅ Approved**（作者 2026-12-07 签批；三个裁决点见 §附.1）

> **签批依据**：D1/D2/D3 的决策内容经 oracle（`ses_db0990ef8ffeIux0OWd9qyESxD`，REJECT → 9 条
> 全部采纳）与 critic（`ses_db08cbfabffefrSYsBYi5lvIdB`，REJECT → 4 BLOCKER 全部处置）两轮审查。
> 审稿留痕见 `.rddf/reviews/adr-0092-{oracle,critic}-review.md`。
> **v4 增补（D6，2026-12-08）** 另经 oracle（REJECT → 4 处实质缺陷全部修正）+ critic 两轮，
> 留痕见 `.rddf/reviews/adr-0092-v4-review.md`。
>
> ⚠️ **"已批准" ≠ "已落地"**：§Verification 组 A 当前成立（守卫已落，见 A1–A6）。
> 组 B 是原 4.3 / 4.4 的验收面：**B1/B2/B3/B4/B5/B7 已于 2026-12-08 成立**（见各条）；
> **B6 部分/未核**（属 4.3 文档面，见该条）。这个区分是**有意**的 —— 不要把"B6 未核"
> 读成"ADR 不可签"或"组 A 可以松"。

---

## 元数据

| 项 | 值 |
|---|---|
| Status | **✅ Approved**（D1/D2/D3 由**作者 2026-12-07** 签批；**D6 由作者 2026-12-08** 增补签批。两个时点分别记录，见 §附.3） |
| Date | 2026-12-07（**D6 增量：2026-12-08**） |
| Author | HydraForge（草案由 build/general 会话产出，签批人 = 作者） |
| Parent | 取代 6 处既有表述 + 1 处登记（不复用 Deny 编码），清单见 §D3 |
| 关联 change | `backlog: coding-agent-session-ux-trust`（4.3，**已归档**）+ `backlog: coding-agent-mcp-client`（4.4，**已归档**）—— 组 B 的落地 change：`2026-12-08-adr-0092-group-b-implementation`（**B1/B2/B3/B4/B5/B7**）+ `2026-12-08-fix-node-executor-caller-layer`（**B2 的 coordinator 分支守卫**）+ `2026-12-08-adr-0092-b6-verification`（**B6**）。⚠️ **B6 已于 2026-12-08 核对完毕**（见 §Verification 组 B 的 B6 行）；**§D2 的解除条件已于 2026-12-18 满足**（见 §D2 现状订正） |
| 影响 baseline | #60 #61 #64（4.3）/ #42 项目级那段（4.4） |

---

## 背景与问题

**一句话**：本仓有三条把工具调用送到执行层的路径，其中**两条拿不到注册表元数据**，
而"要不要人工批准"的判据**只存在于元数据里**。同一件 MCP 工具因此在不同路径上结论不同，
且失效是**静默**的。

| # | 路径 | 传给策略的元数据 | 能否看到 MCP 的审批意图 |
|---|---|---|---|
| 1 | `CoordinatorBackend`（harness） | 批次快照 `meta_by_name` | ✅ 能 |
| 2 | `execute_tool_calls` 无 backend（只给 gate） | 批次快照 | ✅ 能 |
| 3 | 裸 `ToolCoordinator`（command / DSL） | **现场构造** | ❌ **丢失** |
| — | 无 coordinator（直调 `registry.call_tool`） | 无 | ❌ **连判定都不发生** |

路径 3 的两处落点：`examples/pdk_chat_demo/commands/fork_command.cpp:31-37`（clone/branch 同型）、
`src/modules/executor/node_executor.cpp:528-530`（只填 `name` + `category = Execute`）；
`—` 的落点：同文件 `:564-568`。

**可推演的后果**（不是假设）：
- 路径 3 上策略看到 `force_approval_always = false` + `category = Execute` ⇒
  `YoloModePolicy::can_skip` 返回 true（`yolo_mode_policy.cpp:19`）⇒ **连回调都不进**。
- Agent 档下这条路径"看起来会问"，但那是 `requires_approval_in_agent` 默认 `true` **恰好兜住**
  —— 换一个默认值就塌，是巧合不是保证。
- **无告警**：元数据在节点里被合成，没人会发现 `mcp__*` 的强制位被丢掉。

**这条缺口仓库另一处已登记**：`docs/adr/adr-0073-tool-json-schema-contract.md:167`
「其他宿主未注入时直调 `call_tool` ⇒ 同时缺审批门 / 校验 / 审计」。

---

## 决策

### D1 审批判据归 `IExecutionPolicy`；**拿不到注册元数据的路径必须 fail-closed**

**决策**（长期，不随实现形态变）：

1. 一次工具调用**是否需要人工批准**，只由 `IExecutionPolicy::requires_approval` 决定；
   它的输入 MUST 是**注册表里的那份元数据**，不得是调用点现造的。
2. 任何把工具调用送到执行层的路径，**MUST** 把注册元数据交给策略；**拿不到就拒绝执行**
   并给出可读原因。**不设"另行判断哪些工具需审批"的替代分支** —— 那个判断本身就需要元数据。
3. 策略实现 MUST NOT 读 `exposure` 来决定审批（见 D2）。
4. `exposure` MUST NOT 被任何消费方用作审批开关（见 D2）。

**为什么这是决策而不是"现状描述"**：现状是路径 1/2 满足、3 与"无 coordinator"**违反**。
写成"必须"4.3 的验收才有对象。

**三档矩阵（按代码重算）**

| 来源 | plan | agent | yolo |
|---|---|---|---|
| 本仓内置工具 | **拒绝**（`should_execute` 恒 `false` ⇒ `ApprovalHandler` 第一步即 `return false`，**不询问**；依据 `plan_mode_policy.h:36-39`、`approval_handler.cpp:41-44`、ADR-0031:574） | 按 `requires_approval_in_agent`；`can_skip` 让 `ReadOnly` 免批 | 除 `force_approval_always` 全放行 |
| **外部工具（MCP）** | 同左（拒绝） | **问** | **问** |

⚠️ 三处必须与表一起读：

- **plan 是拒绝不是询问**：Plan 模式 `should_execute` 恒 false，连审批 UI 都不会弹。
  若作者本意是"在计划确认环节问"，需**另写**这句话 —— 否则 4.3 会去实现永不触发的 UI。
- **yolo 的"问"是元数据组合的结果，不是某个字段的语义**：`mcp_registry.cpp:91` 现为
  `ApprovalPolicy{true, true, false, true}` —— `requires_approval_in_yolo = false`；
  之所以仍问，只因为 `YoloModePolicy::requires_approval` **根本不读该字段**（只读 `force`）。
  ⇒ D1 的保证是**实现耦合**的；第三方按 ADR-0004 §7 契约读字段实现策略，会在 yolo 放行 MCP。
- **来源判据 = `meta.domain` 前缀 `mcp:`（作者 2026-12-07 裁决）**。`force_approval_always`
  **回归「危险度」单一语义**，MUST NOT 承载"来源不可信"。
  该位在 ADR-0004 里已被用两次（危险度底线 `:813-814` / `Deny` 映射 `:824-825` 注「所有模式拒绝」），
  本 ADR **不再叠第三层** —— 否则「硬拒绝」与「外部来源」在元数据上不可区分。
  当前 `mcp_registry.cpp:82` 已写 `meta.domain = "mcp:" + config.name`；
  守卫 = `test_mcp_tool_registry.cpp` 的 `ADR-0092 A5/A6` 用例（**本 ADR 配套新增**）。
- **approval 编码保持 `{true, true, false, true}`**（`mcp_registry.cpp:91` 现状）。
  ⚠️ 关键：**不得**为了"表达来源"把它改成 `{true,true,true,true}` —— 那是
  ADR-0004 §7 `ToolPermission::Deny` 的映射（`adr-0004-toolregistry-security.md:825`，✅ Approved）
  ⇒ 两种语义会撞在同一编码上。作者裁决改用 domain 后，这条冲突**自然消解**。

### D2 `exposure` MUST NOT 承担审批语义；允许集合是**有解除条件的过渡约束**

**决策**（长期）：`exposure` 只回答"模型看不看得见"，不回答"执行前问不问人"。
需审批的工具，其 fail-closed 必须来自"策略说需要审批 + 回调对需审批工具缺省拒绝"，
**不得**来自"把 exposure 设成 `model_only` 从而落进某个 `if` 分支"。

**过渡约束**（有解除条件）：解耦完成前，MCP server 级 `exposure` 允许集合维持
**`model_only` / `hidden`**；当前由 `mcp_types.cpp:11-29`（加载期可读拒绝）+
`mcp_registry.cpp:95-105`（运行期兜底）双重强制。

**`hidden` 留在允许集合（本 ADR 的裁决，2026-12-07）** —— 理由是它是**可见性**轴上有意义的取值，
不是安全取值：
- **保留理由**：`hidden` 唯一的合法用途是「不让模型看见」（不进声明集、不可枚举）。
  删掉它就等于宣称"外部工具必须对模型可见"，那与 `model_only` 的语义重叠、且丢掉一个真实需求。
- **代价必须接受**：它在执行面上**不提供任何审批属性** —— 见 §后果 3 与配套守卫
  （`tests/test_hidden_exposure_boundary.cpp` 的 A2/A4：两条路径上都**会被执行**）。
- ⇒ **读法**：`hidden` = "模型看不见"；**不等于**"更安全"。允许集合里的两个值都**不**携带审批语义。

**解除条件**（两条**都**满足后可放开 `direct`/`deferred`，**不需改本 ADR**，只改实现与 spec delta）：
1. **策略实现不读 `exposure`** —— 当前 `ExposureAwarePolicy`（`coordinator_backend.cpp:43-73`）
   既读 `exposure` **又是** `IExecutionPolicy` 的实现 ⇒ 按 D1.1 字面"只由 `IExecutionPolicy`
   决定"今天即可称"满足"，这是**误判**。判据必须是"策略代码里不出现对 `exposure` 的审批性判断"。
2. `host_callback_` 对 `requires_approval` 为真的工具**缺省拒绝**（当前缺省 `return true`）。

> **现状订正（2026-12-18）**：两条解除条件**均已满足** —— `ExposureAwarePolicy` 已删除，
> `CoordinatorBackend` 直接把内层策略交给 `ToolCoordinator`（策略不再读 `exposure`）；
> 审批回调统一为 `host_callback` → `gate` → 缺省拒绝。守卫：`tests/test_coordinator_backend.cpp`
> （exposure 非审批开关 + 无回调缺省拒绝）与 `tests/test_hidden_exposure_boundary.cpp`。
> ⚠️ 本批**未**放开 MCP 的 `direct`/`deferred` 允许集合（那是独立决定）；D6 无策略路径
> 的 row 3（`kModelOnly ⇒ 拒绝`）仍按本 ADR 既批表执行。

⚠️ **归因订正**：`exposure` 的来源是**用户配置文件** `~/.hydraforge/mcp.json`
（`mcp_config.cpp:140-155`，缺省 `model_only`），**不是**"MCP server 声明"。
被限制的是**配置作者（用户本人）**的能力 —— 这直接影响 4.4（项目级配置的信任边界谈的是
"谁能写这份配置"，与"不可信 server"不是同一个威胁模型）。

### D3 生效路径限定 + 取代清单（6 取代 + 1 登记）

**限定**：「审批门生效」这条结论**只在路径 1 成立**；路径 2 由 `approval_gate` 单独承担；
路径 3 与"无 coordinator"**不成立**。判据 = `test_mcp_tool_registry.cpp:331` 的
`MCP governance boundary` 两 SECTION（**引用，不重写**）。

> **现状订正（2026-12-08，本修订）**：路径 1 的装配已在 4.3 落地
> （`main.cpp` 的 `gate` + `host_callback` 均**非空**，走 `console_approval.h` 的
> `make_demo_approval_gate` / `make_demo_host_callback`）；路径 3 的缺口**未变**
> （命令侧仍现造元数据、`node_executor` 仍现造元数据）。⇒ 本表「路径 3 不成立」的结论**保持有效**。
>
> **现状订正（2026-12-08，晚于上一条 —— 上一条的两处「仍现造元数据」已过期）**：
> `7868cf99`（B1/B2/B7）已把**两侧**的元数据来源都改成**真查注册表**
> （命令侧 `lookup_tool_metadata()`；`node_executor` `list_metadata()`）⇒
> **元数据丢失**这条缺口**已闭合**。**本批（2026-12-08）另修**一个**独立既有缺陷**
> （⚠️ **不是** `7868cf99` 修的 —— `git show 7868cf99:src/modules/executor/node_executor.cpp
> | grep -c caller_layer` = 0）：
> `dispatch_to_tool` 从不设 `caller_layer` ⇒ 走 `ToolCoordinator` 分支时恒
> `ErrorCode::Unknown`（**在审批判定之前**）⇒ 「DSL `tool_call` + 裸 coordinator」这条路径
> 恒不可用（`2026-12-08-fix-node-executor-caller-layer`，生产侧补 `caller_layer = "workflow"`）。
>
> ⇒ **本表「路径 3 不成立」的结论仍然保持有效，但理由已换**：
> 不再是「元数据丢失」，而是**裸 `ToolCoordinator` 没有 exposure 分支**
> （`tool_coordinator.h:75-77` 的构造只收一个 `ApprovalCallback`；
> `coordinator_backend.cpp:106-111` 才有 `exposure != kModelOnly ⇒ host_callback_` 的分支）
> ⇒ `kModelOnly` 的 MCP 工具在路径 3 上**不产生** fail-closed
> （守卫：`test_mcp_tool_registry.cpp` 的 `MCP governance boundary` 用例）。
> 解除条件见 §D2。

| # | 被取代/降级的文本 | 内容 | 处理 |
|---|---|---|---|
| 1 | 归档 `phase4-mcp-client/design.md:168` | 「审批默认档位 … **属实现选择**」 | **升为架构决策** ⇒ 该归类自签批起失效 |
| 2 | 同 `design.md:125`（D5） | 「`exposure` 复用 **1.4 四档**」 | 降级为「允许集合 = `model_only`/`hidden`，解除条件见 D2」 |
| 3 | 同 `tasks.md:57`（**8b**） | 「**审批门真的生效**的凭证 = `exposure == kModelOnly`」 | **本 ADR 的核心否定对象**：D2 明说 exposure 不得承担审批语义 ⇒ 8b 的"凭证"改指"路径 1 的实现细节" |
| 4 | 同 `tasks.md:58`（8c） | 标 **[冲突待裁]**、要求停下交回作者 | **本 ADR 就是那个裁决** ⇒ 标「已由 ADR-0092 裁定」 |
| 5 | 同 `specs/.../spec.md:91-95` | 「MCP 工具 … 与宿主自有工具**同权**受治理（声明集、**审批**、…）」**无路径限定** | **降级**：`同权` 只在路径 1/2 成立；路径 3 是**已知缺口**（ADR-0073:167 已登记） |
| 6 | 同 `spec.md:125-130` | Scenario「工具受审批门约束 / 审批被拒 **MUST NOT** 执行」**无路径限定** | 同上 |
| 7 | `docs/adr/adr-0004-toolregistry-security.md:808-827`（§7） | `Deny → {true,true,true,true}`；`force_approval_always` = 危险度底线 | **登记，不取代、不改其决策**：作者裁决改用 `meta.domain` 后，MCP 的 approval 保持 `{true,true,false,true}` ⇒ **不与 Deny 编码相撞**，故不需要消歧注。仅在 `docs/active-status.md` 记一句「ADR-0092 不复用 Deny 编码」 |

**spec delta 的形态（写死，不留白）**：`openspec/specs/` 下**没有** `phase4-mcp-client` 基线
（`git ls-files openspec/specs | grep -ci mcp` = 0）⇒ 对上述 #5/#6 的降级 MUST 写成
**新 change 的 `## ADDED Requirements`**；**MUST NOT** 用 `## MODIFIED`（基线不存在 ⇒ 归档失败，
该失败模式已在 `.rddf/reviews/2026-12-07-pi-alignment-pending-dispositions.md` 记录过）。

⚠️ **归档正文不动**：取代关系**只在本 ADR 与 `docs/active-status.md` 的状态索引里成立**。
若需归档侧可追溯，另起一个只改注释的 commit。

### D4 审批必须走独立 interaction transport；无交互通道立即 fail-closed

1. **不得裸读进程 stdin**：`examples/pdk_chat_demo/main.cpp:781` 已注入 `StdinInputSource`，
   它 `poll([STDIN_FILENO, pipe_read_fd_])`（`stdin_input_source.cpp:66-86`）。审批若裸读 `cin`，
   用户聊天输入会被当审批答案吃掉、反之亦然。⇒ 审批 MUST 走**独立 transport**。
2. **无交互通道（无法获得答复）时立即 fail-closed**，不等超时 —— 不是看 TTY，
   而是看"该 transport 是否真的能拿到答复"。默认超时 300000ms（`tool_coordinator.h:79`
   传给宿主回调）只是上限；**是否真的阻塞取决于回调实现**（demo 的回调立即 `return true`）。
   ⇒ 判据是"不答复时不得挂起"，不是"5 分钟后才拒"。

⚠️ **顺带登记**：`coordinator_backend.cpp:94-112` 让 `gate_` 与 `host_callback_` 共用一把
**递归锁**且锁跨"等人"持有 ⇒ 一个挂起的 MCP 审批会卡住同会话**内置工具**的审批
（head-of-line blocking）。D4 正是打开这个面的动作。

### D5 回滚路径

| 决策 | 触发条件（何时回滚） | 撤销顺序 | 不可回滚项 |
|---|---|---|---|
| D1 的 fail-closed（要求路径 3 传注册元数据） | 路径 3 上出现**无法获得元数据**的合法场景（例如某宿主在注册表之外动态造工具），导致功能回归且无替代 | ① 先恢复"不传元数据也放行"的旧行为（1 行）；② 保留**告警**；③ 在 4.3 的 change 里重新设计元数据传递 | 已 ship 的 spec 降级文字（#5/#6）**不**随之回滚 —— 它们陈述的是当前事实 |
| D4 前提 2（无交互通道即拒） | 真实使用中 MCP 工具在 CI / `--print` 下完全不可用且用户要求放行 | ① 加显式开关（`--approve-mcp`）默认关；② 保留 fail-closed 默认 | 「审批不得裸读 stdin」不回滚（那是资源冲突，不是策略选择） |
| **D6 的「无策略路径按来源分级」**（本修订新增） | 出现**不可信来源但不带 `mcp:` 前缀**的工具（三条注册面 ③ 自签 `domain`），或 `ReadOnly` 自述被证明不可靠 | ① **收紧为 D1.2 字面「一律拒绝」**（改 1 处判定）；② 保留告警；③ 重新设计来源判据（引入注册来源证明）。⚠️ 收紧会打破直接构造执行器的既有测试（`test_executor.cpp:52` 等）⇒ 需同步注入策略 | **外部来源 / 底线 / `kModelOnly` / 非 ReadOnly 的拒绝侧不回滚** |

### D6 无策略路径（无 coordinator / 无 approval_handler）的判定口径

**背景（本修订新增，2026-12-08）**：D1.2 只规定「拿不到注册元数据 ⇒ 拒绝」，
**没有**规定「拿得到元数据、却没有 `IExecutionPolicy` 实例」时怎么办
（`node_executor.cpp:564-568` 的直调分支即此格；执行器持有 `IToolRegistry&` ⇒ 元数据可查）。
**可达性**：本仓 in-house host 都到不了该分支 —— `DSLEngine` 恒注入 `ApprovalHandler`
（`engine.cpp:110/463`），demo 注入 `ToolCoordinator`（`main.cpp:1037`），
直接用调度器的宿主也走 `scheduler_cfg.approval_handler`（`topo_scheduler.h:42` 默认 `nullptr`
+ `topo_scheduler.cpp:38` 非空才注入 ⇒ **只有显式不传时才落进本分支**）
⇒ D6 实际约束的是**测试 / 直接嵌入执行器的宿主**，不是「线上已全路径受治」的凭证。
完整取证见 `docs/architecture/2026-12-08-adr-0092-group-b-implementation-disposition.md`。

**决策（作者 2026-12-08 裁定）**：无策略路径上，执行前 MUST 按**注册元数据**做闭合判定；
判定依据只用注册表里的字段，MUST NOT 由调用点现造。**按下表自上而下取首个命中，无命中即拒绝**：

| # | 条件（注册元数据） | 结论 |
|---|---|---|
| 1 | `meta.domain` 以 `mcp:` 开头（外部来源，D1 的 A5 判据） | **拒绝** |
| 2 | `meta.approval.force_approval_always == true`（危险度底线，ADR-0004 §7） | **拒绝** |
| 3 | `meta.exposure == kModelOnly`（模型可见但执行前需授权，ADR-0091 §2.5） | **拒绝** |
| 4 | `meta.category == ReadOnly` **且** `!force_approval_always` **且** `domain` 非 `mcp:` **且** `exposure` 非 `kModelOnly` | **放行** |
| 5 | 其余**一律**（含 `WriteFile` / `StateModify` / 未知 category、`kHidden`、以及任何未列出的组合） | **拒绝**（默认兜底） |

⚠️ **不放行 `kHidden`**：`kHidden` 的常规闸口在 `node_executor.cpp:300-309`，但**同文件的
stream 分支（`:267-276`）缺这道闸口** ⇒ 若 D6 把 `kHidden` 归进放行格，stream 路径会新开
一个执行口子。D6 因此明确把它归入 row 5。

**为什么 row 4 与有策略路径不冲突**：`ApprovalHandler::process_request` 的判定顺序是
`should_execute` → `can_skip` → `requires_approval`（`approval_handler.cpp:41-53`），而
`AgentModePolicy::can_skip = (category == ReadOnly && !force_approval_always)`
（`agent_mode_policy.cpp:19-20`）⇒ **在 agent 档（引擎默认档）**上「ReadOnly 且无底线」本来就直接放行。
row 4 与该结论**同宽**（另多两道收紧：非 `mcp:`、非 `kModelOnly`）。

⚠️ **档位限定（必须与上一句一起读）**：
- **agent 档**（`engine.cpp:109` 的默认）：与 `can_skip` 同宽 ✓
- **yolo 档**：`YoloModePolicy` 除 `force` 外全放行 ⇒ row 4 **更严**（yolo 连非 ReadOnly 也放行）
- **plan 档**：`PlanModePolicy::should_execute` **恒 `false`**（`plan_mode_policy.h:20,36`）⇒ 该档下
  ReadOnly 是**拒绝**。无策略路径**没有 mode 输入** ⇒ **不承载** plan 档的 `should_execute` 否决，
  即 D6 在 plan 语义下比有策略路径**宽松** —— 这是本决策的**已知代价**，因为它保护的是
  「无策略路径」，而该路径本来就不存在「档位」这个概念。

> ⚠️ **与 D1.1 的边界（防「第三处审批判据」）**：D1.1 说「要不要人工批准**只由**
> `IExecutionPolicy::requires_approval` 决定」。D6 不构成第三处判据 —— 实施 MUST 把本表落地为
> **一个默认 `IExecutionPolicy`（fail-closed）或与之逐格等价的形式**，MUST NOT 在
> `node_executor` 里另写一套审批分支。
>
> ⚠️ **与 D3 的边界（防「解冻 spec 降级」）**：D3 的路径限定与 #5/#6 的 spec 降级**不因 D6 解冻** ——
> 那两处说的是「**审批门生效**」（要问人的路径），而 D6 管的是「**没人可问**」的路径（从不询问，
> 只判放不放行）。二者不是同一命题。

**前提（D6 成立的必要条件，不是括号里的假设）**：`domain` / `category` / `approval` 这些
自述字段**只能由可信方写入**。当前**至少三条注册面**能写它们：
① 宿主代码 `engine.register_tool`；② PDK 插件 `pdk_register_tools`（独立 `.so`，另有独立仓）；
③ **`IExtensionRegistry::register_extension_tool`**（`extension_registry.cpp:220-233`
把调用方自带的 `ToolMetadata` **原样**转给 `register_tool_function` ⇒ **自签**）。
⇒ 在③上 D6 等价于「自签 ReadOnly 即免批」。**该前提不成立时 D6 MUST 退回 D1.2 的字面拒绝**。

⚠️ **字段必须已初始化（MUST，不是建议）**：`ToolMetadata::category` **无默认初始化**
（`execution_policy.h:87`，同结构其余字段都有）⇒ `ToolMetadata meta;`（如
`fork_command.cpp:31`）会留下**未定义值**，而 D6 row 4 直接比较 `meta.category == ReadOnly`
⇒ 那就是「读未定义内存做安全判定」。实施 change MUST：
① 给 `ToolCategory` 加 fail-safe 默认（取非 `ReadOnly` 的值，落进 row 5 拒绝）；
② 注册面 MUST 拒绝或补齐未初始化的 `category`。


⚠️ **不变量**：本决策 MUST NOT 被读成「无策略路径可以放行外部或危险工具」。
`mcp:` 来源、`force_approval_always`、`kModelOnly`、非 ReadOnly 分类**一律拒绝**。

⚠️ **范围限定**：D6 **只**回答「要不要问人」。layer 门禁 / schema 校验 / 审计 / 事件
在该路径上**仍然缺**（见 `adr-0073-tool-json-schema-contract.md:167`）——
D6 不是「该调用已被完全治理」的凭证。



---

## 选项对比表

| 方案 | 结论 | 理由 |
|---|---|---|
| **A. 判据归策略 + 拿不到元数据即 fail-closed；exposure 不许兼审批；过渡期限集合** | ✅ **采纳** | 与 ADR-0004 §7 / ADR-0031 的既有机制一致（不需新概念）；把"部分路径有保证"变成可验收对象 |
| B. 按 server 注解 / `read_only` 放松（`readOnlyHint=true` ⇒ 免批） | ❌ 否决 | **不可信方不得自签通行证**。⚠️ `execution_policy.h:107` 的注释明写 `read_only`「可用于免审批判定」—— 与 D1 冲突，**须显式取代**，否则是后人最容易照抄的"合法路径" |
| C. 外部工具仅 plan/agent 审批，yolo 放行 | ❌ 否决 | 外部工具爆炸半径 ≥ `write`/`shell`；yolo 的授权对象是用户自己的代码，不是外部服务 |
| D. 引入 server 级 `trusted` 标记 | ⏸ 暂不 | 理由不是"新概念多"，而是**信任声明的传播模型未定**（谁能写配置、项目级配置的信任边界属 4.3/4.4） |
| E. 放开 `direct`/`deferred`（不先解耦） | ❌ 否决 | 会落进 `!= kModelOnly` 分支的缺省放行 ⇒ 绕过审批门 |
| F. 保留路径现状、只写限定声明 | ❌ 否决 | 已 ship 的 spec 是无路径限定的 MUST ⇒ ADR 有责任降级它，而不是让两条矛盾的权威文本共存 |
| **G. 无策略路径字面「一律拒绝」（D1.2 的字面读法）** | ❌ 否决（本修订） | 会让**直接构造 `NodeExecutor`** 的既有用例（`test_executor.cpp:52` / `test_stream_runtime.cpp` / `test_engine_bus_integration.cpp`，工具元数据均内部 `ReadOnly`）在 `tool_call` 节点直接失败 ⇒ 功能回归而非安全改进；且 D1.2 的触发条件「**拿不到**元数据」在这里不成立（执行器持有注册表）。⚠️ 经 `DSLEngine` 的用例（`test_no_llm` / `test_basic` / `test_scheduler`）**不受影响**——它们恒有 `ApprovalHandler`（`engine.cpp:110/463`） |
| **H. 无策略路径按注册元数据做闭合判定（D6）** | ✅ **采纳（本修订）** | row 4（ReadOnly + 非 `mcp:` + 非 `kModelOnly` + 非 force）与 agent 档的 `can_skip` **同宽** ⇒ 不引入「无策略更宽松」（plan 档除外，已作为已知代价写明）；row 1–3 + row 5 兜底覆盖外部来源 / 底线 / `kModelOnly` / 非 ReadOnly |
| I. 无策略路径加显式开关（如 engine 级 flag）默认放行 | ❌ 否决 | 多一个安全面，且需同时回答「默认值 fail-safe」问题（AGENTS.md 模式 #5）；D6 不需要开关即可满足两种场景 |
| **J. 放行格改「可信 domain 白名单」（如仅 `builtin` / 已知宿主域）** | ❌ 否决（本修订） | 更窄、更直接，但**打断自造 domain 的测试与嵌入方**（`test_executor.cpp` 等用 `domain="test"`，`session/*` 甚至不设 domain）⇒ 需要维护一份可信域名单，而名单本身又成为新的漂移面。**代价权衡**：D6 选 denylist（只排除 `mcp:`）并**用「自述字段只由可信方写」这个前提兜底**；前提失守 ⇒ 按 D5 回滚行退回 D1.2 字面拒绝。⚠️ 该取舍的代价是「`domain` 在自签面上可伪造」——已写进 §后果 7 |

---

## 后果 / 代价

**正面**：安全默认从"一条路径成立"变成可验收的**全路径**对象；把 exposure 兼审批门
从隐形耦合登记成显式债并给出解除条件；D2 之后放开 `direct` 不再需要改 ADR。

**负面 / 代价（必须承认）**

1. **yolo 用户对 MCP 工具也要逐次批**：逃生口只有"不用 MCP"或"配 server 白名单"（未实现）。
2. **当前允许集合下没有任何合法的上下文节省手段**：`model_only` 进声明集（带完整 schema），
   `hidden` 是**模型不可见 = 不可用**。**不得**把它读成"至少还有 hidden 可选"。
3. **`hidden` 不比 `direct` 更安全**：它的执行闸口只有 harness 的可选谓词 `is_model_hidden`，
   **默认为空 = 不启用**（`tool_call_executor.h:305-309`、`:495`、`:507`）⇒ 在路径 1/2 上
   `hidden` 工具**照样能被按名调用**（路径 1 还会因 `!= kModelOnly` 落进 `host_callback_`
   的空实现而**放行**）。允许集合里留着它是对的，但**不得**读成"它带审批属性"。
4. **今天 MCP 工具在任何受治路径上都跑不通**（`main.cpp:748-763` 自己写着）：harness 路径空门 ⇒
   默认拒绝；默认 `enable_turn_loop=false` ⇒ legacy child registry 没有宿主工具 ⇒
   "tool not registered"。**⇒ 4.3 的定位是"MCP 第一次可用"，不是"加固"**。
5. **无交互通道的环境（CI / `--print` / 管道）下 MCP 工具完全不可用**（D4 前提 2 的直接后果）。
6. **两个 approval 字段是死的**：`requires_approval_in_plan` / `requires_approval_in_yolo`
   在两个策略实现里都不被读（`plan_mode_policy.cpp:12-13`、`yolo_mode_policy.cpp:13`）
   ⇒ D1 的"三档"结论有一部分建在不被消费的字段上（附.3 登记）。
7. **D6 的放行格依赖「自述字段可信」这个前提，而本仓已有自签注册面**：放行判据全建立在
   `domain` / `category` / `approval` 上。三条注册面里，③ `IExtensionRegistry::register_extension_tool`
   （`extension_registry.cpp:220-233`）把**调用方自带的 `ToolMetadata` 原样**转给注册表 ⇒
   **自签**。在该面上 D6 等价于「自签 ReadOnly 即免批」。
   ⇒ 这是**有条件的**安全结论：前提（自述字段只由可信方写）不成立时 MUST 退回 D1.2 字面拒绝。
8. **D6 分级与 `kHidden` 是两条独立判据，不得互相顶替**：`kHidden` 的闸口在
   `node_executor.cpp:300-309`（常规分支），而**同一文件的 stream 分支（`:267-276`）只有
   `has_tool` 检查、缺 `kHidden` 闸口** ⇒ hidden 工具在 stream 路径上可被执行。
   **这是既有缺陷，不是 D6 引入的**；D6 因此**不**把 `kHidden` 归进放行格（归 row 5 默认拒绝），
   且实施 B7 时 **MUST NOT** 把「D6 放行格」当成 hidden 的补充闸口 —— stream 分支的缺口须单独修。
9. **D6 的实际约束面比听起来小**：本仓两个 in-house host 都到不了 `:564-568`
   （`DSLEngine` 恒注入 `ApprovalHandler`、demo 注入 `ToolCoordinator`）⇒ D6 今天约束的是
   **测试与直接嵌入执行器的宿主**。它防的是「未来新增 host 忘了接策略」，不是修一个线上洞。

---

## Verification

### 组 A｜当前成立、必须持续成立（回归守卫；A2/A4 的守卫由本 ADR 配套新增）

- [x] **A1** 路径 1 上 `exposure == kModelOnly` 的工具，**未注入审批门 ⇒ 被拒**。
      守卫：`tests/test_mcp_tool_registry.cpp:331` 的 `MCP governance boundary`（两 SECTION）。
      ⚠️ **该守卫只覆盖 `model_only`，不覆盖 `hidden`** —— 后者见 A2/A4。
- [x] **A2** 路径 1（`CoordinatorBackend` + 空 gate + 空 `host_callback`）上
      `exposure == kHidden` 的工具**被执行**。
      守卫：`tests/test_hidden_exposure_boundary.cpp` 的 `A2:` SECTION（**本 ADR 配套新增**）。
      这不是"应该如此"，而是"**当前如此**"的回归守卫 —— 把"hidden ≠ 安全"钉成事实。
- [x] **A3** `parse_server_exposure("direct"|"deferred")` 返回失败且文案点名允许集合
      （守卫：`test_mcp_config`）。
- [x] **A4** 路径 2（`execute_tool_calls`、空 `approval_gate` + 空 `is_model_hidden`）上
      `hidden` 工具**被执行**。
      守卫：同文件 `A4:` SECTION + 其后的**对照 SECTION**（启用 `is_model_hidden` 谓词后
      同一工具被拒 ⇒ 证明"执行"是**谓词未启用**的结果，不是 hidden 的本质）。
      **本文件 1 用例 / 3 SECTION / 6 断言，实测全绿。**
- [x] **A5** 来源判据 = `meta.domain` 前缀 `mcp:`（作者裁决后成为**当前成立**的判据）。
      守卫：`test_mcp_tool_registry.cpp` 的 `ADR-0092 A5/A6` 用例 SECTION `A5:`。
      **负向对照实测**：把 `meta.domain = "mcp:" + config.name` 改成 `config.name` ⇒ 1 例失败。
- [x] **A6** approval 编码 = `{true,true,false,true}`，且**第 3 位必须与 ADR-0004 的 `Deny`
      编码（`{true,true,true,true}`）不同** —— 否则「硬拒绝」与「外部来源」在元数据上不可区分。
      守卫：同用例 SECTION `A6:`。
      **负向对照实测**：把第 3 位改成 `true`（= 复用 Deny 编码）⇒ 2 条断言失败。
      ⚠️ 这同时解掉了 **v3-B7（已解除）**：原 v3-B7 要求"四字段逐格一致"（不可判定 —— §D1 的表格只有
      plan/agent/yolo 三列、且 plan 列的"拒绝"由 `should_execute` 产生而非该字段），
      裁决改用 domain 后该要求**不再需要**，其效果侧由 A1（`model_only` 被拒）+ A5/A6 共同承担。
      （⚠️ 与 v4 新增的 **B7** 同名但**无关**：v4-B7 是「无策略路径按 D6 执行」。）

### 组 B｜**签批后必须满足**（原 4.3/4.4 的验收面；剩余项待**新 change**，见元数据；**逐条取证见**
`docs/architecture/2026-12-08-adr-0092-group-b-implementation-disposition.md` §一）

- [x] **B1** 路径 3（`fork/clone/branch` 命令）改传**注册元数据**；拿不到则拒绝执行。✅ 2026-12-08
      （落地：命令侧经 `lookup_tool_metadata()` **真查注册表**；查不到 ⇒ 返回可读 error 并拒绝。
      注册与查表共用 `session_*_metadata()` 单一真源。守卫
      `test_session_tree_commands`，含 `B1: command-side refuses when the tool is not in the
      registry` 用例）
- [x] **B2** 路径 3（`node_executor`）同上；且无策略分支按 **D6** 执行（D6 已裁，非「一律拒绝」）。✅ 2026-12-08
      （落地：`dispatch_to_tool` 从 `list_metadata()` 取 meta，查不到即拒；守卫
      `test_dispatch_metadata_from_registry` 的 B2 用例）
      ✅ **2026-12-08 补齐第二条分支**（`2026-12-08-fix-node-executor-caller-layer`）：
      此前守卫**只走 `approval_handler_` 分支**（coordinator 分支当时根本走不通 ——
      `dispatch_to_tool` 从不设 `caller_layer` ⇒ `ToolCoordinator::execute` 的 Step 1
      `parse_layer("")` 抛异常 ⇒ 恒返回 `ErrorCode::Unknown`，**在审批判定之前**，
      工具从未被执行）。该缺陷已修（生产侧补 `caller_layer = "workflow"`）⇒
      现在 B2 的守卫**两条分支都有**：`test_dispatch_metadata_from_registry` 的
      `B2: dispatch sees registry approval metadata on the coordinator path too`；
      另有专属守卫 `test_node_executor_caller_layer`（3 cases / 13 断言，
      含「`caller_layer` 的值 = `workflow`」与「审批门真的被触达」两条断言）。
- [x] **B3** 审批回调不恒 `true`；`--yolo` 显式逃生口。✅ 2026-12-08（原记「开关不存在」**已过期**）
- [x] **B4** 审批走独立 transport，不裸读 stdin（D4 前提 1）。✅ 2026-12-08
- [x] **B5** 无交互通道时**立即**失败，不挂起（D4 前提 2）。✅ 2026-12-08
- [x] **B6** §D3 的 **6 项取代义务 + 1 项登记**全部落地（逐项清单见 ADR §D3 表）。
      ✅ **2026-12-08 已核**（`2026-12-08-adr-0092-b6-verification`）。
      取证（**逐项打开归档文件按行号实测**，非照抄本 ADR 的引用）：
      | # | 被取代原文（归档 `2026-12-05-phase4-mcp-client`） | 原文实测 | 现行结论（`docs/active-status.md` §ADR-0092 表） |
      |---|---|---|---|
      | 1 | `design.md:168`「审批默认档位 … **属实现选择**」 | ✅ 存在 | 表 #1 行：⛔ 该归类**失效** |
      | 2 | `design.md:125`「`exposure` **复用 1.4 四档**」 | ✅ 存在 | 表 #2 行：⛔ **降级**为 `model_only`/`hidden` |
      | 3 | `tasks.md:57`（8b）「审批门生效的凭证 = `exposure == kModelOnly`」 | ✅ 存在 | 表 #3 行：⛔ **被否定** |
      | 4 | `tasks.md:58`（8c）标 **[冲突待裁]** | ✅ 存在 | 表 #4 行：✅ **已由本 ADR 裁定** |
      | 5 | `spec.md:91-95`「…**同权**受治理（…**审批**…）」无路径限定 | ✅ 存在 | 表 #5 行：⛔ **降级**（落地 = 4.3 的 `## ADDED Requirements`） |
      | 6 | `spec.md:125-130`「审批被拒 MUST NOT 执行」无路径限定 | ✅ 存在 | 表 #6 行：⛔ 同上收窄 |
      | 登记 | ADR-0004 §7 `Deny` 编码 | ✅ `adr-0004:825` | 「不复用 `Deny` 编码」段 + 守卫 `test_mcp_tool_registry.cpp` 的 `ADR-0092 A5/A6` |
      另核 §D3 的**两条形态约束**：① spec delta 形态 —— `git ls-files openspec/specs | grep -ci mcp` = **0`
      （无基线）⇒ 落地 MUST 是 `## ADDED Requirements`，实测 4.3 的 spec 头**确实是** ADDED；
      ② 「归档正文不动」—— `git log -- openspec/changes/archive/2026-12-05-phase4-mcp-client/`
      = **1 个 commit**（只有归档那一个）⇒ 未被事后改动。
      ⚠️ **核对中订正了 3 处过期表述**（结论不变，依据换了）：§D3 的「现状订正」+
      `docs/active-status.md` 表 #5 行 ⇒ 「路径 3 的已知缺口」不再是「元数据现场构造」
      （`7868cf99` 已修），而是**裸 `ToolCoordinator` 没有 exposure 分支** ⇒ `kModelOnly` 的
      MCP 工具在路径 3 上不 fail-closed（守卫 `test_mcp_tool_registry.cpp` 的
      `MCP governance boundary`）⇒ §D2 的解除条件**仍未满足**。
      ⚠️ **2026-12-18 更新**：§D2 两条解除条件已满足（见 §D2 现状订正）；B6 的历史核对
      结论保持不变，路径 3 的「裸 `ToolCoordinator` 无缺省拒绝分支」仍是已知缺口。
- [x] **B7**（v4 新增，✅ 2026-12-08）无策略路径按 **D6** 的闭合判定执行；守卫须含**双向**用例
      （放行格 + 四个拒绝格各 ≥1）。⚠️ 放行格样本须先确认存在（无样本 ⇒ 回来重审 D6）
      另须覆盖 D6 的两条 MUST：**未初始化 `category`**（如 `ToolMetadata meta;`）MUST 落 row 5 拒绝；
      **注册面** MUST 拒绝或补齐未初始化的 `category`。
      落地：`FailClosedReadonlyPolicy`（`src/common/policy/`）+ `ToolCategory` fail-safe 默认
      （`execution_policy.h`）；守卫 `test_fail_closed_readonly_policy`（7 cases / 19 断言）+
      `test_dispatch_metadata_from_registry`（4 cases / 8 断言）。

### 组 C｜失效条件（不是禁令，是"改了要回来重审"）

- [x] **C1** 若 `coordinator_backend.cpp` 的 `exposure` 分支被删除（D2 解耦完成）
      ⇒ D2 的**过渡约束**失效，但**决策**（exposure 不承担审批语义）仍成立；
      回归组 A 即可，**不需要**重新签批。
      → **2026-12-18 已发生**：`coordinator_backend.cpp` 的 exposure 读取已删除（§D2 现状订正）。
- [ ] **C2** 若将来**又把** `force_approval_always` 用于承载"来源"语义（本 ADR 已明令禁止）
      ⇒ §D1 矩阵、A5/A6 须重审；且必须先解掉「`Deny` 编码复用」这个冲突。

---

## 附：裁决点与已知残留

### 附.1 三个裁决点（**作者 2026-12-07 已裁决**）

| # | 裁决 | 落地情况 |
|---|---|---|
| 1 | **来源判据改用 `meta.domain`**（前缀 `mcp:`）；`force_approval_always` 回归「危险度」单一语义 | ✅ 已写进 §D1；A5/A6 守卫已加（含两组负向对照） |
| 2 | **`hidden` 留在允许集合**（本 ADR 自定，理由见 §D2） | ✅ 已写进 §D2；A2/A4 守卫钉住"它会被执行"这一事实 |
| 3 | **签批后 `Status` = ✅ Approved** | ✅ 已写入元数据 |

> 裁决 1 的**附带效果**：**v3-B7（已解除）**（要求编码 `{true,true,true,true}`）**不再需要** ——
> 那正是 ADR-0004 的 `Deny` 编码，会造成「硬拒绝」与「外部来源」不可区分。
> 改用 domain 后 approval 保持 `{true,true,false,true}`，冲突自然消解。

### 附.2 已知残留（登记，不在本 ADR 修）
- `requires_approval_in_plan` / `requires_approval_in_yolo` 两个字段**无消费者**。
- `plan_mode_policy.h:21` 注释「ReadOnly 也需要审批以显示计划」与实现相反
  （`can_skip` 返回 false，但 `requires_approval` 对 ReadOnly 返回 false）。
  **ADR 采信实现行为；该注释待订正** —— 别留"照注释改代码就违规"的暗雷。
- `execution_policy.h:107` 的 `read_only` 注释「可用于免审批判定」与 D1 冲突 ⇒ 须显式取代。

### 附.3 v4 修订记录（2026-12-08）

**改动（不改变 D1–D5 的任何既有决策）**：新增 **D6** + 选项表 G/H/I + D5 回滚行；
订正 §元数据（拆两个签批时点）、§D3（现状）、组 B（B1–B5 落点/状态、**B3/B4/B5 标 ✅**、新增 B7）。

**新增 D6 的依据**：作者 2026-12-08 裁定（`question` 选项 = 「按来源分级」）；实施前核查发现
D1.2 只覆盖「拿不到元数据」，未覆盖「有元数据、无策略」这一格。

**审稿**：oracle `ses_dab9e36d8ffe5Gh5r1YZuB9i0O`（REJECT → 4 处实质缺陷全部修正）+
critic 复审。逐条缺陷与处置见
`docs/architecture/2026-12-08-adr-0092-group-b-implementation-disposition.md` §2.3
与评审报告 `.rddf/reviews/adr-0092-v4-review.md`（过程记录不进本文）。

**⚠️ 修订的边界（防误读）**：v4 **没有**放宽任何安全结论 ——
外部来源（`mcp:`）/ 危险度底线（`force_approval_always`）/ `kModelOnly` / 非 `ReadOnly` 分类
在**所有**路径上仍一律 fail-closed；D6 只是把「无策略路径」从「未定义」变成「闭合判定 + 默认拒绝」。
