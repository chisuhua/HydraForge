# Tasks — `assert.on_failure` 跳转（三层同批修）

> 纪律：每步先 RED（实测失败）再 GREEN（实测通过），不写「看起来对」的断言。
> 门禁目录：`build-test`。

## 1. RED — 把三层缺陷各自钉成失败判据

- [x] 1.1 **层 1 守卫加强**：`tests/test_dsl_semantics.cpp` 的
      `assert on_failure with an unknown target fails readably` 增加断言
      `REQUIRE(r.message.find("map: /main/nope") != std::string::npos)`（单空格形式）。
      实测当前**失败**（现状是 `map:  /main/nope` 双空格）。
- [x] 1.2 **层 2 新用例**：短路分支指向的汇合点仍执行。
      图：`start → a(assert 假, on_failure=/main/handler, next=[b])`；`b → join`；`handler → join`。
      断言：`success`、`join` 在 trace 里、`b` 不在 trace 里。
- [x] 1.3 **层 3 新用例**：`assert` 通过时 `on_failure` 目标不被提前执行。
      图：`start → check(assert 真, on_failure=/main/handler, next=[ok])`；`ok → end`；`handler → end`。
      断言：`success`、`handler` **不**在 trace 里、`ok` 在 trace 里。
- [x] 1.4 记录 1.1–1.3 与既有 known-defect 用例（`assert on_failure jumps forward to the target`）
      的**修复前实测输出**（写进本文末尾「RED 实测记录」）。

## 2. GREEN 层 1 — 目标解析

- [x] 2.1 `src/modules/scheduler/topo_scheduler.cpp::process_jump`：对 `substr` 结果裁剪首尾空白
      （不新增依赖；`<cctype>` 或手写 `find_first_not_of`）。
- [x] 2.2 实测 1.1 转绿；实测既有 known-defect 用例的错误信息从
      `Node not found in map:  /main/end` 变为 `Node not found in map: /main/end`（单空格）。
- [x] 2.3 **不改** `src/modules/executor/node_executor.cpp` 的消息格式（design D2）。

## 3. GREEN 层 3 — `on_failure` 目标是条件边

- [x] 3.1 `seed_initial_ready_queue`：先收集所有节点的 `on_failure` 值到集合，
      对 `in_degree_[path] == 0 && on_failure_targets.count(path)` 的节点**跳过 seed**。
- [x] 3.2 实测 1.3 转绿（`handler` 不再提前执行）。
- [x] 3.3 回归：`assert that passes follows its next edge` 仍绿；`test_scheduler` / `test_executor` 零回归。

## 4. GREEN 层 2 — 短路语义

- [x] 4.1 `topo_scheduler.h` 新增成员 `std::set<NodePath> skipped_;`
      与 `executed_` 同生命周期（`serialize_dag_state` / `restore_dag_state` 增加 `skipped` 数组）。
- [x] 4.2 `process_jump` 内（design D4）：
      ① 把失败节点 `current_path` 记入 `executed_`（它确实执行过）；
      ② 从 `target` 出发沿 `next` 边做前向可达性 BFS，得到 `reachable`；
      ③ `skipped_` = 未执行 ∧ ≠ target ∧ ∉ reachable 的节点。
- [x] 4.3 `process_jump` 内（design D5）：对每个 `s ∈ skipped_` 的 `next` 与 `wait_for` 依赖方，
      若对端 `∉ skipped_` ⇒ `in_degree_` 递减，归零则入队。
- [x] 4.4 `finalize_execution`：`unexecuted = all - (executed_ ∪ skipped_)`（design D6）。
- [x] 4.5 实测 1.2 转绿（`join` 仍执行）；既有 known-defect 用例**转绿**。
- [x] 4.6 反向验证（防"短路过宽"）：造一个**非 jump** 的断链图（节点无入边且不可达），
      确认仍报 `Unmet` —— 短路语义 MUST NOT 掩盖真实断链。

## 5. 摘牌已知缺陷 + 文档

- [x] 5.1 `tests/test_dsl_semantics.cpp`：去掉 `KNOWN_DEFECT("assert-jump")` 标记。
- [x] 5.2 `tests/DSL_KNOWN_DEFECTS.md`：从「当前登记」段删除 `assert-jump` 行
      （如需保留追溯，移到「已修复」段并写证据 commit）。
- [x] 5.3 `python3 scripts/check-known-defects.py` 通过（两侧 id 集合相等）。
- [x] 5.4 `docs/specs/dsl.md` 补 `assert.on_failure` 语义：仅前向、不得用于构造循环、
      短路范围定义（从目标不可达者）、目标不存在时的错误形态。

## 6. 门禁

- [x] 6.1 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter`（基线 **341**，含新增用例后应为 343）
- [x] 6.2 `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm`（基线 **51**）
- [x] 6.3 `ctest --test-dir build-test -R housekeeping`（基线 **5**）
- [x] 6.4 `python3 tools/adr_lint.py` / `tools/docs_drift_audit.py` / `tools/check_spec_baseline.py`
- [x] 6.5 `python3 tools/gen-improvement-index.py --check`
- [x] 6.6 `openspec validate 2026-12-09-fix-dsl-assert-jump-target --strict`
- [x] 6.7 评审：按 §审查配对，builder 的架构面 critic 触发条件逐条判过（本 change 触及调度语义契约 ⇒
      需 critic `build` 档）；不可用时按纪律降级并注明
- [x] 6.8 归档用 `openspec archive`（**不得**手工 `git mv` —— 见 AGENTS.md 两条硬规则）
- [x] 6.9 commit 带 `[Reverse Indicator]` 五字段

## RED 实测记录

### 修复前（5 条判据，全部实测）

| # | 用例 | 实测输出 |
|---|---|---|
| 1 | `assert on_failure with an unknown target fails readably`（加强后） | `Node not found in map:  /main/nope`（**双空格**）⇒ 单空格断言失败 |
| 2 | `assert jump short-circuits its branch but the merge point still runs` | `Node not found in map:  /main/handler`（层 1） |
| 3 | `on_failure target does not run when the assert passes` | trace = `…,/main/start,/main/handler,/main/check,/main/ok,/main/end` ⇒ **handler 在 check 之前就跑了**（层 3） |
| 4 | `on_failure branch joins the merge point even when the assert passes` | 同上（handler 被提前执行） |
| 5 | `assert on_failure jumps forward to the target`（known-defect） | `Unmet ... ["/main/check","/main/never"]`（层 3 使跳转根本没发生） |

汇总：`test cases: 6 | 1 passed | 4 failed | 1 failed as expected`。

### 修复后

| # | 结果 |
|---|---|
| 1 | ✅ 单空格形式通过（层 1 裁剪生效） |
| 2 | ✅ `handler` / `merge` 执行，`b` 不执行（层 2 短路 + 消费入度） |
| 3 | ✅ `handler` 不在 trace（层 3） |
| 4 | ✅ `merge` 仍执行（design D10 通过侧对称） |
| 5 | ✅ 转绿；去掉 known-defect 标记后 `[jump]` **7 例 / 31 断言**全绿 |
| 全量 | `test_dsl_semantics` **34 例 / 162 断言**全绿 |

### 反向验证（守卫判别力，实测）

- **突变**：把短路集合临时改回「全图不可达节点」的宽定义 ⇒
  `a jump does not mask an unrelated cycle` **变红**（`Execution completed successfully`，环被静默吞掉）。
- **还原**后该用例恢复通过 ⇒ 守卫**非空断言**（不是"我改对了"式的自证）。

### 实施中发现的设计缺口（已补进 design）

- **D10**：D3 单独不成立 —— assert **通过**时若不短路 `on_failure` 分支，`handler → merge` 的 `merge`
  永不执行、且 `finalize` 把 handler 误判未执行。`lib/inference/*.md` 正是该形状。
- **D4 收窄**：短路集合 MUST 只取「被放弃的那条分支」（从失败节点 `next` 前向可达），
  MUST NOT 取「全图不可达」—— 否则环/孤立组件被静默掩盖。
- **D11**：短路语义只在串行主循环接线；并行/fork 路径的组合场景登记为遗留。

## 遗留（若出现，显式登记而非静默）

- fork / 动态图 / `execute_dag_loop`（Taskflow 并行）与 jump 的组合场景：本 change 只覆盖串行主图
  （proposal Out of Scope + design D11）。若要支持，需先定义并行调度下的短路语义。

---

## 评审记录

### 第 1 轮（critic `build` 档，2026-12-09）：**REJECT / mergeable: no / scope_exceeded: false**

3 BLOCKER + 3 SHOULD_FIX + 2 NITS，逐条处置：

| # | finding | 处置 | 证据 |
|---|---|---|---|
| B1 | `process_jump` 不释放**失败节点自身**的出边入度 ⇒ 「校验失败→修复→继续」形状假 `Unmet` | ✅ 加 `release_out_edges(current_path)` | 新增用例 `jump keeps the shared continuation of the failed node running`；**突变体**（去掉该行）⇒ 该用例 FAILED（`Unmet ...`） |
| B2 | 通过侧死分支蔓延在「唯一入边来自死节点」处停止 ⇒ `handler→cleanup` 的第二跳仍执行 | ✅ 改为**死分支闭包**（判据 = 所有硬入边来源都已死，D12） | 新增用例 `on_failure branch beyond the first hop stays dead when the assert passes`；**突变体**（去掉闭包）⇒ 该用例 FAILED（`cleanup` 出现在 trace） |
| B3 | `docs/specs/dsl.md` §5.4 第 3 条写的是被否决的宽定义（与实现矛盾、会把环吞掉） | ✅ 改写为「被放弃的部分 = 失败节点 next 分支 ∪ 待跑队列兄弟，减 target 可达」，并显式写明 ⚠️ 不是「全图不可达」 | 与 D4 一致 |
| S1 | `skipped_` 不是派发守卫 + `process_jump` 缺 `skipped_` 过滤 ⇒ 可能二次消费同一入度 | ✅ 派发前跳过 `skipped_`；`mark_skipped` 只对**新加入**者释放一次（幂等） | 既有 12 例 + 全量回归 |
| S2 | `mark_skipped` 不沿 `on_failure` 蔓延（嵌套漏标）+ 纯 `next` 闭包会误标共享汇合 | ✅ 加 `add_conditional_targets`（死 assert 的条件目标）+ 闭包；待跑队列兄弟纳入短路（否则假 `Unmet`） | 新增 `nested on_failure target of a short-circuited assert is skipped` / `a jump abandons queued siblings without a false unmet error` |
| S3 | design D11 措辞与实现不符（并行路径实际也走短路，且无锁） | ✅ D11 改写为**如实登记**：共享 `process_jump` ⇒ 并行路径也写 `skipped_`/`in_degree_`（无锁）；`execute_parallel` 无生产调用方；并行语义未定义，登记遗留 | `ctest -R test_execute_parallel` 绿 |
| N1 | `tests/AGENTS.md` §2 表仍标 known-defect | ✅ 已更新（拆成 10 行，含新增用例） | — |
| N2 | `wait_for_dependents_[path]` 用 `operator[]` 会插空条目 | ✅ 改 `.find()` | — |

### 新增用例（12 个 `[jump]`，全绿）

1 `assert on_failure jumps forward to the target`（摘牌）· 2 `assert that passes follows its next edge` ·
3 `assert on_failure with an unknown target fails readably`（加强单空格）· 4 `assert jump short-circuits its branch but the merge point still runs` ·
5 `on_failure target does not run when the assert passes` · 6 `on_failure branch joins the merge point even when the assert passes` ·
7 `on_failure branch beyond the first hop stays dead when the assert passes` · 8 `jump keeps the shared continuation of the failed node running` ·
9 `nested on_failure target of a short-circuited assert is skipped` · 10 `a jump abandons queued siblings without a false unmet error` ·
11 `a jump does not mask an unrelated cycle` · 12 `a cycle inside the abandoned branch is skipped`

结果：`[jump]` **12 例 / 56 断言**；全量 `test_dsl_semantics` **39 例 / 187 断言**。

### 第 2 轮（critic `build` 档，2026-12-09）：**REJECT** —— B1/B2/B3 全部闭合，**新发现 1 BLOCKER**

| # | finding | 处置 | 证据 |
|---|---|---|---|
| **B4（新）** | 死分支闭包会把**跳转目标本身**吸收进 `skipped_`，再被派发守卫拦掉 ⇒ 错误处理节点永不执行、整轮仍返回 `success` | ✅ 闭包与条件目标蔓延都加 `live` 排除集（跳转侧 = 从 target 可达；通过侧 = 从 assert.next 可达）；`skip_dead_on_failure_branch` 若 target ∈ live 直接返回 | 新增用例 `jump target is not absorbed by the dead-branch closure` / `shared on_failure target stays live when an outer assert jumps to it`；**突变体**（`expand_dead_fixpoint(dead, {})`）⇒ 两例均 FAILED |
| S4 | 队列兄弟纳入短路后语义扩到「放弃整个待跑前沿」 | ✅ 在 design D12 与 `docs/specs/dsl.md` §5.4 显式写成契约；独立组件仍报 `Unmet`（`a jump does not mask an unrelated cycle` 钉住） | — |
| S5 | 闭包↔条件目标交替用轮数硬上限 4 会欠扩展 | ✅ 改为 `size` 变化的 `while(changed)` 不动点 | — |

**B4 的形态值得记住**：`require_ok` 会通过，只有 trace 断言能发现它（`start, check` 之后什么都没跑）。
这正是「只断言 success 的用例无法发现」的失败形态 —— 新增两例都断言了 trace。

### 评审预算

本 change 已用 **2 轮**（预算上限）。第 2 轮 BLOCKER 的修复由**突变体实测**证明判别力，
但**未再送第 3 轮复审**（per 评审预算规则，第 3 轮需作者批准）。
