# 修复 `assert.on_failure` 跳转（三层缺陷同批修）

**来源**：`.rddf/improvements/fix-dsl-assert-jump-target.md`（P1，DSL 控制流正确性）
**能力**：`dsl-assert-jump`（新建）

## Why

`assert` 节点的 `on_failure` 跳转**完全不可用**，且不止一个原因。2026-12-09 立项时用探针
（`/tmp/opencode/probe/jump_probe.cpp`，链接 `build-test` 的同一批静态库）把失败**按层分离**：

| 图 | 现象 | 归因 |
|---|---|---|
| A：`end` 无入边（**就是现有 known-defect 用例的图**） | trace = `start, end`；`Unmet ... ["/main/check","/main/never"]` | **层 3**：`on_failure` 目标未被建模为边 ⇒ 被当根节点**提前执行**（硬 END 直接终止整图，`check` 根本没跑） |
| B：让 `end` 经 `never.next` 有入边 | `Node not found in map:  /main/end`（**两个空格**） | **层 1**：`node_executor.cpp:382` 抛 `"Jumping to: "`（带尾随空格），`topo_scheduler.cpp:892` 的 marker 是 `"Jumping to:"`（无空格）⇒ `substr` 得前导空格 |
| C：`assert` 通过（正例对照） | `success=1`，trace = `start, check, ok, end` | 正常 |

**层 2**（提案已预见、探针尚未单独隔离）：`process_jump` 清空 ready queue 后只 push 目标，
被短路的节点永不进入 `executed_`，而 `finalize_execution` 要求 `all_nodes_ - executed_` 为空
⇒ 修好层 1 只会把错误从 `Node not found` 变成 `Unmet`。

**关键结论**：已登记的 known-defect 用例卡在**层 3**，因此**只修层 1+2 不会让它转绿**。
三层必须同批修，否则「修复后通过」的验收判据无法成立。

**影响面**：`lib/` 下 **8 个** DSL 声明了 `on_failure`，其 `handle_error` 节点只有 `on_failure`
一个"入边"⇒ 今天会被当根节点**无条件先跑**（层 3 的活 bug）。
⚠️ 这些模块 DSL 能否独立运行未验证（另有 `next: ["/end_soft"]` 路径未定义的独立问题，不在本 change）。

## What Changes

1. **层 1 — 目标解析**：`process_jump` 对跳转目标做空白裁剪（保留现有 marker 文案），
   使 `"Jumping to: /main/end"` 解析出 `/main/end`。
2. **层 3 — `on_failure` 是条件边**：不参与 `in_degree` 计数（否则 assert 通过时目标永远不可达），
   但**从初始 root seeding 中排除**（否则错误处理分支被无条件提前执行）。
   **通过侧对称（实施时补，见 design D10）**：assert 通过时该分支 MUST 同样被短路并消费出边入度 ——
   否则 `handler → merge` 形状的 `merge` 永不执行，且 `finalize` 会把 handler 误判未执行。
3. **层 2 — 短路语义**：跳转时
   - 失败节点本身记为已执行（它确实运行过）；
   - 计算 `skipped_` = 未执行且**不可从跳转目标经 `next` 边到达**的节点；
   - 对 `skipped_` 的出边（指向未短路节点者）递减 `in_degree`，归零则入队
     ⇒ 汇合点（`a→join` / `b→join` 形状）不会因短路被饿死；
   - `finalize_execution` 用 `all_nodes_ - (executed_ ∪ skipped_)` 判定未执行集合。
4. **文档**：`docs/specs/dsl.md` 补 `assert.on_failure` 的跳转语义（仅前向、不可用于构造循环、短路范围定义）。
5. **已知缺陷登记同步**：`assert-jump` 修好后从 `tests/DSL_KNOWN_DEFECTS.md` 移除并去掉
   `KNOWN_DEFECT("assert-jump")` 标记（本仓首次「已知缺陷被修复」的完整闭环）。

## Out of Scope

- ❌ 不实现 `on_failure` 的**后向**跳转（不得用于构造循环）——语义上禁止，本 change 只保证前向可用。
- ❌ 不修 `lib/inference/*.md` 的 `next: ["/end_soft"]` 路径未定义问题（独立缺陷，另行立项）。
- ❌ 不改 `fork`/`join`/`YIELD`/`generate_subgraph` 的既有调度语义。
- ❌ 不新增 `ExecutionResult` 的公开字段（`skipped_` 保持内部状态，可观测性靠 trace）。

## Acceptance Criteria

- [ ] `assert(condition=false, on_failure=/main/end)` 的图运行成功，且 `end` 出现在 trace 里。
- [ ] `assert` 通过时，`on_failure` 目标**不出现**在 trace 里（不被当根节点提前执行）。
- [ ] 被短路节点不再触发 `Unmet dependencies or cycles`。
- [ ] 被短路分支指向的**汇合点仍会执行**（`a→join` / `b→join`，`b` 被短路时 `join` 仍运行）。
- [ ] 跳转目标不存在时，错误信息含目标路径**且无双空格**。
- [ ] 每类缺陷都有**修复前失败 / 修复后通过**的实测记录（RED → GREEN）。
- [ ] `tests/DSL_KNOWN_DEFECTS.md` 的 `assert-jump` 已移除，`scripts/check-known-defects.py` 通过。
- [ ] 既有 DSL 语义测试（`test_dsl_semantics` 全量）与调度测试（`test_scheduler` / `test_executor` /
      `test_topo_scheduler_fork_join`）零回归。

## Impact

- **改动面**：`src/modules/scheduler/topo_scheduler.{h,cpp}`（`process_jump` / seeding / `finalize_execution` /
  `skipped_` 成员）、`docs/specs/dsl.md`、`tests/test_dsl_semantics.cpp`、`tests/DSL_KNOWN_DEFECTS.md`。
  `src/modules/executor/node_executor.cpp` **不改**（消息格式保持不变，裁剪放在解析侧 —— 见 design D2）。
- **风险**：短路范围算宽会掩盖真实断链（用「只对 jump 发生的那次 run 生效」+ 保留严格 finalize 兜底）；
  `on_failure` 目标不再被 seed 会改变既有图行为 —— 但该行为本身是 bug（见 Why 的影响面）。
- **估时**：1.5–2 天（含 RED→GREEN 双向实测与已知缺陷登记同步）。
