# 审稿报告 — `2026-12-08-adr-0092-group-b-implementation`

- **对象**：ADR-0092 组 B 的 B1 / B2 / B7 实施
- **评审者**：critic（subagent，只读）
- **轮次**：第 1 轮 REJECT → 修正 → 第 2 轮复审 REJECT（1 项残留）→ 修正 → 收口
- **日期**：2026-12-08
- **最终状态**：BLOCKER 全闭；SHOULD_FIX / NITS 全处置

## 第 1 轮（`ses_dab14b78effe5lLdXoaqXYm004`）：REJECT / mergeable: no

### BLOCKER-1（已闭合）— 命令侧未**真**从注册表取元数据

四份权威文本（spec Requirement 1 / AC-1 / ADR B1 / 裁定文档 §三）都写「MUST 来自
`IToolRegistry`」，而首版实现是调用 `session_*_metadata()` **现造**一份：

- 不来自 `IToolRegistry`；
- 仍是「调用点构造」；
- 「查不到即拒」**完全没实现**（工具未注册时，命令仍用这份 meta 走完判定，直到
  `ToolCoordinator::execute` 的 `call_tool` 才失败）—— 正是 ADR §背景 要消灭的「静默失效」。

**修法（改实现，不改文本）**：
- `command_globals` 加 `g_command_tool_registry` + `lookup_tool_metadata(name)`
  （真遍历 `list_metadata()`，未命中返回 `nullopt`）；
- 三个命令改为 `lookup_tool_metadata(...)`，**查不到 ⇒ 返回可读 error 并拒绝**；
- `main.cpp` 在 `register_session_*_tool(...)` **之后**注入句柄；
- 新增守卫 `B1: command-side refuses when the tool is not in the registry` +
  `B1: branch/clone also refuse when the tool is not in the registry`。

### BLOCKER-2（spec 侧已闭合）— Scenario 声称 coordinator 路径可验

spec 的 Scenario GIVEN 写「注入 coordinator」，但该分支因**既有**的 `caller_layer` 缺失
（`dispatch_to_tool` 从不设 `tool_ctx.caller_layer`；`ToolCoordinator` 的 `parse_layer("")`
抛 ⇒ layer check 先返回）**到不了审批判定** ⇒ 两个 THEN 是假命题。

**修法**：GIVEN 改为「注入 `approval_handler`」+ 加「路径限定」注（说明既有缺陷另立项）；
底层 `caller_layer` 问题登记在 proposal 的「实施中发现的既有缺陷」表，不在本 change 修。

### SHOULD_FIX（4，全处置）

| # | 问题 | 处置 |
|---|---|---|
| S1 | `FailClosedReadonlyPolicy::request_approval` 的注释声称「恒 true callback 也不放行」，但 `ApprovalHandler` **不调** `request_approval` ⇒ 该不变量为假 | 注释改为**真实保证边界**（需 callback 为空 + `ApprovalHandler` 的 `!callback_` 防御），并写「复用 MUST 保证 callback 为空」 |
| S2 | 真实 category 让 `AgentModePolicy::can_skip` 对 ReadOnly 命中 ⇒ 引擎默认路径上 ReadOnly **不再经审批回调**（行为翻转），未登记 | proposal 新增「生产路径的行为翻转」段（D1.1 授权 + 守卫覆盖说明） |
| S3 | `get_layer` 读 `meta.min_layer`，该字段**无默认初始化** ⇒ 读未定义值 | 改返回常量 `Workflow`（与 agent/plan/yolo 同形） |
| S4 | ADR 的 B1/B2 已标 ✅ 但「现状：现造 meta」注原样留着 ⇒ 条目内自相矛盾 | 删掉过期「现状」注 |

## 第 2 轮复审（`ses_daaff380cffeHD6prhSNxoc9h6`）：REJECT / mergeable: no

- **BLOCKER-1 已闭合**（逐条核过：真遍历、查不到即拒、注入顺序、守卫断言三要素）。
- **BLOCKER-2 的 AC 侧未闭合**：spec 改了，但 `proposal.md` 的 **AC-2 仍写「有 coordinator」**
  ⇒ 改 AC-2 为「注入 `approval_handler`」+ 注明判别力理由（coordinator 分支的 `CHECK_THROWS`
  会被 layer check 平凡满足，判别力为零）。
- **4 条 SHOULD_FIX**：design D5 第 4 步（仍写「用注册时那份 meta」）、design D2 的
  `get_layer` 行、tasks 的 T4.1/T4.2（仍写被否决的写法）、ADR 的过期注 —— 全部改正。
- **2 条 NITS**：补 `branch`/`clone` 的「查不到即拒」用例；O(n) 拷贝已在 design D1 记录。

### critic 提出的「判别力回退实验」→ 实测结果（重要）

critic 推测：把 `dispatch_to_tool` 改回「现造 meta」后，B2 用例**仍会全绿**
（因为现造 meta 的 `requires_approval_in_agent` 默认 `true` ⇒ 也会被拒），
即该守卫无判别力。

**实测（做了）**：

| 版本 | 回退到现造 meta 后 |
|---|---|
| 首版 B2 用例（只有 floor 工具） | **仍绿** ⇒ critic 的推测**成立**：该用例无判别力 |
| 补强后（加 `ReadOnly + requires_approval_in_agent=false` 工具，断言**放行**） | **2 cases / 4 断言红** ⇒ 有判别力 |

⇒ 已按此补强 B2 用例，并在 spec 的 Scenario 下写明判别力来源（不再声称「已由守卫证明」
而无法区分前后代码）。

## 处置的完整性

| 类别 | 数量 | 状态 |
|---|---|---|
| BLOCKER | 2（第 1 轮）+ 1（第 2 轮的 AC 侧残留） | 全闭合 |
| SHOULD_FIX | 4 + 4 | 全处置 |
| NITS | 2 | 全处置 |

## 最终门禁（实跑）

| 项 | 结果 |
|---|---|
| `test_session_tree_commands` | 18 cases / 87 断言 PASS |
| `test_dispatch_metadata_from_registry` | 4 cases / 10 断言 PASS |
| `test_fail_closed_readonly_policy` | 7 cases / 19 断言 PASS |
| 根 `ctest -LE must_realllm -j2 -E test_skill_interpreter` | 339/339 PASS |
| examples `ctest -LE must_realllm` | 51/51 PASS |
| `openspec validate --strict` | valid |
| `adr_lint` / `docs_drift_audit` / `gen-improvement-index --check` | ✓ / 0-0 / ✓ |

## 仍登记不修（本 change 范围外）

| 项 | 说明 |
|---|---|
| `dispatch_to_tool` 不设 `tool_ctx.caller_layer` | 既有缺陷 ⇒ DSL 路径的 coordinator 分支恒失败于 layer check。已登记，另立项 |
| stream 分支缺 `kHidden` 闸口（`node_executor.cpp:267-276`） | 既有，ADR-0092 §后果 8 已登记 |
| `approval_handler.h:48-49` 注释顺序与实现相反 | 既有，ADR 裁定文档 §四已登记 |
| B6（ADR §D3 的 6 项取代 + 1 项登记） | 属 4.3 change 的文档面，本轮未核 |
