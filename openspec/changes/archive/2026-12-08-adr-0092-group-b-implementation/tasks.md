# Tasks — ADR-0092 组 B 的实施（B1 / B2 / B7）

TDD 5 步：**RED（写用例并确认真失败）→ GREEN → REFACTOR → 验证 → 负向对照**。

## T1 `ToolCategory` fail-safe 默认（D6 MUST）

- [x] **T1.1** `execution_policy.h:87` 的 `ToolCategory category;` 改为
      `ToolCategory category = ToolCategory::Execute;`（默认不放行）。
- [x] **T1.2** 全量构建零 error（核对聚合初始化不受影响）。

## T2 `FailClosedReadOnlyPolicy`（B7 的落地形态）

- [x] **T2.1 RED**：新建 `tests/test_fail_closed_readonly_policy.cpp`，逐格断言
      `is_internal_readonly` 的等价行为（row 1–5 各 ≥1 断言）；此时类不存在 ⇒ 编译失败（RED）。
- [x] **T2.2 GREEN**：在 `src/common/policy/` 新增该 policy（实现 `IExecutionPolicy` 五方法），
      注册进 `CMakeLists.txt`。
- [x] **T2.3 验证**：`ctest -R test_fail_closed_readonly_policy` 全绿。

## T3 `node_executor` 查注册表 + 接 D6（B2 + B7）

- [x] **T3.1 RED**：在 `tests/test_executor.cpp`（或新文件）加用例：
      一个 `force_approval_always = true` 的 `kDirect` 工具走 `tool_call` 节点 ⇒
      **有 coordinator 时被审批门拦住**（当前因 meta 现造而不会被拦 ⇒ 应该先红）。
- [x] **T3.2 GREEN**：`dispatch_to_tool` 改：
      - meta 从 `tool_registry_.list_metadata()` 按名取；查不到 ⇒ 拒绝（可读原因）；
      - 无 coordinator / 无 approval_handler 时，用 `FailClosedReadOnlyPolicy` +
        `ApprovalHandler` 判定（不写 if/else 判据）。
- [x] **T3.3 验证**：新用例绿 + `test_executor` / `test_stream_runtime` /
      `test_engine_bus_integration` / `test_dsl_engine_ctx_bridge` / `test_yield_node` 零回归。

## T4 命令侧传注册元数据（B1）

- [x] **T4.1 RED**：加用例——工具**不在注册表**时，命令路径应拒绝并给可读 error
      （当前会用现造 meta 继续走判定，直到 `call_tool` 才失败 ⇒ 先红）。
- [x] **T4.2 GREEN**：`command_globals` 加 `g_command_tool_registry` + `lookup_tool_metadata()`；
      三个命令真查 `list_metadata()`，查不到 ⇒ 返回 error 并拒绝。注册与查表共用
      `session_*_metadata()` 单一真源。
- [x] **T4.3 验证**：既有 `/fork` `/branch` `/clone` 测试全绿 + T4.1 新用例绿。

## T5 负向对照（实测变红后还原）

- [x] **T5.1** 把某直接构造执行器用例的工具从 `ReadOnly` 改成 `WriteFile` ⇒ D6 应拒 ⇒ 红。
- [x] **T5.2** 把某工具的 `domain` 改成 `mcp:x` ⇒ 应拒 ⇒ 红。
- [x] **T5.3** 把 `is_internal_readonly` 的 `exposure != kModelOnly` 去掉 ⇒ `kModelOnly` 用例红。

## T6 门禁

- [x] **T6.1** `cmake --build build-test -j4` 零 error。
- [x] **T6.2** 根 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter` 全绿。
- [x] **T6.3** examples `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm` 全绿。
- [x] **T6.4** `openspec validate 2026-12-08-adr-0092-group-b-implementation --strict` rc=0。
- [x] **T6.5** `adr_lint` ✓；`docs_drift_audit` 0/0；`gen-improvement-index --check` ✓。

## T7 收口

- [x] **T7.1** ADR-0092 组 B 的 B1/B2/B7 勾选（附守卫路径）。
- [x] **T7.2** 增量 critic（`review_profile: plan, build`）；BLOCKER 全处置。
- [x] **T7.3** 归档 + commit（含 `[Reverse Indicator]`）；**push 前问用户**。

## 执行记录

### T1 `ToolCategory` fail-safe 默认

`execution_policy.h:87` 改为 `ToolCategory category = ToolCategory::Execute;` ——
默认**不放行**（取 `ReadOnly` 会让未填 `category` 的工具默认落进 D6 放行格）。
全量构建零错误（聚合初始化里显式给了 `category` 的被覆盖，未给的原本就是未定义行为）。

### T2 `FailClosedReadonlyPolicy`

- **RED**：`tests/test_fail_closed_readonly_policy.cpp` 先建（类不存在 ⇒ 编译失败）。
- **GREEN**：`src/common/policy/fail_closed_readonly_policy.{h,cpp}` —— 五方法实现，
  判据单一真源 `is_internal_readonly()`（逐条对应 D6 row 1/2/3/4，`kHidden` 显式落 row 5）。
  **7 cases / 19 断言 PASS**。
- **实施中抓到 1 个真缺陷**：首版 `is_internal_readonly` 只看 `category == ReadOnly`，
  漏了 `kHidden` 的排除 ⇒ `kHidden + ReadOnly` 会被放行。**由 T2 的用例当场抓红**，
  已加显式排除（ADR-0092 §后果 8 已登记 stream 分支缺 `kHidden` 闸口，本策略不替它兜底）。

### T3 `node_executor` 查注册表 + 接 D6

- **RED**：`tests/test_dispatch_metadata_from_registry.cpp` 4 用例，首版 **2 failed / 4 断言红**
  （B2 的 floor 工具没被拦、`mcp:` 工具被执行）⇒ 证明「现造 meta + 直调」的两个缺陷真实存在。
- **GREEN**：`dispatch_to_tool` 改为
  ① 从 `tool_registry_.list_metadata()` 按名取 meta，查不到 ⇒ 抛错拒绝；
  ② 无 coordinator / 无 handler 时用 `FailClosedReadonlyPolicy` + `ApprovalHandler`
     （**不写 if/else 判据**，满足 D6 的「不得成为第三处审批判据」）。
  **4 cases / 8 断言 PASS**；`test_executor` / `test_stream_runtime` /
  `test_engine_bus_integration` / `test_dsl_engine_ctx_bridge` / `test_yield_node` /
  `test_t1_t7_integration_chain` 全绿（8/8）。
- **测试入口**：`node_executor.h` 加 `dispatch_to_tool_for_test`（`src/` 内部头，非
  `include/agenticdsl/` 契约面）⇒ 不动 PDK 契约、不触双仓同步。

### T4 命令侧传注册元数据（B1）

- 三个 `register_session_*_tool` 各抽出 `session_*_metadata()` 作为**单一真源**；
  命令 handler 改为复用同一份（不再现造残缺 meta）。
- 守卫：`test_session_tree_commands` / `test_command_help` / `test_command_compact`
  / `test_pdk_chat_demo_session_tree_cli_flags` 全绿（8/8）。

### T5 负向对照（逐条实测变红后还原；`src/` 最终零残留）

| 突变 | 实测 |
|---|---|
| `is_internal_readonly` 恒 `true`（任意 category 放行） | policy **5 断言红** + dispatch **2 断言红** |
| 去掉 `mcp:` 判据 | policy **3 断言红** + dispatch **2 断言红** |
| 去掉 `kModelOnly` 判据 | policy **2 断言红** |

### T6 门禁（实测）

| 门 | 结果 |
|---|---|
| `cmake --build build-test -j4` | 零 error |
| 根 `ctest -LE must_realllm -j2 -E test_skill_interpreter` | **339/339 PASS**（基线 337 ⇒ +2 = 本 change 的两个新测试） |
| examples `ctest -LE must_realllm` | **51/51 PASS**（与基线一致，零回归） |
| `openspec validate --strict` | valid |
| `tools/adr_lint.py` | ✓ |
| `tools/docs_drift_audit.py` | 0 DRIFT / 0 WARNING |
| `tools/gen-improvement-index.py --check` | ✓（101 份） |

### T7 收口

- ADR-0092 组 B 的 **B1/B2/B7 已勾 ✅**（含守卫路径）；抬头同步为
  「B1/B2/B3/B4/B5/B7 已成立；B6 部分/未核」。
- 增量 critic 第 1 轮 **REJECT（2 BLOCKER）** → 全部修正（见下）。

### critic 第 1 轮（REJECT / mergeable: no / 0 scope_exceeded）

| # | 问题 | 处置 |
|---|---|---|
| **BLOCKER-1** | 命令侧未**真**从注册表取元数据：spec Requirement 1 / AC-1 / ADR B1 / 裁定文档四份文本都写「MUST 来自 `IToolRegistry`」，而实现是调用 `session_*_metadata()` **现造**一份 ⇒ 三个子句里两个不成立，第三个（「查不到即拒」）完全没实现 | **改实现而非改文本**：`command_globals` 加 `g_command_tool_registry`（`main.cpp` 在注册后注入）+ `lookup_tool_metadata()`；三个命令真查 `list_metadata()`，**查不到 ⇒ 返回可读 error 并拒绝**。新增守卫 `B1: command-side refuses when the tool is not in the registry` |
| **BLOCKER-2** | spec 的 Scenario「node_executor 使用注册元数据」GIVEN 写「注入 coordinator」，但该分支因既有 `caller_layer` 缺失**恒失败于 layer check** ⇒ 两个 THEN 都是假的，AC-2 判据不可达 | spec 改为 GIVEN「注入 `approval_handler`」+ 加「路径限定」注（说明 coordinator 分支今天到不了审批判定，属既有缺陷另立项）；AC-2 判据同步 |
| S1 | `FailClosedReadonlyPolicy` 头注释声称「即便恒 true callback 也不放行」，但 `ApprovalHandler` **不调** `request_approval` ⇒ 该不变量在「policy + 非空 callback」下是假的 | 订正注释写明**真实保证边界**（需 callback 为空 + `ApprovalHandler` 的 `!callback_` 防御），并写「复用本类 MUST 保证 callback 为空」 |
| S2 | 真实 category 使 `AgentModePolicy::can_skip` 对 ReadOnly 命中 ⇒ 引擎默认路径上 ReadOnly **不再经审批回调**（行为翻转），proposal / ADR 后果都没登记 | proposal 加「生产路径的行为翻转」段（登记 + 说明是 D1.1 授权的语义 + 守卫覆盖） |
| S3 | `get_layer` 读 `meta.min_layer`，而该字段**无默认初始化** ⇒ 新代码读未定义值 | 改为返回常量 `Workflow`（与 agent/plan/yolo 三个策略同形） |
| N1 | fork_command 的「副本会过期」注释与实现不符 | 该注释随 BLOCKER-1 重写已消失 |
| N2 | 注册版 meta 的 `domain` 从 `"plugin"` 变空 | 在提交说明记录 |
| N3 | 每次 tool_call 全量拷贝 `list_metadata()` 的 O(n) 成本 | design D1 已显式接受；本轮不处理 |

### 修正后复跑（实测）

| 项 | 结果 |
|---|---|
| `test_session_tree_commands` | **17 cases / 83 断言 PASS**（含新 B1 守卫） |
| `test_fail_closed_readonly_policy` | 7 cases / 19 断言 PASS |
| `test_dispatch_metadata_from_registry` | 4 cases / 8 断言 PASS |
| 根 `ctest -LE must_realllm -j2 -E test_skill_interpreter` | **339/339 PASS** |
| examples `ctest -LE must_realllm` | **51/51 PASS** |
| `openspec validate --strict` | valid |
| `adr_lint` / `docs_drift_audit` / `gen-improvement-index --check` | ✓ / 0-0 / ✓ |

### critic 第 2 轮（复审，只验闭合）

- **BLOCKER-1 已闭合**（命令侧真查 `list_metadata()`、查不到即拒、`main.cpp` 在注册后注入、新守卫断言三要素）。
- **BLOCKER-2**：spec 侧已闭合，**AC 侧未闭合**（AC-2 仍写「有 coordinator」）⇒ 已改 AC-2 为
  「注入 `approval_handler`」+ 注明判别力理由（coordinator 分支的 `CHECK_THROWS` 会被
  layer check 平凡满足）。
- 4 条 SHOULD_FIX 全处置：design D5 第 4 步、design D2 的 `get_layer` 行、tasks 的 T4.1/T4.2、
  ADR 的 B1/B2 过期「现状」注。
- 2 条 NITS 处置：补 `branch`/`clone` 的「查不到即拒」用例；O(n) 拷贝已在 design D1 记录。

### critic 建议的判别力实验（已做，结论回填）

**做法**：把 `dispatch_to_tool` 临时改回「现造 `meta`（`category=Execute`）」后重跑
`test_dispatch_metadata_from_registry`。

| 版本 | 结果 |
|---|---|
| 首版 B2 用例（只有 floor 工具） | **仍绿** ⇒ critic 的担忧成立：该用例**无判别力**（现造 meta 的 `requires_approval_in_agent` 默认 `true` ⇒ 也会被拒） |
| 补强后（增加 `ReadOnly + requires_approval_in_agent=false` 工具，断言放行） | 回退时 **2 cases / 4 断言红** ⇒ **有判别力** |

⇒ 已在 B2 用例里写明这条判别力来源；spec 的 THEN 不再声称「已由守卫证明」而无法区分前后。

### 最终复跑（实测）

| 项 | 结果 |
|---|---|
| `test_session_tree_commands` | **18 cases / 87 断言 PASS**（含 fork/branch/clone 三条「查不到即拒」） |
| `test_dispatch_metadata_from_registry` | 4 cases / **10 断言** PASS |
| `test_fail_closed_readonly_policy` | 7 cases / 19 断言 PASS |
| 根 `ctest -LE must_realllm -j2 -E test_skill_interpreter` | **339/339 PASS** |
| examples `ctest -LE must_realllm` | **51/51 PASS** |
| `openspec validate --strict` | valid |
| `adr_lint` / `docs_drift_audit` / `gen-improvement-index --check` | ✓ / 0-0 / ✓ |

