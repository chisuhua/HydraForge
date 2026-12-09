# fix-dsl-assert-jump-target

**优先级**: 🟠 P1（DSL 控制流正确性） | **来源**: `docs/research/2026-11-27-dsl-agent-loop-feasibility.md` §六（运行时实验发现）
**阶段**: pi-alignment Phase 0/1（可与 turn loop 并行） | **分类**: dsl-runtime | **类型**: bugfix
**主题**: `assert.on_failure` 跳转永久失效（目标路径带前导空格）+ 跳转后的"被跳过节点"未定义
**Baseline items**: （无；DSL 运行时正确性）

## Status: ✅ SHIPPED（2026-12-09，change `2026-12-09-fix-dsl-assert-jump-target` 归档）

**实施结果**：四层缺陷全部修复（层 1 目标裁剪 / 层 3 条件边 / 层 2 短路语义 / 层 4 通过侧对称），
生效契约 `openspec/specs/dsl-assert-jump/spec.md`（6 Requirement / 8 Scenario），
守卫 `test_dsl_semantics` 的 `[jump]` **14 例 / 66 断言**；两轮 critic 共 4 BLOCKER 全闭。
**遗留**：并行路径（`execute_dag_loop`）的短路语义未定义（design D11）；fork/动态图与 jump 组合未覆盖。

## Why

### 层 1：跳转目标带前导空格（必现）

`execute_assert` 抛出的消息是 `"Assert failed. Jumping to: " + target`（`src/modules/executor/node_executor.cpp:369`），冒号后有一个空格。
`process_jump` 的 marker 是 `"Jumping to:"`（**无尾随空格**，`src/modules/scheduler/topo_scheduler.cpp:812`），于是：

```cpp
NodePath target = message.substr(pos + kJumpMarker.size());  // → " /main/end"
```

目标带前导空格，`node_map_` 查不到。运行时实验（`assert` 恒假 + `on_failure: /main/end`）：

```
[❌ ERROR] Node not found in map:  /main/end      ← 两个空格
```

**任何使用 `on_failure` 的 DSL 都必然在跳转时失败**，且没有任何测试覆盖（`grep "Jumping to" tests/` 零命中）。

### 层 2：即使修好空格，跳转也会被判"未执行节点"

`process_jump` 清空 ready queue 并只 push 目标节点（`:816-820`），被跳过的节点永远不会 `executed_.insert`。
而 `finalize_execution` 要求 `all_nodes_ - executed_` 为空，否则返回 `"Unmet dependencies or cycles"`（`:673-693`）。

因此"修空格"只是把错误从 `Node not found` 变成 `Unmet dependencies`。**必须同时定义"跳转后被跳过节点"的语义**。

### 层 3（2026-12-09 立项时实测新发现，原提案未提）

**`on_failure` 目标没有被建模成 DAG 边** ⇒ 它在 `seed_initial_ready_queue` 里 `in_degree == 0`，
被当成**根节点提前执行**；若它是硬 `END`，还会**先终止整张图**。

实测（编译探针 `/tmp/opencode/probe/jump_probe.cpp`，链接 `build-test` 的同一批静态库）：

| 图 | 结果 |
|---|---|
| A：`end` 无入边（**就是现有 known-defect 用例的图**） | trace = `start, end` ⇒ **`check` 根本没跑**；`Unmet ... ["/main/check","/main/never"]` |
| B：让 `end` 经 `never.next` 有入边（隔离层 1） | 跳转发生 ⇒ `Node not found in map:  /main/end`（**两个空格**） |
| C：`assert` 通过（正例对照） | `success=1`，trace = `start, check, ok, end` |

**结论（决定实施范围）**：已登记的 known-defect 用例卡在**层 3**，所以**只修层 1+2 不会让它转绿** ——
三层必须同批修，否则"修复后通过"的验收判据无法成立。

**顺带证据**：`lib/` 下 **8 个** DSL 声明了 `on_failure`（`lib/inference/{batching,engine,decoding,...}.md`），
其 `handle_error` 节点只有 `on_failure` 一个"入边"⇒ 今天会被当根节点**无条件先跑**。
（⚠️ 这些模块 DSL 当前能否独立运行未验证 —— 它们另有 `next: ["/end_soft"]` 路径未定义的独立问题，不在本提案范围。）

## What Changes

> **2026-12-09 立项时订正**：原写「修 target trim + 定义跳过语义」两层。实测发现**层 3**
> （`on_failure` 目标未建模为边 ⇒ 被当根节点提前执行），它是现有 known-defect 用例失败的**直接原因**。
> ⇒ 本提案范围扩为三层同批修，详见 change `2026-12-09-fix-dsl-assert-jump-target`。

1. 修跳转目标解析：`process_jump` 对 `target` 做 `trim`（或把 marker 改成 `"Jumping to: "`），并加显式测试。
2. 定义跳转语义（二选一，需在 change 内决策）：
   - **方案 A（推荐）**：跳转发生即视为"该分支被短路"，把从 assert 到目标之间不可达的节点标记为 `skipped_`，`finalize_execution` 允许 `skipped_` 中的节点未执行；同时要求最终必须到达某个 `end`（或显式 `jumped_out` 标志）。
   - **方案 B**：跳转时把"本应沿 assert.next 可达的节点"全部标记为 executed（语义更宽松，但会掩盖真实断链）。
3. **（层 3，新增）`on_failure` 目标是条件边**：MUST NOT 参与 `in_degree` 计数，但 MUST 从初始 root seeding 中排除
   （否则错误处理分支会被无条件提前执行）。
4. **（层 2 细化）短路必须消费出边入度**：被短路节点的出边若指向"未短路"的汇合点，MUST 递减其 `in_degree`
   并让它在归零时入队 —— 否则 `a→join` / `b→join` 形状的图会因短路而饿死 `join`。
5. 补 4 类测试（见 change tasks）：目标解析（单空格）、跳转成功、汇合点不被饿死、错误处理分支不被提前执行。
6. 文档：`docs/specs/dsl.md` 补 `assert.on_failure` 的跳转语义与限制（仅前向；不可用于构造循环）。
7. 已知缺陷登记表同步：`assert-jump` 修好后 MUST 从 `tests/DSL_KNOWN_DEFECTS.md` 移除并去掉 `KNOWN_DEFECT` 标记。

## Acceptance Criteria

- [ ] `assert(condition=false, on_failure=/main/end)` 的 DSL 运行成功，`end` 节点执行。
- [ ] 被跳过节点不再触发 "Unmet dependencies or cycles"（按所选语义）。
- [ ] 跳转目标拼写错误时，错误信息包含目标路径且无双空格。
- [ ] **（层 3）`assert` 通过时，`on_failure` 目标 MUST NOT 出现在 trace 里**（不被当根节点提前执行）。
- [ ] **（层 2 细化）被短路分支指向的汇合点仍会执行**（如 `a→join` / `b→join`，`b` 被短路时 `join` 仍运行）。
- [ ] 新增测试在修复前失败、修复后通过（RED → GREEN 可复现）。
- [ ] 既有 assert 测试（`tests/test_*` 中 assert 相关）不回归。
- [ ] `tests/DSL_KNOWN_DEFECTS.md` 的 `assert-jump` 条目已移除，`scripts/check-known-defects.py` 仍通过。

**已立项**：change `2026-12-09-fix-dsl-assert-jump-target`（2026-12-09）。

## Capabilities

- `assert` 守卫可用于"失败早退"（例如静态展开 ReAct 的提前结束）。
- 为后续任何控制流增强（条件分支/循环）建立正确的跳转语义。

## Impact

- **改动面**：`src/modules/scheduler/topo_scheduler.*`（process_jump / finalize / skipped 集合）、`src/modules/executor/node_executor.cpp:369`（消息格式）、`docs/specs/dsl.md`。
- **风险**：`skipped_` 语义若过宽，可能掩盖"图断链"错误；需与既有 `finalize` 的严格性权衡。
- **估时**：1-2 天。
- **依赖**：无（与 turn loop 独立）。
