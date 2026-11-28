# dsl-test-first-harness

**优先级**: 🔴 P0（Phase 1 之前的测试门） | **来源**: `docs/research/2026-11-27-dsl-agent-loop-feasibility.md`、`docs/research/2026-11-27-generate-subgraph-loop-capability.md`（实验 A-I）、`docs/research/2026-11-27-pi-capability-baseline.md`
**阶段**: pi-alignment Phase 0.7（Phase 0 决策之后、Phase 1 实施之前） | **分类**: test-infrastructure | **类型**: test-infra + guard
**主题**: 先把 DSL 运行时语义与被证伪的缺陷固化为「可自动翻转」的测试矩阵，再改实现
**Baseline items**: （无；测试基础设施）

## Status: ✅ SHIPPED (2026-11-27，Phase 0.7 测试门已建；见文末「实施记录」的验证与偏差)

## Why

### 层 1：现状缺口（可点数）

| 事实 | 证据 |
|------|------|
| 调度器/DSL 语义分散在 ~10 个文件（`test_scheduler` / `test_yield_node` / `test_system_nodes` / `test_topo_scheduler_fork_join` / `test_execute_parallel` / `test_execution_result_error_taxonomy` …），**没有统一语义矩阵**；环/END 作用域/预算/跳转缺覆盖 | `ls tests/test_*.cpp \| wc -l` = 220；无 `dsl-runtime` label |
| 环检测测试只断言「失败」，不锁定语义 | `tests/test_scheduler.cpp:325` 断言 message 含 `cycles`/`Unexecuted`/`Unmet` 三者之一 |
| `assert.on_failure` **零测试** | `grep -rn "on_failure" tests/` 只命中 `test_plan_execute_realllm.cpp`（另一语义）与 `test_scheduler.cpp`（仅泛化失败断言） |
| `generate_subgraph` **无 E2E** | `tests/test_generate_subgraph_callback.cpp` 3 cases 只验 callback；`test_executor_with_mock_provider.cpp` 只验 `call_count` |
| fixture 分散 | 22 个测试文件用到 `from_markdown`（共 63 处）；仅 `test_scheduler.cpp` 有本地 `run_dsl`/`run_dsl_raw` |
| 三个研究的关键结论只存在于一次性 driver | A–I 实验源在 `/tmp/opencode/gen_subgraph_probe*.cpp`，**不可回归** |

结果：D1/D2/`assert` 跳转/G 等缺陷一旦修复没有任何守卫；`examples/agent_loop` 坏了也没测试发现。

### 层 2：为什么必须测试先行（而不是先修再补）

1. **D1/D2/assert-jump 是语义级改动**（就绪序、END 作用域、跳转语义）。没有 RED 测试就无法证明"修好了"，也无法证明"没修坏别的"。
2. **Phase 1 的 harness turn loop 会依赖 DSL 的单趟语义与 END 作用域**。如果这些语义只存在于代码里而无测试，harness 会意外依赖偶然行为（例如"END 一定全局终止"），后续再改就变成破坏性变更。
3. **测试是 spec 的可执行版本**：`docs/specs/dsl.md` 里的"拒绝循环"目前只有文档约束，没有机器守卫。

### 层 3：为什么不能"覆盖所有能力"

1. **没有接口的能力写不出测试**：harness turn loop、原生 tool calling、真流式、压缩 v2 都还没有 API 骨架；强行写只能测内部实现（mock 私有细节），会把尚在设计中的东西锁死。这些能力应在各自 change 里"接口骨架 + 测试"成对交付。
2. **对当前缺陷行为写断言 = 把 bug 固化成契约**。必须用可翻转机制（见下），让缺陷修好时测试自动变红，强制更新登记表。
3. **"所有场景"无界** ⇒ 必须落成**闭合矩阵**（节点类型 × 调度语义 × 图形态），每条可点数，总数固定；新能力加一行，且作为该 change 的合入门。

## What Changes

### 1. 共享测试基础设施 —— `tests/test_helpers/dsl_harness.h`（新）

| 类别 | 接口（拟） | 说明 |
|------|-----------|------|
| 构造 | `dsl::build(nodes, meta = {})` | 从节点列表生成合法 `### AgenticDSL /main` 块（避免手写缩进） |
| 执行 | `dsl::run(md)` / `run_ok(md)` / `run_fail(md)` | 返回 `ExecutionResult` + 引擎引用（需要 traces） |
| Provider | `dsl::MockLLM`：`will_generate({...})` / `always(text)` / `calls()` | 顺序脚本化；内部自动解 `CostTrackingDecorator`（当前示例踩的坑） |
| 断言 | `expect_trace_order(engine, {...})`、`expect_node_count(engine, path, n)`、`expect_unexecuted(msg, {paths})`、`expect_ctx(ctx, key, val)` | 语义断言不依赖消息全文 |
| 翻转 | `KNOWN_DEFECT(id, reason)` → `[!shouldfail][known-defect:id]` | 缺陷修好 → "unexpected pass" → 强制更新登记表 |
| 环境 | `dsl::TempDir` | 需要写盘场景（snapshot/trace） |

**约束**：只新增 helper，不改生产代码；**不强制迁移**既有测试文件（避免无谓 churn）。

### 2. 语义契约套件 —— `tests/test_dsl_semantics.cpp`（新，闭合矩阵 ≈ 28 cases）

| 组 | 场景 | cases |
|----|------|-------|
| 图形态 | 线性 / 菱形 / `wait_for` / 跨图边 | 4 |
| 单趟执行 | 线性图每节点一次；fork 后主图节点不重入；`executed_` 拦截重复入队 | 3 |
| 环 | 回边 → 失败 + 未执行集合含环上节点（**断言结构，不断言文案**） | 2 |
| END 作用域 | 主图 hard 终止 / 系统节点不终止 / fork 分支内不终止 / `/dynamic` END（`KNOWN_DEFECT(D2)`） | 4 |
| 预算 | `max_nodes` / `max_llm_calls`（DSL_CALL）/ `max_subgraph_depth` 触发点与错误码 | 3 |
| YIELD | 暂停 → resume → 同节点可再执行；未 resume 时状态机 | 2 |
| 跳转 | `assert.on_failure` 前向（`KNOWN_DEFECT(assert-jump)`）、目标不存在、被跳过节点语义（`KNOWN_DEFECT(assert-skip)`） | 3 |
| 引擎 | 同一 engine 连跑 3 次（每次新 scheduler）；`append_graphs` 后节点可执行 | 2 |
| 解析 | 多节点块缺 `graph_type: subgraph` → 可读错误（`KNOWN_DEFECT(parser-graph-type)`） | 2 |
| 动态图就绪序 | gen 有 `next` 时动态图仍应执行（`KNOWN_DEFECT(D1)`） | 1 |
| 重复路径 | 同 path 二次注册（`KNOWN_DEFECT(D5)`） | 2 |

### 3. 元循环 E2E 套件 —— `tests/test_generate_subgraph_e2e.cpp`（新，A–I 9 cases）

| case | 当前期望 | 标记 |
|------|---------|------|
| A gen 有 next | 动态图执行 + 整体 success | `KNOWN_DEFECT(D1)` |
| B gen 无 next | success + 动态节点执行 | 正例 |
| C 两层自繁殖 | success + 3 次 LLM 调用 + trace 跨 2 层 | 正例（**首个 meta-loop 回归守卫**） |
| D 动态图含硬 end | 后续动态图仍执行 | `KNOWN_DEFECT(D2)` |
| E `max_subgraph_depth:1` | success + `terminated_by_budget` | `KNOWN_DEFECT(D3)` |
| F 重复路径 | 拒绝并含路径（当前是静默注册） | `KNOWN_DEFECT(D5)` |
| G 未执行兄弟节点 | success + `b` 执行 | 正例 |
| H 动态图 fork/join | success + x/y 执行 | 正例 |
| I 未执行前驱 + 重复 5 次 | 5/5 success（守 `dynamic_graphs_` 不被二次 clone） | 正例 |

每个 `KNOWN_DEFECT` case 的注释必须写明：**修好后的期望断言** + **翻转时该改哪一行**。

### 4. 示例冒烟 —— `tests/test_examples_smoke.cpp` + `examples/agent_loop` 修复（1 行）

- 修 `examples/agent_loop/agent_loop.cpp:56` 的 mock 解包（先转 `ILLMProviderDecorator` 再 `inner()`，与 `test_plan_execute_loop_integration.cpp:46-53` 同法）。
- 冒烟：进程退出码 0，trace 含 3 轮迭代（`max_steps=3`）。用 CTest 包装 `add_test`，不塞进单元测试二进制。

### 5. 标签与两阶段 CI

- 新 label：`dsl-runtime`（语义套件）、`meta-loop`（E2E）、`smoke`（示例）。
- 顺序：`ctest -L "dsl-runtime|meta-loop|smoke"`（无 token）→ 通过后 `ctest -L must_realllm`。
- `tests/AGENTS.md` 增「DSL 测试矩阵 + known-defect 登记」一节（矩阵表 + 翻转流程）。

### 6. 已知缺陷登记表 —— `tests/DSL_KNOWN_DEFECTS.md`（新）

列：`ID | 测试文件:case | 修复提案 | 翻转条件 | 当前状态`。6 行初值：

| ID | 修复提案 |
|----|---------|
| D1 就绪序 | `dsl-generator-loop-hardening` |
| D2 动态 END | 同上 |
| D3 预算硬失败 | 同上 |
| D5 重复路径 | 同上 |
| assert-jump | `fix-dsl-assert-jump-target` |
| agent_loop-mock | 本提案第 4 条（即时修） |

## Acceptance Criteria

- [ ] `dsl_harness.h` 提供六类助手（build / run / mock / assert / known-defect / tempdir），且**不修改生产代码**。
- [ ] `test_dsl_semantics.cpp` ≥ 25 cases 全绿；矩阵表进 `tests/AGENTS.md`，每行能映射到 case 名。
- [ ] `test_generate_subgraph_e2e.cpp` 9 cases 全绿；A/D/E/F 带 `[known-defect:*]`。
- [ ] **翻转机制人工验证 1 次**：临时修好 D1（或仅改断言）→ A case 报 "unexpected pass" → ctest 非零退出 → 恢复。
- [ ] `examples/agent_loop` 退出码 0 且断言 3 轮迭代。
- [ ] `ctest -L dsl-runtime`、`-L meta-loop`、`-L smoke` 可独立跑；全量 `ctest -LE must_realllm` 零回归（≥279）。
- [ ] `DSL_KNOWN_DEFECTS.md` 行数与 `grep -ro "known-defect:[a-z0-9-]*" tests/` 去重集合**相等**（脚本校验）。
- [ ] 本提案只改 `examples/agent_loop` 的 1 行 mock 解包；其余 5 个生产缺陷（D1/D2/D3/D5/assert-jump）由各自 proposal 修。

## Capabilities

- DSL 语义改动被 ≥25 条契约测试守住（含环、END 作用域、预算、YIELD、跳转）。
- 缺陷修好自动报警（"unexpected pass"），不会出现"xfail 修好了没人删"。
- Phase 1 harness 开发有可依赖的语义基线（单趟 / END / 预算）。
- 新场景成本从「复制 fixture + 手写 YAML」降到「`build` 一行 + 断言两行」。

## Impact

- **改动面**：`tests/test_helpers/dsl_harness.h`（新）、`tests/test_dsl_semantics.cpp`（新）、`tests/test_generate_subgraph_e2e.cpp`（新）、`tests/test_examples_smoke.cpp`（新）、`tests/CMakeLists.txt`（labels）、`tests/AGENTS.md`、`tests/DSL_KNOWN_DEFECTS.md`（新）、`examples/agent_loop/agent_loop.cpp`（1 行）。
- **风险**：① 语义断言写错会锁死错误行为 → 每条断言注释引用 `docs/specs/dsl.md` 章节或研究文档小节；② `[!shouldfail]` 在本仓**首次使用**（`grep` = 0）→ AC 要求人工翻转验证；③ 新套件增加 ctest 数量 → 用 label 隔离，两阶段 CI 不受影响。
- **估时**：3-4 天（harness 1d + 语义 1.5d + E2E 0.5d + smoke/label/文档 0.5d）。
- **依赖**：无（可立即开工）。
- **是以下提案的前置**：`fix-dsl-assert-jump-target`、`dsl-generator-loop-hardening`、`coding-agent-turn-loop`（Phase 1 需要语义基线）。
- **不替代**：上述提案的实现工作；也不覆盖尚未定义接口的能力（harness turn loop / tool protocol / streaming / compaction），那些在各自 change 内以「接口骨架 + 测试」成对交付。

---

## 实施记录（2026-11-27）

**产出**（全部落地，逐条对 AC）:

| 项 | 结果 |
|----|------|
| `tests/test_helpers/dsl_harness.h` | `graph()` / `graph_multi()` / `dynamic_graph()` / `Harness`（自动解装饰层取 mock）/ 断言 / `KNOWN_DEFECT()` / `TempDir` |
| `tests/test_dsl_semantics.cpp` | **29 cases**（矩阵逐行映射见 `tests/AGENTS.md` §2） |
| `tests/test_generate_subgraph_e2e.cpp` | **9 cases**（A–I；A/D/E/F 带 known-defect） |
| 示例冒烟 | 用 CTest `examples_agent_loop_smoke`（`PASS_REGULAR_EXPRESSION "Steps executed: 3"`），**没有**新建 `test_examples_smoke.cpp` |
| 标签 | `dsl-runtime` / `meta-loop` / `smoke` 可独立跑（实测各 `100% tests passed out of 1`） |
| 登记表 | `tests/DSL_KNOWN_DEFECTS.md`（7 个 id）+ `scripts/check-known-defects.py`（注册为 ctest `housekeeping_known_defects`） |
| 翻转验证 | 已人工验证 1 次：把 A case 断言改成 `SUCCEED` → 报 unexpected pass → 单跑**退出码 1** → 已还原 |

**与提案的偏差（诚实记录）**:

1. §4 说「只改 `examples/agent_loop` 1 行 mock 解包」——实测还有第二处缺陷：`llm_call` 节点在 tool registry 里查 `llama-default`，示例从未注册 → `LLM tool not found: llama-default`。修复加了 `ProviderLLMTool`（把 provider 桥接成 `ILLMTool`，~25 行），仍属测试基础设施范围、未改生产代码。
2. 提案矩阵里 `parser-graph-type` / `assert-skip` 两项在实测后**未**按独立 known-defect 登记：
   - 缺 `graph_type: subgraph` 的多节点块当前能被解析并通过（宽松），已写成**正例/宽松断言**用例，不虚构"应当拒绝"的判据；
   - `assert` 跳转的"被跳过节点"语义与 `assert-jump` 同一根因，共用 `assert-jump` 一个 id（登记表里两条用例列同一 id）。
3. 矩阵外**新增发现 2 个缺陷**（已登记 + 新提案 `dsl-runtime-semantics-defects`）：
   - `termination-mode-top-level`：规格 §5.6 的顶层写法被 parser 丢弃；
   - `fork-branch-multi-node`：多节点 fork 分支的中间节点不进 `executed_` → 整轮 `Unmet` 失败。

**验证（2026-11-28 实测，root ctest 覆盖 core + examples 三个 CTest scope）**:

| 项 | 结果 |
|----|------|
| `ctest -LE must_realllm` | **271 tests，266 passed，5 failed** |
| 新增套件 | `test_dsl_semantics` / `test_generate_subgraph_e2e` / `examples_agent_loop_smoke` / `housekeeping_known_defects` 全 PASS |
| 5 个失败是否为本次引入 | **否**。`git status --short -- src include pdk` = 0；4 个失败是 `[realllm]` 真实 LLM 用例（外部 API 返回 `Expected request with Content-Type: application/json`），1 个（`test_g3_knowledge_base`）是硬编码 `/workspace/project/HydraForge` 路径（仓库已迁到 `/workspace/main`） |

**AC 偏差（诚实记录）**: 提案写「≥279 零回归」，实测总数 **271**（提案里的 279 是估计值，不是基线计数）；5 个失败均为环境/外部依赖，非回归。
