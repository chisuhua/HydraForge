# ADR-0099 的 oracle 审查记录与处置（v1 → v2）

> **日期**：2026-12-25 ｜ **对象**：`docs/adr/adr-0099-loop-parent-policy-propagation-channel.md`（v1 起草稿）
> **审查者**：oracle `ses_d53aad119ffeGaR6be70L8KUfj`（只读，`审查域: 其他审查`）
> **判定**：**REJECT（BLOCKER）** — 命中：关键方案取舍理由不成立、文档内自相矛盾、把未决问题写成已决、Verification 存在不可达/可空转判据
> 本文件是**审查留痕**（过程日志），不进 ADR 正文。

## 一、oracle 第 1 轮 finding 与处置（v2 已逐条修改）

| # | oracle finding（BLOCKER 组） | 核实（调用方） | v2 处置 |
|---|---|---|---|
| 1 | **D2 窄桥可能 fail-open**：窄字段丢 `ApprovalPolicy`/`force_approval_always`/完整 `ToolCallContext`/`request_id`；真实 transport 会读 `req.meta.approval.force_approval_always`（`approval_transport.cpp:27-33`）⇒ 若适配器用默认 `ToolMetadata` 重建，缺失位变 `false`，父侧 Yolo 回调不询问直接放行。`session.destroy` 带强制审批位（`engine.cpp:140-145`）且不在 loop 子引擎清理名单（`pdk_entry.cpp:655-661`） | 成立 | **废弃窄桥**；改采**完整保真 transport**（选项 A = C′）：`ToolCallContext` 追加单个 additive 组件，载荷 = 策略指针 + **完整** `ApprovalCallback` + 两轴 provenance + depth + deadline + chain；子 `ApprovalHandler` 的完整 `ApprovalRequest` 原样到父回调（D2） |
| 2 | **发布面成本比较含事实错误**：`IExecutionPolicy` 不在 `src/common/policy/execution_policy.h`（值类型），接口在 `include/agenticdsl/policy/iexecution_policy.h` 且不在发布清单；“17 头”是 `PDK_CONTRACT_DEPS` 的 contract 头数，不是独立仓总发布头数，另有 `PDK_EXTRA_PUBLIC_HEADERS`（`scripts/sync-pdk.sh:62-92`）；`test_sync_pdk_contract.sh` 只锁 17 名与 contract include 漂移 | 成立（已核对脚本） | 背景段与 D2 订正事实；C′ 形态 = 发布头**前向声明** `ApprovalRequest` + alias；`approval_types.h` / `iexecution_policy.h` 永不进 `PDK_CONTRACT_DEPS`（17 不变），需要时走 `PDK_EXTRA_PUBLIC_HEADERS`；**独立仓编译探针**列为实施前置 |
| 3 | **两轴真值表不可达/互相矛盾**：①「只注入 transport ⇒ 执行期 `no_policy`」不可实现 —— `deny_without_parent_policy` 优先归 `no_transport`（`node_executor.cpp:934-943`）；`inherit_parent_policy` + 空 policy 创建期被拒 `out_reason=no_policy`（`subengine_contract.h:158-169`）；② AC-A1“父策略返回 false ⇒ 拒绝”语义错：`requires_approval=false` 是**无需审批→放行**（`approval_handler.cpp:51-54`）；③ D4 父拒= `denied_by_approval` vs V6 桥返回 false= `no_transport` | 成立 | D1 改为**逐行真值表**并拆开**创建期**（只显式 transport ⇒ 创建期 `no_policy` 拒绝）与**执行期**（只显式策略 ⇒ 需审批 `no_transport`）；三方法语义按实现定死；D4 定死：空 transport ⇒ `no_transport`；非空 false/异常/超时 ⇒ `denied_by_approval`；策略 `should_execute=false` ⇒ `denied_by_policy` |
| 4 | **D5 深度策略未定**（N、根计数、适用范围、固定错误码、`policy_result`、审计 sink、`caller_source` 均缺）；N<2 会回归既有 2 级生产用例（`test_meta_loop_bridge.cpp:1575-1623`）；“只可收紧”会禁止兼容修正；与 `max_subgraph_depth` 预算语义混用风险 | 成立 | D5 定死：`kMaxLoopSubengineDepth = 4`（宿主 depth=0；子=1）；超限**创建期**拒绝 `max_nesting_depth`（`error_code=PermissionDenied`）；审计记录字段全列；明确与 `max_subgraph_depth` 的优雅预算收尾不同；调整 N = 改 ADR 决策（非 runtime 配置）；V4 给三态 |
| 5 | **D6 现状定位不准 / V5 可空转**：子引擎 `NodeExecutor` 新建 `ToolCallContext` 不填 `session_id` ⇒ 实走 `generate_request_id("req")`；真实重复面 = 非空 session + `call_count_this_session` 不变（`ToolCoordinator` 沿用 ctx）；无 `request_id` 响应关联设施 ⇒ 主风险是审计关联冲突；`caller_source` 仅两段拼接、`tool_call_id` 仅节点路径会撞键 | 成立 | D6 改：`request_id` 一律用进程内唯一生成器（废止 session+count 分支）；session/run/chain 作独立归因；审计复合键 = `(run_scope_id, caller chain, node_path)`，`caller_source` 携带完整链（含深度）；V5 增「同 session 同 count」「同 node_path 并行」并断言审计键无碰撞 |
| 6 | **D7 超时保证超出机制**：`ApprovalHandler` 只传 int、无 watchdog（`approval_handler.cpp:75`）；transport 契约要求回调自行封顶（`approval_transport.h:39-46`）；V6 用“立即返回 false 名叫 timeout”的夹具=假绿 | 成立 | D7 收窄为**协作式**：`effective_timeout = max(0, min(child_limit, parent_remaining))`，沿链单调不增；transport 必须遵守上界；**不保证**硬超时/不配合回调，另立 ADR；V6 改为断言回调收到的 timeout 上界而非 wall-clock |
| 7 | **与 ADR-0098 前置互锁矛盾**：V3 仍以 `engine.cpp` 两处为基线（0098 已要求归零）；V8 沿用 411/397 旧基线；0098 显式 callback 注入 API 与两轴 provenance / `set_execution_policy` 重建 handler 未对齐 | 成立 | D3 定死两轴各自 provenance 标志 + 与 0098 D3 的 7 条组合规则（含 setter 顺序、默认 policy 不算显式、只 callback 的组合 ⇒ 创建期 `no_policy`）；V3 守卫基线改为 0098 落地后零基线；V8 ctest 基线取 0098 落地后实测 N/P |
| 8 | 低/可选：AC 映射从 D4 起错位；D1 工具面引用应为 D8；回滚应保留已发布 ABI 成员只停用传播 | 成立 | 重编 AC 映射（D1↔A1｜D2↔A9｜D3↔A3+A4｜D4↔A2｜D5↔A5｜D6↔A6｜D7↔A7｜D8↔A8+A10）；D1 引用 D8；回滚段改写为「保留 additive 成员、停止填充/启用」 |

## 二、oracle 建议中**未采纳/改向**的项（须留痕）

- 建议「若保留桥接方案，桥载荷至少包含完整 `ToolMetadata`、真实 preview、request id、调用来源及超时上界」：本 ADR 改为**直接采纳完整保真 transport（C′）**，不再保留三方案桥接 —— 桥接仍会复制 `ToolCallContext` 语义，收益不足以抵消分叉风险。
- 建议「`request_id` 始终走进程内唯一生成器，session/run/子引擎链作为独立归因字段」：**已采纳**（D6）。
- 建议「超时优先如实收窄为协作式」：**已采纳**（D7）。
- 建议「重写 D2 和选项表：补 C′，更正 `IExecutionPolicy` 实际头文件及 17 头口径」：**已采纳**（D2 + 选项表 + 背景段）。
- 建议「由 builder 做发布面编译探针后再定最终类型布局」：写进 D2/D8/V7（实施前置 + ABI 判定文件记录探针结果）。

## 三、oracle 建议中的 Verification 改法（全部落到 v2 的 V1–V8）

- V1：拆成逐行真值表（含创建期 `no_policy` 行、`requires_approval=false` = 放行的正例）。
- V2：拆分原因 vs wire code、raw JSON vs ToolResult 两投影点、消融（改回 `denied_by_approval` 必须红）。
- V4：拆成「允许第 1 层编排工具、拒绝最深层叶子」+「分别在第 1/2 层拒绝」+ 完整 caller chain + 深度三态。
- V5：补「同非空 session 同 call_count」「同 node_path 并行」+ 审计复合键无碰撞。
- V6：重写为协作式超时（断言收到的 timeout 上界，不虚构硬超时）；与深度测试分列。
- V7：补 `check_pdk_closure.py` / `verify_pdk_contract_face.sh` / 独立仓构建+ctest+examples / ABI 判定。
- V8：基线取 ADR-0098 落地后实测值，不再硬写 411/397。

## 四、critic 第 1 轮（REJECT）与处置（v2 → v3）

审查者：critic `ses_d5373eaeaffeHg20g5YApitvYI`（只读，`arch` 档）。
**判定：REJECT ｜ `mergeable: no` ｜ 1 BLOCKER + 4 SHOULD_FIX + 3 NITS ｜ `scope_exceeded: false`**。

### BLOCKER（必须修）— 深度上限在默认链上不可判定

critic 指出：D5 断言「深度 4 的引擎再调 `loop/*` ⇒ 拒绝」「三条路径同源生效」，但 `depth`/传播链标识被定义为**传播载荷（parent_approval 组件）的字段**（D2 载荷清单第 4/6 项），而整个载荷的填充被 D3 的 `propagation_requested = policy_explicit || transport_explicit` 门控 —— 两轴都未显式注入（默认行）时载荷整体不填 ⇒ **默认链上「当前深度」无来源**。默认链恰是今天真实发生嵌套的链（既有两级生产用例 + 三条生产路径现状全部是默认模式），且子内注册 `loop/execute_plan` 可继续套娃 ⇒ 两种读法（上限对默认链静默失效 / 深度随每次创建始终携带）皆可从文本成立，属文档自相矛盾 + 把未决写成已决。

**v3 处置（已落盘）**：
- D2：明确「**门控只作用于审批两轴**（policy/transport/provenance）；`depth`/`chain` 是结构元数据，**不受门控**，每次 `loop/*` 调用都携带（根宿主 depth=0）」；`deadline` 仅在 transport 轴显式时填充。
- D2 补**填充点**：`NodeExecutor` 构造 per-invocation `ToolCallContext` 处（`node_executor.cpp:883-895`）填两轴与 depth/chain；子引擎从 `SubEngineRuntimeContext` / `SubEngineOrigin` 填；`binding_from_tool_context` 只读不写。
- D3 加「门控边界」：`propagation_requested` 只门控审批两轴；depth/chain 始终携带 ⇒ 深度上限 / 审计复合键对**默认链**同样生效。
- D5：明确适用范围（**所有** `loop/*` 子引擎创建，不论是否显式注入；缺 depth 直调按 0）+ 检查顺序（先深度 `max_nesting_depth`，再 `validate_subengine_contract`）。
- V4：补 ⑥「默认链同样受深度上限约束（上限生效，非静默失效）」。

### SHOULD_FIX（4 条，一并处置）

| # | finding | v3 处置 |
|---|---|---|
| S1 | 背景段 :19 与选项表 B 的 fail-open 证据引用错误（`session.destroy` 实际在 `apply_meta_loop_tool_whitelist` 被剔） | 已改引用并区分路径：`meta_loop` 路径确会剔除 `session.*`（`pdk_entry.cpp:655-661`）；但 `loop/run`（`:1149,1159`）与 `loop/execute_plan`（`:543,549`）子引擎走 `clear_default_builtin_tools`（`:271-278`）**不剔** `session.*`，经 `from_markdown` 全量构造携带 `session.destroy`（`engine.cpp:140-141`） |
| S2 | D1 行4 / D5 创建期拒绝的 reason 通道与错误码映射未定（`apply_subengine_contract` 只回 `bool`、`out_reason` 仅 LOG_WARN；loop 工具注入失败固定 `InvalidParams`） | D1 补「创建期拒绝的 reason 外传与错误码分支」：加非发布面可选出参 `std::string* out_reason = nullptr`；`no_policy` / `max_nesting_depth` ⇒ `PermissionDenied` + `reason=<out_reason>`；其余注入失败保持 `InvalidParams` |
| S3 | D4 缺组合行：「只显式策略轴（transport 缺）+ `should_execute=false`」在既有代码落 `no_transport`（`!has_transport` 优先），与 D4 行6 无条件 `denied_by_policy` 矛盾 | D4 补该组合行（`no_transport`，注明既有三格优先级先于 outcome）；「父策略 `should_execute=false`」行限定为「两轴均显式」 |
| S4 | 映射的三条 AC 文本（AC-A7「false/超时 ⇒ no_transport」、AC-A3 基线 2、AC-A10 硬编码 411/397）与 ADR 判据冲突且未声明修订 | 头部 AC 映射行加显式声明：三条 AC 与 V3/V6/V8 冲突 ⇒ change P0 **MUST** 按本文 D/V 修订后再生成 proposal.md；修订前以本文 D/V 为准 |

### NITS（3 条，一并处置）

| # | finding | v3 处置 |
|---|---|---|
| N1 | D4 行2（创建期 `no_policy` 无子审计）与 D5（深度拒绝写审计）不对称 | D4 补「创建期两类拒绝的审计口径一致」：`no_policy` 与 `max_nesting_depth` 都写 `SubEngineAuditRecord` 到 `binding.audit_sink`（字段同 D5），sink 失败仍 fail-closed；V4 补 ⑦ |
| N2 | `approval_types.h:48` 的 `request_id` 注释在 D6 后过期 | D6 补「实现时同步更新该过期注释」 |
| N3 | 未明说宿主在哪一环节把组件填进 per-invocation `ToolCallContext` | D2 补「填充点」：`NodeExecutor` 构造 `ToolCallContext` 处（`node_executor.cpp:883-895`）；`binding_from_tool_context` 只读不写 |

## 五、critic 第 2 轮复审（只验 BLOCKER 闭合）— APPROVE

审查者：critic `ses_d536a4e2dffe72obSerP8PUyh8`（只读，`arch` 档；`review_profile` = 继承第 1 轮：arch）。
**判定：APPROVE ｜ `mergeable: yes` ｜ `scope_exceeded: false` ｜ 0 BLOCKER / 0 SHOULD_FIX / 2 NITS**。

闭合确认（摘要）：
- 上轮唯一 BLOCKER 已闭合：D2 :67 按字段拆开门控（policy/transport/provenance 受门控；`depth`/`chain` 结构元数据不受门控、每次 `loop/*` 调用携带）；D2 :68 填充点（`NodeExecutor` 构造 ctx 处 / 子引擎从 `SubEngineRuntimeContext`+`SubEngineOrigin`）；D3 :85 门控边界；D5 :109-110 适用范围 + 检查顺序；V4 :182 ⑥ 默认链深度上限可机判、⑦ 创建期两类拒绝各写审计记录 —— 四处口径一致、闭环。
- 本轮新增 diff 未引入新 BLOCKER / SHOULD_FIX。

NITS（非阻断，记录备查）：
1. D2「`deadline` 仅当 transport 轴显式时填充」× D7 `min(parent_deadline, now + layer_limit)`：父层默认、子层显式 callback 的组合下 `parent_deadline` 缺省 ⇒ 建议在 change 的 `design.md` 定死缺省语义（视为 `+∞`）。
2. D4 行号引用 `:935-943` 与正文其它处 `:934-943` 有 1 行漂移（L1 一致性脚本范畴，不另立条目）。

## 六、预算与下一步

- oracle 第 1 轮 REJECT → v2 → oracle 第 2 轮（BLOCKER 复审）APPROVE。
- critic 第 1 轮 REJECT（1 BLOCKER + 4 SHOULD_FIX + 3 NITS）→ v3 → critic 第 2 轮 **APPROVE**（`mergeable: yes`）。
- critic 预算（2 轮/ADR）已用尽；本轮为终审结论。
- 收口：2026-12-25 用户指令「两份通过后做 Status/守卫/提交」⇒ ADR Status 由 🔍 Proposed → ✅ Approved（作者批准 + 显式覆盖 24h cooling-off），守卫同步后提交（只带 ADR + review + 守卫必需的索引同步文件；不带 `.rddf/state/free-phase/`）。
- 遗留（非阻断，留给 change）：critic NITS 1（`deadline` 缺省 min 语义）在 change 的 `design.md` 定死；AC-A3 / AC-A7 / AC-A10 文本在 change P0 按本文 V3 / V6 / V8 修订。
- 审查为只读静态审查，未修改文件或运行构建。
