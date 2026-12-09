# Tasks — `assert.on_failure` 跳转（三层同批修）

> 纪律：每步先 RED（实测失败）再 GREEN（实测通过），不写「看起来对」的断言。
> 门禁目录：`build-test`。

## 1. RED — 把三层缺陷各自钉成失败判据

- [ ] 1.1 **层 1 守卫加强**：`tests/test_dsl_semantics.cpp` 的
      `assert on_failure with an unknown target fails readably` 增加断言
      `REQUIRE(r.message.find("map: /main/nope") != std::string::npos)`（单空格形式）。
      实测当前**失败**（现状是 `map:  /main/nope` 双空格）。
- [ ] 1.2 **层 2 新用例**：短路分支指向的汇合点仍执行。
      图：`start → a(assert 假, on_failure=/main/handler, next=[b])`；`b → join`；`handler → join`。
      断言：`success`、`join` 在 trace 里、`b` 不在 trace 里。
- [ ] 1.3 **层 3 新用例**：`assert` 通过时 `on_failure` 目标不被提前执行。
      图：`start → check(assert 真, on_failure=/main/handler, next=[ok])`；`ok → end`；`handler → end`。
      断言：`success`、`handler` **不**在 trace 里、`ok` 在 trace 里。
- [ ] 1.4 记录 1.1–1.3 与既有 known-defect 用例（`assert on_failure jumps forward to the target`）
      的**修复前实测输出**（写进本文末尾「RED 实测记录」）。

## 2. GREEN 层 1 — 目标解析

- [ ] 2.1 `src/modules/scheduler/topo_scheduler.cpp::process_jump`：对 `substr` 结果裁剪首尾空白
      （不新增依赖；`<cctype>` 或手写 `find_first_not_of`）。
- [ ] 2.2 实测 1.1 转绿；实测既有 known-defect 用例的错误信息从
      `Node not found in map:  /main/end` 变为 `Node not found in map: /main/end`（单空格）。
- [ ] 2.3 **不改** `src/modules/executor/node_executor.cpp` 的消息格式（design D2）。

## 3. GREEN 层 3 — `on_failure` 目标是条件边

- [ ] 3.1 `seed_initial_ready_queue`：先收集所有节点的 `on_failure` 值到集合，
      对 `in_degree_[path] == 0 && on_failure_targets.count(path)` 的节点**跳过 seed**。
- [ ] 3.2 实测 1.3 转绿（`handler` 不再提前执行）。
- [ ] 3.3 回归：`assert that passes follows its next edge` 仍绿；`test_scheduler` / `test_executor` 零回归。

## 4. GREEN 层 2 — 短路语义

- [ ] 4.1 `topo_scheduler.h` 新增成员 `std::set<NodePath> skipped_;`
      与 `executed_` 同生命周期（`serialize_dag_state` / `restore_dag_state` 增加 `skipped` 数组）。
- [ ] 4.2 `process_jump` 内（design D4）：
      ① 把失败节点 `current_path` 记入 `executed_`（它确实执行过）；
      ② 从 `target` 出发沿 `next` 边做前向可达性 BFS，得到 `reachable`；
      ③ `skipped_` = 未执行 ∧ ≠ target ∧ ∉ reachable 的节点。
- [ ] 4.3 `process_jump` 内（design D5）：对每个 `s ∈ skipped_` 的 `next` 与 `wait_for` 依赖方，
      若对端 `∉ skipped_` ⇒ `in_degree_` 递减，归零则入队。
- [ ] 4.4 `finalize_execution`：`unexecuted = all - (executed_ ∪ skipped_)`（design D6）。
- [ ] 4.5 实测 1.2 转绿（`join` 仍执行）；既有 known-defect 用例**转绿**。
- [ ] 4.6 反向验证（防"短路过宽"）：造一个**非 jump** 的断链图（节点无入边且不可达），
      确认仍报 `Unmet` —— 短路语义 MUST NOT 掩盖真实断链。

## 5. 摘牌已知缺陷 + 文档

- [ ] 5.1 `tests/test_dsl_semantics.cpp`：去掉 `KNOWN_DEFECT("assert-jump")` 标记。
- [ ] 5.2 `tests/DSL_KNOWN_DEFECTS.md`：从「当前登记」段删除 `assert-jump` 行
      （如需保留追溯，移到「已修复」段并写证据 commit）。
- [ ] 5.3 `python3 scripts/check-known-defects.py` 通过（两侧 id 集合相等）。
- [ ] 5.4 `docs/specs/dsl.md` 补 `assert.on_failure` 语义：仅前向、不得用于构造循环、
      短路范围定义（从目标不可达者）、目标不存在时的错误形态。

## 6. 门禁

- [ ] 6.1 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter`（基线 **341**，含新增用例后应为 343）
- [ ] 6.2 `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm`（基线 **51**）
- [ ] 6.3 `ctest --test-dir build-test -R housekeeping`（基线 **5**）
- [ ] 6.4 `python3 tools/adr_lint.py` / `tools/docs_drift_audit.py` / `tools/check_spec_baseline.py`
- [ ] 6.5 `python3 tools/gen-improvement-index.py --check`
- [ ] 6.6 `openspec validate 2026-12-09-fix-dsl-assert-jump-target --strict`
- [ ] 6.7 评审：按 §审查配对，builder 的架构面 critic 触发条件逐条判过（本 change 触及调度语义契约 ⇒
      需 critic `build` 档）；不可用时按纪律降级并注明
- [ ] 6.8 归档用 `openspec archive`（**不得**手工 `git mv` —— 见 AGENTS.md 两条硬规则）
- [ ] 6.9 commit 带 `[Reverse Indicator]` 五字段

## RED 实测记录

（TDD 过程中填写：每条判据的修复前输出 / 修复后输出 / 命令）

## 遗留（若出现，显式登记而非静默）

- fork / 动态图与 jump 的组合场景（本 change 只覆盖主图）
