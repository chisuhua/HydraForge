# ADR-0098 的 oracle / critic 审查记录（v1 → v2）

> **日期**：2026-12-25 ｜ **对象**：`docs/adr/adr-0098-global-approval-default-tighten.md`
> 本文件是**审查留痕**（过程日志），不进 ADR 正文（按 `prompts/build.md` §architect 产出形态契约 的正文三层分离）。
> 预算：architect 行 = oracle 1 轮 + critic 1 轮；BLOCKER 允许 1 次复审（只验闭合）。

## 一、oracle 第 1 轮（REJECT）— 4 BLOCKER

审查者：oracle `ses_d53b08a34ffeaR1HWWC402bmoD`（只读，`审查域: 其他审查`）。判定：**REJECT（BLOCKER）**，命中：关键归因契约未决却写成已决 / D3 的备选方案与「唯一性」取舍不成立 / D4/V4 文档自相矛盾 / D5 缺少可执行回滚路径。

| # | BLOCKER | 要点 | v2 处置 |
|---|---|---|---|
| B1 | D2 归因信息在 `bool` 接口中不存在 | `NodeExecutor` 只持 `IApprovalHandler`（接口仅返回 `bool`，`iapproval_handler.h:25-39`），callback 是 `ApprovalHandler` 私有成员 ⇒ 执行器无法区分 Plan 策略拒绝 / 无 policy / 无 transport / callback 拒绝；「handler 无 callback + false ⇒ no_transport」会误归因；非空 callback 也不等于可答复（`make_event_bus_callback` 发事件即 `return true`） | D2 改为 `process_request` 返回**结构化 outcome**（approved / denied_by_policy / no_transport / denied_by_approval）；执行器只消费 outcome、不重算 policy（避免 ADR-0092 D6 第三处判据）；既有 bool 实现由适配器保守映射；拒绝/超时/不可答复三种 callback 结果粗粒度归并并**登记为残余**（不再声称非空 callback = 可答复） |
| B2 | typed 拒绝/信封路径未闭合 | 只改 `node_executor.cpp:934-945` 得不到 canonical `PermissionDenied`（宿主 `deny_tool_call` 丢 `DenialReason` 抛裸 `std::runtime_error`，`node_executor.cpp:1085-1098`；`ExecutionSession` 仅捕获 `ToolCallDeniedError` 才填 `error_code`，`execution_session.cpp:351-359`）；未登记 `DSLEngine::run` 返回 `ExecutionResult{success,error_code}`（非 `ToolResult`）两观测层；未裁 `is_retryable` 翻转；新分支与 `subengine_ctx_` 既有真值表可能冲突 | D2：宿主 `deny_tool_call` 改抛既有 `ToolCallDeniedError`；观测层分两层（V2 分层断言 + 两项消融）；`is_retryable` 翻转显式裁为预期迁移；子引擎三格优先且不改（回归 ADR-0097 T1–T26） |
| B3 | D3「唯一性」口径不成立 + 组合规则缺失 | `ToolCoordinator` 优先且有 `set_tool_coordinator`；子引擎有 `apply_subengine_contract(contract.transport)` ⇒「全局唯一」不属实；新 setter / `set_execution_policy` 与子引擎契约的组合未裁决 | D3 收窄为「宿主直接 handler 路径唯一 transport 注入 API `set_approval_callback(ApprovalCallback)`」并显式排除两入口；4 条组合规则 + 失败载体（`set_approval_callback` 返回 bool；`set_execution_policy` 抛 `std::logic_error` 且不改状态）；V3 可枚举判据 |
| B4 | 守卫/迁移/回滚自相矛盾 | D4 零命中 vs V4 允许保留定义处；`AUTO_APPROVE` 自匹配判据不可满足；V6 允许「只登记不运行」；四段分期第②段仍留隐式 auto-approve 却被 D5 禁止作回滚点且无功能回滚路径；迁移只统计 `from_markdown` | D4/V4 统一为「非测试面**调用点**计数=0（定义处不计）」；守卫扫描排除文档与守卫自身；V6 逐个运行 examples exit 0；第②段明写仅供 bisect、非合法部署回滚点；回滚改写为「保持空默认 callback 不变，仅回滚 D2 接口/信封」+ V7 回滚演练；迁移清单覆盖四类构造点 |
| — | 其他采纳项 | V1 过宽（ReadOnly 一律放行表述）；V2 只断言错误码无判别力；选项表漏 H/I；`set_execution_policy` 应保留；过期文本同步 | V1 改路径矩阵；V2 拆原因/wire code + 消融；选项表补 H/I；保留 `set_execution_policy`；D6 列必须同步的过期文本 |

## 二、oracle 复审（第 2 轮，只验闭合）— APPROVE

审查者：oracle `ses_d5373a807ffe34Dzt5U2Z9nBtz`（只读，`审查域: 其他审查`；仅验上轮 4 BLOCKER 是否闭合，不做开放审查）。

**判定: APPROVE** — B1–B4 全部闭合（逐条证据见 oracle 输出，留痕摘要）：

- B1：`process_request` 结构化 outcome（ADR:50-53）、handler 内部三分支可区分（`approval_handler.cpp:41-44,56-59,75`）、bool 适配器保守映射（ADR:52）、非空 callback ≠ 可答复并登记残余（ADR:58）。
- B2：typed 传播链 `ToolCallDeniedError` → `ExecutionSession` → `map_denial_to_error_code` → `ExecutionResult.error_code`（ADR:55-56）；两观测层分列 + 消融（ADR:133）；`is_retryable` 翻转裁定（ADR:57,119）；子引擎真值表保护（ADR:54,90,133）。
- B3：唯一性收窄 + 排除两入口（ADR:62）；4 条组合规则（ADR:64-67）；V3 可枚举（ADR:134）。
- B4：调用点=0/定义不计（ADR:73,135）；自匹配消除（ADR:74,135）；examples 逐运行（ADR:85,137）；分期与可执行回滚 + V7 演练（ADR:80-82,128,138）；迁移四类构造点 + 测试名集合 diff（ADR:83-84,136）。

### 复审非阻断备注的处置（本轮已吸收进 ADR 文本）

| # | 非阻断备注 | 处置 |
|---|---|---|
| 1 | 上游 improvement AC 文本仍为立项口径（`meta.error_code` / `AUTO_APPROVE` 自匹配 / 裸 `文件:行` / 「或登记显式注入」） | ADR 头部 AC 映射行加注「冲突时以本文 D/V 与 V1–V7 为准；上游 AC 文本收敛在 change P0」（architect 不改 `.rddf/improvements/`） |
| 2 | typed 异常与引擎层字段名应点名 `ToolCallDeniedError` / 改为引擎层 `ExecutionResult.error_code` | D2 改写（点名 `ToolCallDeniedError`，`execution_session.cpp:357` 只 dynamic_cast 该类；引擎层字段名与 D2 观测面一致） |
| 3 | D2 子引擎分支优先级去歧义 | D2 改为显式分支：`subengine_ctx_` 非空时既有三格判定序**逐字不变**（`node_executor.cpp:935-943`）；三格不命中时才用 outcome 映射（`denied_by_policy` / `denied_by_approval`）；宿主直接路径完全按 outcome 映射 |
| 4 | `IApprovalHandler` 发布面口径 + bool 适配器说明 | D2 补：PDK 三清单不变；但 `AGENTICDSL_INSTALL_SDK=ON` 安装 `include/`+部分 `src/` 头（`CMakeLists.txt:395-406`）且 `icross_cutting_pattern.h:17,38` 公开持有 `IApprovalHandler*` ⇒ 属「条件安装 SDK 头的源码破坏性变更」；既有 `bool ... override` 桩与调用点须适配；bool 适配器依托保留的 legacy bool 接口/包装器 |
| 5 | `!policy_` 归宿 / `DenialReason` 新值追加末尾 / 「归因即真相」限定 / D3 失败载体 | D2 注明 `!policy_` 宿主直接路径不可达（`engine.cpp:110,472` 保证非空）、子引擎 `no_policy` 由 `has_policy` 承担；枚举新值**追加末尾**（保数值）；处置 2 的「归因即真相」限定为「归因来源单一、执行器不猜（callback 粒度残余见 D2）」；D3 规则 1 明确失败载体 |

## 三、critic 第 1 轮（`arch` 档）— APPROVE_WITH_CONDITIONS

审查者：critic `ses_d536defefffebxYT8MY0RWP6eZ`（只读，`arch` 档）。
**判定：APPROVE_WITH_CONDITIONS ｜ `mergeable: yes` ｜ 0 BLOCKER + 3 SHOULD_FIX + 2 NITS ｜ `scope_exceeded: false`**。

BLOCKER：无。逐项核对 D1 真值表 9 行 / D2 outcome 与第三判据约束 / D3 唯一性口径收窄 / D5 411/397 基线 / D6 过期文本 / 回滚纪律 / 四类构造点，均与代码锚点一致。

SHOULD_FIX 处置（本轮已吸收进 ADR 文本；按预算规则 SHOULD_FIX 不触发复审）：

| # | finding | 处置 |
|---|---|---|
| S1 | D3 规则 4「无在途 `run()` 时修改」无失败载体；V3 缺「在途注入」用例 | D3 规则 4 补载体（在途期间：`set_approval_callback` 返回 `false` 且不改状态；`set_execution_policy` 抛 `std::logic_error` 且不改状态）；V3 补「在途 `run()` 期间注入」用例 |
| S2 | D2 称 callback 是 `ApprovalHandler` 私有成员，D3 规则 2 又要求 `set_execution_policy` 重建时保留既有 callback ⇒ 读回通道归属未裁 | D3 新增规则 5：实现通道 = **引擎侧另存显式 callback 副本**（非发布面私有位，重建时回填）；不扩 `IApprovalHandler` 抽象接口 |
| S3 | Status 行承载完整审稿轮次史（元数据头膨胀） | Status 行精简为当前状态 + 审稿记录指针；轮次史保留在本文件 |

NITS 处置：

| # | finding | 处置 |
|---|---|---|
| N1 | D1 真值表缺「无 coordinator 且无 handler（D6 fallback，`node_executor.cpp:970-991`）」行 | D1 真值表补该行（不在适用域，行为不变） |
| N2 | 「全仓 49 处」与括注分解单位不一（行命中 vs 文件数） | 统一为 grep 行命中：`src/core` 2 行、`src/common/policy` 2 行、`tests/` 29 行（11 文件）、`examples/` 16 行（5 文件） |

## 四、预算与下一步

- oracle 第 1 轮 REJECT → v2 → oracle 第 2 轮（BLOCKER 复审）APPROVE → critic 第 1 轮 APPROVE_WITH_CONDITIONS（0 BLOCKER，3 SHOULD_FIX + 2 NITS 已处置）。
- 按预算规则：0 BLOCKER ⇒ 不触发复审；critic 预算（2 轮/ADR）已用 1 轮。
- 收口：2026-12-25 用户指令「两份通过后做 Status/守卫/提交」⇒ ADR Status 由 🔍 Proposed → ✅ Approved（作者批准 + 显式覆盖 24h cooling-off），守卫同步（relationships.md / active-status.md / README 索引）后提交。
- 遗留（非阻断，留给 change）：change 立项（rdd-builder P0）后按 V1–V7 机判；提案 AC 文本按 ADR 头部声明在 P0 修订。
