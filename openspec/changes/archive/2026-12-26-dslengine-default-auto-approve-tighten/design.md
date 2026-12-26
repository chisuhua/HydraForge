# dslengine-default-auto-approve-tighten — Design

- **change**: `dslengine-default-auto-approve-tighten`（ADR-0097 V4 范围外残余：全局 `DSLEngine` 默认 auto-approve 收紧）
- **日期**: 2026-12-25
- **角色**: builder（rdd-builder P1）
- **上游**: `.rddf/improvements/dslengine-default-auto-approve-tighten.md`（5 段 + metis 结论；**P0 收敛记录**见 `proposal.md` 文末）
- **架构依据**: [ADR-0098](../../docs/adr/adr-0098-global-approval-default-tighten.md)（✅ 2026-12-25，D1–D6 / V1–V7）· [ADR-0092](../../docs/adr/adr-0092-external-tool-security-defaults.md)（D6 不得出现第三处审批判据）· [ADR-0097](../../docs/adr/adr-0097-subengine-capability-approval-audit.md)（D3 默认安全 / V4 括注登记的残余）· [ADR-0023 v1.1](../../docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md)（canonical `meta.error_code`）· [ADR-0031](../../docs/adr/adr-0031-execution-policy.md)（`ToolCoordinator` 优先路径）
- **下游**: ADR-0099（`loop-parent-policy-propagation-channel`，A）**依赖本 change 先落地**（ADR-0099 D3 / D8：若 ADR-0098 未落地 ⇒ 本 ADR 不得实施）

## 1. 目标与范围

把全局 `DSLEngine` 的默认审批面从「装配测试夹具 `make_test_auto_callback(true)` ⇒ 自动批准」收紧为「**默认无审批通道 ⇒ fail-closed**」，并交付**唯一**的代码层显式 opt-in API。

本 change 实现 ADR-0098 D1–D6（= AC-B1..AC-B9）。**不做**：A（父策略传播通道）；宿主工具转发开放（ADR-0097 D4 另立 ADR）；区分「拒绝 / 超时 / 不可答复」三种 callback 结果（登记为残余）；硬超时 / watchdog；回填 ADR-0098 的「关联 change」指针（`docs/adr/**` 属 architect 写集）。

## 2. 现状（as-built，2026-12-25）

- **两处全局默认装测试夹具**：`src/core/engine.cpp:110-114`（构造器）与 `:471-477`（`set_execution_policy`）都写 `make_test_auto_callback(true)` ⇒ 非测试路径下需审批调用被**自动放行**。`set_execution_policy` **仓内零调用者**（公开成员函数 ⇒ 外部兼容成本未知 ⇒ 保留、不删）。
- **审批面当前给不出归因**：`IApprovalHandler::process_request`（`include/agenticdsl/policy/iapproval_handler.h:37-39`）返回 **裸 `bool`**；`ApprovalHandler::process_request`（`src/common/policy/approval_handler.cpp:34-…`）四步判定：Step1 `should_execute=false` → `false`；Step2 `can_skip` → `true`；Step3 `requires_approval=false` → `true`；Step4 需审批 ⇒ `!callback_` → `false`（`:57-59`），否则调 callback 并返回其返回值。⇒ **「无 transport」与「callback 明确拒绝」被压成同一个 `false`** ⇒ 执行器无法区分。
- **宿主路径拒绝不产出错误码**：`NodeExecutor::deny_tool_call`（`src/modules/executor/node_executor.cpp:1088-1097`）在 `!subengine_ctx_`（宿主路径）时抛**裸 `std::runtime_error`** ⇒ `ExecutionResult.error_code` 仍为 `nullopt` ⇒ 既不满足 ADR-0023 v1.1 的 canonical 码，也**默认可重试**。
- **子引擎路径已是 typed**：`node_executor.cpp:865/872/961/1115/1126` 抛 `ToolCallDeniedError`（`node_executor.h:58-66`，携带 `DenialReason`）⇒ `ExecutionSession` 以 `dynamic_cast<const ToolCallDeniedError*>` 分类 ⇒ 错误码由 `map_denial_to_error_code`（`src/core/types/tool_result.h:266-281`）**单点**决定。⇒ 宿主路径只是**没跟上**。
- **`DenialReason` 缺 `denied_by_policy`**：现有 9 值（`tool_result.h:228-247`）无「策略判定拒绝」这一档；`denied_by_approval` 的注释已写「父拒绝 / 审批回调拒绝」⇒ 语义被两用。
- **过期文本 4 处**（ADR-0098 D6 点名）：`src/core/engine.h:199-206` 与 `src/core/engine.cpp:479-481` 仍写「全局默认不动 / auto-approve 保持原样」；`tests/test_subengine_security_defaults.cpp:80-92` 仍断言「global DSLEngine default auto-approve still works」；`:211-214` 仍要求非测试面「基线 == 2」。
- **实测基线**：`make_test_auto_callback` 调用点 = `src/core/engine.cpp:113` 与 `:475`（共 2 处，其余为定义处 `src/common/policy/approval_callbacks.{h,cpp}`）；`uncensored|auto_approve` 在 `src/`·`pdk/`·`include/` 命中 **0**；全仓 `AUTO_APPROVE` 命中 **6**（全部为 improvement / 审稿记录 / ADR 正文里的散文 ⇒ **全仓口径不可满足**，见 D4）；`ctest --test-dir build-test -N` = **411**、`-LE must_realllm` = **397**。

## 3. 架构决策

### D1 — 默认形态：保留 handler，仅把**默认 callback 置空**（ADR-0098 D1）

- 构造器与 `set_execution_policy` **两处**都改：默认 callback = 空（`ApprovalCallback{}`），默认 policy 仍 `PolicyFactory::create(PolicyMode::Agent)`，`approval_handler_` **仍创建**（保留 `should_execute`（Plan 模式）与策略判定语义）⇒ **仅第四步**由「自动批准」变为「无通道 ⇒ 拒绝」。
- 放行面变化**仅限**「需要审批且原 callback 会批准」的那一类调用；其余逐项不变（真值表 = ADR-0098 D1 表，V1 的判别力来源）。
- **不改**默认 policy 语义、不改 `FailClosedReadonlyPolicy`、不改 `PolicyMode::Yolo` 语义（Yolo 不是审批 opt-in，保留 `force_approval_always` floor）；**不改** `ApprovalHandler` 的全局默认构造语义 —— 收口在 `DSLEngine` 构造点。
- `set_execution_policy` **保留**（公开成员函数，外部消费者未知 ⇒ 删/失败化属独立 breaking 决策）。

### D2 — 归因由**结构化 outcome** 提供；宿主拒绝走 typed 错误信封（ADR-0098 D2）

- **类型**（新增，落在发布头 `include/agenticdsl/policy/approval_types.h` 旁）：
  ```cpp
  enum class ApprovalOutcome {
    approved,            // 放行
    denied_by_policy,    // 策略判定拒绝
    no_transport,        // 无可答复 transport（callback 缺失）
    denied_by_approval,  // callback 明确拒绝 / 超时 / 不可答复
  };
  ```
- **接口**：`IApprovalHandler::process_request` 返回类型 `bool` ⇒ `ApprovalOutcome`。`ApprovalHandler::process_request` 的四步判定改为返回 outcome：
  - Step1 `!should_execute` ⇒ `denied_by_policy`
  - Step2 `can_skip` ⇒ `approved`｜Step3 `!requires_approval` ⇒ `approved`
  - Step4 需审批：`!callback_` ⇒ `no_transport`；callback 返回 `true` ⇒ `approved`；`false` ⇒ `denied_by_approval`
- **兼容**：既有 bool 实现由**适配器**映射（`true ⇒ approved`；`false ⇒ denied_by_approval`，**不放行**）⇒ 过渡期只有一个权威 outcome 来源。
- **不重算 policy**：`NodeExecutor` 只消费 outcome ⇒ 不出现 ADR-0092 D6 禁止的第三处判据。
- **子引擎既有真值表优先**（逐字不变）：`deny_without_parent_policy ⇒ no_transport`、`!has_transport ⇒ no_transport`、`!has_policy ⇒ no_policy`（`node_executor.cpp:934-943`）；三格都不命中时改用 outcome 映射。
- **枚举 additive**：`DenialReason` 增 `denied_by_policy`，**追加在枚举末尾**（既有数值不变）⇒ `map_denial_to_error_code` ⇒ `PermissionDenied`、`is_retryable` ⇒ `false`；`PDK_CONTRACT_DEPS` 17 头清单不变。
- **typed 信封**：`deny_tool_call` 的**宿主路径**从裸 `std::runtime_error` 改为 `ToolCallDeniedError`（`not_registered` 仍抛 `ToolNotRegisteredError`，`ExecutionSession` 的既有 `dynamic_cast` 兼容不变）⇒ `ExecutionResult.error_code == PermissionDenied`。
- ⚠ **`is_retryable` 翻转是预期迁移**：`nullopt`（`!success` ⇒ 可重试）→ `PermissionDenied`（不可重试）⇒ 依赖「可重试」的既有断言逐条登记进迁移清单。
- ⚠ **条件安装 SDK 头下是源码破坏性变更**：`include/agenticdsl/pdk/cross_cutting/icross_cutting_pattern.h:17,38` 公开持有 `IApprovalHandler*` ⇒ `AGENTICDSL_INSTALL_SDK=ON` 会安装该头；仓内 `bool ... override` 桩与 `tool_coordinator.cpp:759` / `mutation_governor.cpp:164` / `node_executor.cpp:981` 调用点逐条适配。
- **本期残余**：拒绝 / 超时 / 不可答复**不区分**（一律 `denied_by_approval`）⇒ 登记为残余，不得写成已由 D2 覆盖。

### D3 — 唯一显式 opt-in 与组合规则（ADR-0098 D3）

- 宿主直接 handler 路径的唯一 transport 注入 API = `DSLEngine::set_approval_callback(ApprovalCallback)`（返回 `bool`：false = 拒绝且不改状态）。
- **唯一性的准确口径**：`set_tool_coordinator`（`ToolCoordinator` 路径，优先级更高）与子引擎契约 `apply_subengine_contract(contract.transport)` **不算**「第二个直接 handler 入口」⇒ 守卫口径必须写清这一点。
- 引擎侧**另存显式 callback 副本**（非发布面私有位）：`set_execution_policy` 重建 handler 时回填 ⇒ **不扩 `IApprovalHandler` 抽象接口**。
- 组合规则：① 契约绑定引擎（`subengine_ctx_` 非空）上调用宿主 setter / `set_execution_policy` ⇒ 失败且不改状态（`set_execution_policy` 抛 `std::logic_error`，保持 `void` 签名不引入无谓 ABI 破坏）；② `set_execution_policy` 在已有显式 callback 时**保持**该 callback；③ 重复注入 = 覆盖；注入空 callback = 重置为「无通道」；④ 只允许在**无在途 `run()`** 时修改（载体：`set_approval_callback` 返回 false / `set_execution_policy` 抛 `std::logic_error`）。

### D4 — 逃生口禁令与守卫口径（ADR-0098 D4，自洽版）

- 不得以「保持既有测试绿」为名新增任何自动批准开关 / 豁免机制；不得新增 env / 配置文件 / CLI flag / 全局豁免名单 / per-tool 白名单。
- `make_test_auto_callback` 的**定义**保留在 `src/common/policy/approval_callbacks.*`，但**非测试面调用点归零** ⇒ 守卫按**调用点计数**写（定义处不计调用），否则与「定义仍在 src」自相矛盾。
- 守卫扫描面**只含**源代码 / env / 配置解析面（`src/`·`pdk/`·`include/`·`scripts/`·`tools/` 的解析面），**排除**文档与守卫脚本自身 ⇒ 避免「守卫 grep 命中自己」的**自匹配死判据**（实测：全仓 `AUTO_APPROVE` 命中 6，全部是散文 ⇒ 全仓口径不可满足）。

### D5 — 四段分期、可机判清单与**可执行**回滚（ADR-0098 D5）

- **四段分期**，每段独立 commit 且全量绿：① 加显式 opt-in API（**行为不变**）→ ② 迁移受影响调用点为显式注入 → ③ 切默认（callback 置空 + D2 归因/信封）→ ④ 全量回归 + examples + 真 LLM 面登记。
- **第 ② 段不是合法部署回滚点**（仍保留隐式 auto-approve 默认 ⇒ 恢复它即恢复隐式自动批准）。
- **可执行回滚**：允许「保持空默认 callback 不变，仅回滚 D2 的接口/信封实现」或「禁用 opt-in」这类**同等或更严格**的回滚；**禁止**任何恢复隐式 auto-callback 的 revert。
- **回滚演练**（V7）：实际执行一次允许的回滚（或禁用 opt-in）+ 重跑默认负向测试 ⇒ 证明回滚制品**没有**恢复隐式自动批准；**若无法演练 ⇒ 不得把回滚章写成已具备路径**。
- **清单口径**（四类构造点全覆盖）：`from_markdown` / `from_file` / 默认构造 / vector 构造 ⇒ 条目用「**文件 + 稳定符号或测试名 + 处置 + 登记日期 + 运行时证据**」（行号只作生成信息）；清单分三类：① 受影响调用点 ② 显式注入点（`ToolCoordinator` 等，**不在影响面**）③ 不受影响但须登记。
- **ctest 判据**：比较**排序后的测试名集合** + exit code（**禁止**用新增测试数掩盖删除旧测试）；总数 ≥ **411**、有效 PASS ≥ **397**。

### D6 — 不改动的面与必须同步的过期文本（ADR-0098 D6）

- **不改**：`ToolCoordinator` 语义、`FailClosedReadonlyPolicy`、`PolicyMode::Yolo` 语义、`ApprovalHandler` 的全局默认构造语义；**不触碰** ADR-0097 的子引擎契约面（`apply_subengine_contract` 仍以契约自带 policy+transport 重建 handler ⇒ 子引擎路径行为不变）。
- **必须同步的过期文本**（随本 change 更新，不静默删除）：`src/core/engine.h:199-206`、`src/core/engine.cpp:479-481`、`tests/test_subengine_security_defaults.cpp:80-92`、`:211-214`。
- **发布面**：`IApprovalHandler` 不在 PDK 三清单 ⇒ 17 头清单不变；但 SDK 条件安装路径下为源码破坏性变更（D2）⇒ 出 `.rddf/reviews/<change>-abi.md` 如实判定。

## 4. 风险与回滚

- **风险**：① **误伤** —— 放行面与错误码都可能变 ⇒ AC-B1 正反例 + D1 真值表逐项；② **`is_retryable` 翻转** —— 依赖「可重试」的既有断言须逐条登记；③ **SDK 条件安装路径源码破坏** —— `icross_cutting_pattern.h` 的实现方须适配；④ **迁移噪音** —— 清单须区分「ToolCoordinator 显式注入点」与「直接构造 `DSLEngine` 的受影响用例」；⑤ **不可 bisect** —— 一次性切默认会产生中间红态 ⇒ 四段分期；⑥ **静默改断言** —— 迁移期最易滑向「改断言让它绿」⇒ 禁止清单 + 登记日期；⑦ **真 LLM 面** —— CI 主动跳过 ≠ 通过 ⇒ AC-B9 逐条登记。
- **回滚**：只能退到**同等或更严格**（保留空默认 callback + 只回滚 D2 实现 / 禁用 opt-in）；**禁止**任何恢复隐式 auto-callback 的 revert；第 ② 段仅供历史 bisect 辅助，**不是**合法部署回滚点。

## 5. 测试落点

| AC | 载体 |
|---|---|
| AC-B1 / AC-B2 / AC-B3 | `tests/test_default_approval_surface.cpp`（**新**，core 树 ctest）：路径矩阵（构造器 + `set_execution_policy` 各一遍）+ 归因三值 + wire code 两条投影 + 消融对照 + 唯一 opt-in 与组合规则 |
| AC-B4 / AC-B7 | `scripts/check-no-auto-approve.sh`（**新**，守卫脚本；扫描面白名单 + 排除自身）+ 对应的 ctest 用例（`tests/test_default_approval_surface.cpp` 内嵌一条守卫断言） |
| AC-B5 | `openspec/changes/dslengine-default-auto-approve-tighten/migration-manifest.md`（**新**）+ 验收报告 `.rddf/reviews/dslengine-default-auto-approve-tighten-verify.md` |
| AC-B6 | `examples/` 逐个运行 exit 0（`examples/pdk_chat_demo` 的 `ToolCoordinator` 路径 PASS） |
| AC-B8 | 验收报告的回滚演练节（命令 + 输出 + 恢复后 `git diff` 干净） |
| AC-B9 | 验收报告的真 LLM 面登记表（`passed` / `environment_blocked` / `not_run` + 命令 + 证据） |
| ABI 判定 | `.rddf/reviews/dslengine-default-auto-approve-tighten-abi.md` |

## 6. 执行位置偏离（P2，如实记录）

- **P1.5 判定**：`mode=worktree`（`files=19>2 AND tasks=9>3`，`phase1_5_deps.sh` 机械判定）。
- **实际执行**：改在**主仓分支** `openspec/dslengine-default-auto-approve-tighten` 上完成（worktree 已由 P2 建出并移除）。
- **原因（实测）**：worktree 是**冷目录** ⇒ 需重编 243 个测试二进制 + 每二进制一份 amalgamated Catch2（实测 45 个 `.o` / 12 分钟 ⇒ 全量数小时）；主仓 `build-test` 已是**热目录** ⇒ 增量构建只重编受影响的 `.cpp` + 重链。
- **不变的部分**：分支名、实现提交、ADR-0098 D5 的四段分期与「每段独立 commit 且全量绿」、P3 归档契约（分支合入默认分支 + `openspec archive`）**均不变**。
- **记账**：`builder-handoff.json::execution_mode_decision` 已写入 `implemented_in` + `deviation` + `deviation_at`（不覆盖 P1.5 的原始判定与理由）。
