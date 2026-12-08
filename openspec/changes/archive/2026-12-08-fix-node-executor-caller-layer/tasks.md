# Tasks — `node_executor` 的 `caller_layer` 缺失修复

> TDD 5 步：**先写用例确认真失败（RED）→ 实现 → 负向对照实测变红后还原 → 门禁 → 收口**。

## Phase 0 — 前置（已完成，随本 change 落库）

- [x] **T0.1** 现场取证：确认 `node_executor.cpp:548-550` 只填 2 个字段、`caller_layer` 从不设
      （`git show 7868cf99~1:... | grep -c caller_layer` = 0 ⇒ 既有缺陷）
- [x] **T0.2** 确认失败形态：`parse_layer("")` 抛 `std::invalid_argument`
      ⇒ `tool_coordinator.cpp:703` catch ⇒ `ErrorCode::Unknown`，**在 Step 2 审批之前**
- [x] **T0.3** 确认全仓另外 5 处 `ToolCallContext` 构造都填了 `"workflow"`
- [x] **T0.4** 作者裁定取值 = `"workflow"`（见 design D2）
- [x] **T0.5** 确认 ADR-0092 B2 的守卫缺口（现行守卫走 `approval_handler_` 分支）

## Phase 1 — RED（先写用例，确认真失败）

- [x] **T1.1** 新建 `tests/test_node_executor_caller_layer.cpp`：
      `NodeExecutor` + 注入 `ToolCoordinator`（`AgentModePolicy`）+ 注册表里一个
      `ReadOnly` 且 `requires_approval_in_agent=false` 的工具
- [x] **T1.2** 用例 1：工具 handler **被调用一次** + `ok=true`（AC-2）
- [x] **T1.3** 用例 2：`tool.audit.invoked` 事件的 `meta.caller_layer == "workflow"`（AC-3）
- [x] **T1.4** 用例 3：`force_approval_always=true` 的工具 ⇒ 审批回调**被调用**；
      回调拒绝 ⇒ 工具**未执行** + `PermissionDenied`（AC-4）
- [x] **T1.5** **重新 configure**（`file(GLOB)` 不增量！）⇒ 跑新 binary ⇒ **确认红**
      （AC-1：修复前 `ok=false` / `error_code=Unknown(0)` / handler 计数 = 0）
- [x] **T1.6** 在 `tests/test_dispatch_metadata_from_registry.cpp` 补 B2 的 coordinator 分支用例
      （AC-5）—— 先确认它在修复前**红**

## Phase 2 — GREEN

- [x] **T2.1** `src/modules/executor/node_executor.cpp`：`dispatch_to_tool` 构造
      `ToolCallContext` 处补 `tool_ctx.caller_layer = "workflow";`（**生产侧单点**，design D1）
- [x] **T2.2** 注释说明**为什么是 workflow**（层模型 + 与另外 5 处调用点同口径）
      —— 避免未来维护者「顺手改成 thinking」
- [x] **T2.3** 重新 configure + 构建 ⇒ 新 binary **全绿**
- [x] **T2.4** 确认 T1.6 的 B2 coordinator 分支用例也转绿

## Phase 3 — 负向对照（判别力证明）

- [x] **T3.1** 去掉 T2.1 那一行 ⇒ **T1.2 / T1.3 / T1.4 三条同时红**（AC-6）
- [x] **T3.2** 还原 ⇒ 全绿
- [x] **T3.3** 记录实测输出（红/绿各一次）到本文件的「执行记录」段

## Phase 4 — 门禁

- [x] **T4.1** `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter`
      ⇒ **340/340**（基线 339 + 新增 binary 1 ⇒ 340；**0 failed**）
- [x] **T4.2** `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm`
      ⇒ **51/51**
- [x] **T4.3** `python3 tools/adr_lint.py` ⇒ ✓
- [x] **T4.4** `python3 tools/docs_drift_audit.py` ⇒ **0 DRIFT 0 WARNING**
- [x] **T4.5** `python3 tools/gen-improvement-index.py --check` ⇒ ✓（101 份）
- [x] **T4.6** `openspec validate --strict` ⇒ valid

## Phase 5 — 文档同步

- [x] **T5.1** `docs/adr/adr-0092-external-tool-security-defaults.md` §Verification 组 B 的 **B2 行**：
      更新「走 `approval_handler_` 分支」这个限制说明 ⇒ 两条分支都有守卫（AC-8）
- [x] **T5.2** 同文件 §背景的「路径 3」段落：补「`node_executor` 的 `caller_layer` 缺失
      已于 2026-12-08 修复」⇒ 不让下一轮又把它当未修缺陷
- [x] **T5.3** `docs/architecture/2026-12-08-pi-alignment-gap-review.md` §3.4：
      标注「已修复」+ 指向本 change（该文是「剩余任务清单」，修了就要更新）

## Phase 6 — 收口

- [x] **T6.1** critic 增量评审（`review_profile: plan, build`）⇒ BLOCKER 全闭
- [x] **T6.2** 归档：`git mv openspec/changes/2026-12-08-fix-node-executor-caller-layer
      openspec/changes/archive/`（**单目录**）+ `git add -f`
- [x] **T6.3** commit（带 `[Reverse Indicator]` 五字段）；`git add` 与 `git commit`
      **分两次调用**（commit 命令串里不带 `cd` / `&&`）
- [x] **T6.4** **push 前问用户**
- [x] **T6.5** 覆盖率口径**不动**（as-built §三.2 保持 `65.5/81 = 80.9%` / O1 60）

## 执行记录

> 填实测数据，不填「应该通过」。

### Phase 1 — RED（实测）

| 用例 | 实测结果（修复前） |
|---|---|
| `caller_layer: coordinator path really executes the tool` | `CHECK(invoked == 1)` **红**（`0 == 1`）；`result.ok == true` **红**（`false == true`） |
| `caller_layer: audit event carries caller_layer=workflow` | `result.ok == true` **红**；`REQUIRE(events.size() == 1)` **红**（`0 == 1`，`tool.audit.invoked` **根本没发**） |
| `caller_layer: coordinator path reaches the approval gate` | `CHECK(approval_calls == 1)` **红**（`0 == 1`）；`error_code == PermissionDenied` **红**（实得 `0` = `Unknown`） |
| `B2: dispatch sees registry approval metadata on the coordinator path too` | `invoked == 1` **红**；`approval_calls == 1` **红**；`invoked == 1`（拒绝后）**红** |

⇒ RED 汇总：`test_node_executor_caller_layer` **3/3 红**（11 断言中 7 红）；
`test_dispatch_metadata_from_registry` **5 例中 1 红**（既有 4 例仍全绿 ⇒ 无误伤）。

### Phase 2 — GREEN（实测）

`src/modules/executor/node_executor.cpp` 补 `tool_ctx.caller_layer = "workflow";` ⇒
- `test_node_executor_caller_layer`：**All tests passed (13 assertions in 3 test cases)**
  （⇒ critic 提出 N2 后**新增用例 4** ⇒ 最终 **19 assertions in 4 test cases**）
- `test_dispatch_metadata_from_registry`：**All tests passed (17 assertions in 5 test cases)**

⚠️ **实现期抓到 1 处测试自身缺陷**（已修）：B2 的 coordinator 分支断言最初写成
`CHECK_THROWS(...)` —— 那是 `approval_handler_` 分支的形态。coordinator 分支**返回**
`ToolResult{ok=false, error_code=PermissionDenied}` 而**不抛** ⇒ 断言改为返回值形态，
并在该处留注释说明两分支的拒绝形态不同（避免后人照抄）。

### Phase 3 — 负向对照（实测）

**负向对照 1 —— 删掉生产侧的赋值**

把 `tool_ctx.caller_layer = "workflow";` **注释掉** ⇒
- `test_node_executor_caller_layer`：**3/3 红**（11 断言中 7 红）
- `test_dispatch_metadata_from_registry`：**5 例中 1 红**（新 B2 coordinator 用例；既有 4 例仍绿）

⇒ **守卫有判别力**（不是恒绿断言）。还原该行 ⇒ 两文件全绿；
`grep -rn NEGCTRL src/ tests/` = **0**（无残留）。

⚠️ **负向对照第 1 次做错了**：首次编辑时误留了生效的那一行、只注释了重复行 ⇒ 实测「全绿」
⇒ 说明负向对照**必须自己确认改动真的生效**（本例靠 `grep -n caller_layer` 复核），
不能只看测试结果。

**负向对照 2 —— 消费侧默认化（critic 要求的 D1 不变量守卫）**

临时把 `parse_layer` 改成「空串 ⇒ 返回 `Workflow`」⇒
- `test_node_executor_caller_layer` 的**用例 4**（`empty caller_layer still fails closed`）**红**
  （`ok` 变 true / `error_code` 变 nullopt）
- `test_layer_profile`（既有守卫）**红**

⇒ 证明「修复在生产侧、不是消费侧默认化」这条不变量**有守卫**。还原 ⇒ 全绿；
`grep -rn NEGCTRL src/ tests/` = **0**。

### Phase 4 — 门禁（实测）

| 项 | 实测 |
|---|---|
| 根 scope `-LE must_realllm -j2 -E test_skill_interpreter` | **340/340**（基线 339 + 新增 binary 1） |
| examples 子 scope `-LE must_realllm` | **51/51** |
| `tools/adr_lint.py` | ✓ |
| `tools/docs_drift_audit.py` | **0 DRIFT 0 WARNING** |
| `tools/gen-improvement-index.py --check` | ✓（101 份） |
| `openspec validate --strict` | valid |

### Phase 5 — 文档同步（实测）

- `docs/adr/adr-0092-external-tool-security-defaults.md`：
  - §Verification 组 B 的 **B2 行** ⇒ 补「两条分支都有守卫」的说明；
  - §D3 的「现状订正」⇒ **订正上一条已过期的断言**（「命令侧仍现造元数据、
    `node_executor` 仍现造元数据」—— `7868cf99` 已把两侧都改成真查注册表），
    并把「路径 3 不成立」的**理由**从「元数据丢失」换成**真实剩余的缺口**：
    **裸 `ToolCoordinator` 没有 exposure 分支**（`tool_coordinator.h:75-77` vs
    `coordinator_backend.cpp:106-111`）⇒ `kModelOnly` 的 MCP 工具在路径 3 上不 fail-closed
    （守卫：`test_mcp_tool_registry.cpp` 的 `MCP governance boundary`）。
- `docs/architecture/2026-12-08-pi-alignment-gap-review.md` §3.4 ⇒ 标注「已修复」+ 指向本 change。
  ⚠️ critic 指出「正文仍用现在时描述缺陷」⇒ 已在正文加**「（修复前）」**限定
  （保留原文以便追溯当时的事实）。

### Phase 6 — critic 增量评审（2026-12-08）

**结论**：`APPROVE_WITH_CONDITIONS` / `mergeable: yes` / `scope_exceeded: false` / **0 BLOCKER**
+ 4 SHOULD_FIX + 4 NITS。

critic 独立核验过：`layer_profile.cpp` 矩阵、`tool_coordinator.cpp` Step 1/2、
`approval_handler.cpp` 审批门形态、`registry.cpp` 注册期校验、`node_executor.cpp` 三分支、
`execution_policy.h` 默认值、ADR-0004 §8 / ADR-0031 / ADR-0092 契约面、`7868cf99` 的历史版本。

**4 条 SHOULD_FIX —— 当批全处置**：

| # | finding | 处置 |
|---|---|---|
| S1 | `proposal.md` AC-7 与 `tasks.md` T4.1 写 `339/339`，与执行记录的 `340/340` 自相矛盾 ⇒ verifier 照字面核验会判失败 | 两处都改成 **340/340**（基线 339 + 新增 binary 1），并注明 0 failed |
| S2 | ADR-0092「同批修的另一个独立既有缺陷」**事实不成立**（`7868cf99` 没修 `caller_layer`，grep = 0）⇒ 读者会误以为 `7868cf99` 已修 | 改成「**本批（2026-12-08）另修**一个独立既有缺陷」+ 附上 `git show 7868cf99:… \| grep -c caller_layer` = 0 的取证 |
| S3 | design D7「唯一会变的行为」缺核验：`tool_ctx` 在**三分支之前**构造 ⇒ `approval_handler_` / D6 fallback 分支**也**拿到新值 | 补 **D7.1**：列出核验范围与结果（`AgentModePolicy` / `FailClosedReadonlyPolicy` 的 `ctx` 形参未用；`pdk/`、`examples/` 零读取） |
| S4 | design D2 未记录 `min_layer` / `allowed_layers` 在**调用期不生效** ⇒ 读者会误以为「层检查 + min_layer 会挡住不兼容的层」 | 补 **D2.1**：列出三个字段只在注册期校验 / preview 展示；并指向 ADR-0031 §8 的 deferred 状态 |

**4 条 NITS —— 当批全处置**：

| # | finding | 处置 |
|---|---|---|
| N1 | `REQUIRE(events.size() == 1)` 严格相等 ⇒ 将来嵌套/重试多发一条会**假红** | 改成 `>= 1` + 取 `events[0]` + 注释说明「本用例断言的是值，不是条数」 |
| N2 | spec 的「错误信息 MUST 点名 `caller_layer`」无断言 | **新增用例 4**（`empty caller_layer still fails closed`）：直接经 `ToolCoordinator` 走空 `caller_layer` ⇒ 断言 `ok=false` / `error_code=Unknown` / 工具未执行 / `meta["error_message"]` 含 `caller_layer`；并补**负向对照 2**（消费侧默认化 ⇒ 该用例 + `test_layer_profile` 同时红） |
| N3 | gap-review §3.4 正文仍用现在时描述缺陷 | 正文加「**（修复前）**」限定，保留原文可追溯 |
| N4 | design 无显式回滚路径 | 补 **D8 回滚路径**：删那一行即回到实测过的负向对照状态；并注明回滚后 MUST 同步改回 ADR-0092 的 B2 行 |

⇒ 处置后守卫强度：**4 cases / 19 断言**（原 3/13），并新增第 2 条负向对照。

