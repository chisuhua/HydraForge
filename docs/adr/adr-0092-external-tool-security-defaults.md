# ADR-0092：外部工具的审批判据归属

## 状态

**✅ Approved**（作者 2026-12-07 签批；三个裁决点见 §附.1）

> **签批依据**：D1/D2/D3 的决策内容经 oracle（`ses_db0990ef8ffeIux0OWd9qyESxD`，REJECT → 9 条
> 全部采纳）与 critic（`ses_db08cbfabffefrSYsBYi5lvIdB`，REJECT → 4 BLOCKER 全部处置）两轮审查。
> 审稿留痕见 `.rddf/reviews/adr-0092-{oracle,critic}-review.md`。
>
> ⚠️ **"已批准" ≠ "已落地"**：§Verification 组 A 当前成立（守卫已落，见 A1–A6），
> 组 B 是 4.3 / 4.4 的验收面（今天全部不成立）。这个区分是**有意**的 —— 不要把"组 B 未满足"
> 读成"ADR 不可签"或"组 A 可以松"。

---

## 元数据

| 项 | 值 |
|---|---|
| Status | **✅ Approved**（**作者 2026-12-07 签批**；三个裁决点见 §附.1） |
| Date | 2026-12-07 |
| Author | HydraForge（草案由 build/general 会话产出，签批人 = 作者） |
| Parent | 取代 6 处既有表述 + 1 处登记（不复用 Deny 编码），清单见 §D3 |
| 关联 change | `backlog: coding-agent-session-ux-trust`（4.3）+ `backlog: coding-agent-mcp-client`（4.4）—— 未立项，AC 编号待 planner 补 |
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

⚠️ **归因订正**：`exposure` 的来源是**用户配置文件** `~/.hydraforge/mcp.json`
（`mcp_config.cpp:140-155`，缺省 `model_only`），**不是**"MCP server 声明"。
被限制的是**配置作者（用户本人）**的能力 —— 这直接影响 4.4（项目级配置的信任边界谈的是
"谁能写这份配置"，与"不可信 server"不是同一个威胁模型）。

### D3 生效路径限定 + 取代清单（6 取代 + 1 登记）

**限定**：「审批门生效」这条结论**只在路径 1 成立**；路径 2 由 `approval_gate` 单独承担；
路径 3 与"无 coordinator"**不成立**。判据 = `test_mcp_tool_registry.cpp:331` 的
`MCP governance boundary` 两 SECTION（**引用，不重写**）。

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

### 组 B｜**签批后必须满足**（4.3/4.4 的验收面；今天全部不成立）

- [ ] **B1** 路径 3（`fork_command.cpp:31-37` 及 clone/branch）改传**注册元数据**；拿不到则拒绝执行。
- [ ] **B2** 路径 3（`node_executor.cpp:528-530`）同上；且 `:564-568` 的"无 coordinator 直调"
      改为 fail-closed（**无替代分支**，见 D1.2）。
- [ ] **B3** `main.cpp:849-853` 的审批回调**不再恒 `true``；配 `--yolo` 显式逃生口
      （⚠️ 该开关**当前不存在**，全仓 `yolo` 只出现在字段赋值与测试里）。
- [ ] **B4** 审批走独立 interaction transport，不裸读 stdin（D4 前提 1）。
- [ ] **B5** 无交互通道时**立即**失败，不挂起（D4 前提 2）。
- [ ] **B6** §D3 的 **6 项取代义务 + 1 项登记**全部落地（可逐项核对）：
      - `design.md:168` / `:125` / `tasks.md:57`(8b) / `:58`(8c) 的降级说明写进 **4.3 change 的 design**
      - `spec.md:91-95` / `:125-130` 的降级写成 **4.3 change 的 `## ADDED Requirements`**（**不得** `## MODIFIED`）
      - **ADR-0004 §7 不需要加消歧注**（作者裁决改用 domain 后，approval 编码不再是 Deny 编码
        ⇒ 冲突自然消解）；但须在 `docs/active-status.md` 记一句「ADR-0092 不复用 Deny 编码」
      - `docs/active-status.md` 登记 6 项取代关系 + 1 项「不复用 Deny 编码」（可核对：`grep -c "ADR-0092" docs/active-status.md` ≥ 1）
- [x] **A5** 来源判据 = `meta.domain` 前缀 `mcp:`（作者裁决后成为**当前成立**的判据）。
      守卫：`test_mcp_tool_registry.cpp` 的 `ADR-0092 A5/A6` 用例 SECTION `A5:`。
      **负向对照实测**：把 `meta.domain = "mcp:" + config.name` 改成 `config.name` ⇒ 1 例失败。
- [x] **A6** approval 编码 = `{true,true,false,true}`，且**第 3 位必须与 ADR-0004 的 `Deny`
      编码（`{true,true,true,true}`）不同** —— 否则「硬拒绝」与「外部来源」在元数据上不可区分。
      守卫：同用例 SECTION `A6:`。
      **负向对照实测**：把第 3 位改成 `true`（= 复用 Deny 编码）⇒ 2 条断言失败。
      ⚠️ 这同时解掉了 v3 的 **B7**：原 B7 要求"四字段逐格一致"（不可判定 —— §D1 的表格只有
      plan/agent/yolo 三列、且 plan 列的"拒绝"由 `should_execute` 产生而非该字段），
      裁决改用 domain 后该要求**不再需要**，其效果侧由 A1（`model_only` 被拒）+ A5/A6 共同承担。

### 组 C｜失效条件（不是禁令，是"改了要回来重审"）

- [ ] **C1** 若 `coordinator_backend.cpp` 的 `exposure` 分支被删除（D2 解耦完成）
      ⇒ D2 的**过渡约束**失效，但**决策**（exposure 不承担审批语义）仍成立；
      回归组 A 即可，**不需要**重新签批。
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

> 裁决 1 的**附带效果**：v3 的 B7（要求编码 `{true,true,true,true}`）**不再需要** ——
> 那正是 ADR-0004 的 `Deny` 编码，会造成「硬拒绝」与「外部来源」不可区分。
> 改用 domain 后 approval 保持 `{true,true,false,true}`，冲突自然消解。

### 附.2 已知残留（登记，不在本 ADR 修）

- `requires_approval_in_plan` / `requires_approval_in_yolo` 两个字段**无消费者**。
- `plan_mode_policy.h:21` 注释「ReadOnly 也需要审批以显示计划」与实现相反
  （`can_skip` 返回 false，但 `requires_approval` 对 ReadOnly 返回 false）。
  **ADR 采信实现行为；该注释待订正** —— 别留"照注释改代码就违规"的暗雷。
- `execution_policy.h:107` 的 `read_only` 注释「可用于免审批判定」与 D1 冲突 ⇒ 须显式取代。
