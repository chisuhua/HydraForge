# fix-dsl-assert-jump-target

**优先级**: 🟠 P1（DSL 控制流正确性） | **来源**: `docs/research/2026-11-27-dsl-agent-loop-feasibility.md` §六（运行时实验发现）
**阶段**: pi-alignment Phase 0/1（可与 turn loop 并行） | **分类**: dsl-runtime | **类型**: bugfix
**主题**: `assert.on_failure` 跳转永久失效（目标路径带前导空格）+ 跳转后的"被跳过节点"未定义
**Baseline items**: （无；DSL 运行时正确性）

## Status: 🔴 OPEN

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

## What Changes

1. 修跳转目标解析：`process_jump` 对 `target` 做 `trim`（或把 marker 改成 `"Jumping to: "`），并加显式测试。
2. 定义跳转语义（二选一，需在 change 内决策）：
   - **方案 A（推荐）**：跳转发生即视为"该分支被短路"，把从 assert 到目标之间不可达的节点标记为 `skipped_`，`finalize_execution` 允许 `skipped_` 中的节点未执行；同时要求最终必须到达某个 `end`（或显式 `jumped_out` 标志）。
   - **方案 B**：跳转时把"本应沿 assert.next 可达的节点"全部标记为 executed（语义更宽松，但会掩盖真实断链）。
3. 补 3 类测试：
   - 前向跳转到合法节点 → 成功且目标执行；
   - 跳转目标不存在 → 可读错误（不是双空格）；
   - 跳转后 `finalize` 判定符合所选语义。
4. 文档：`docs/specs/dsl.md` 补 `assert.on_failure` 的跳转语义与限制（仅前向；不可用于构造循环）。

## Acceptance Criteria

- [ ] `assert(condition=false, on_failure=/main/end)` 的 DSL 运行成功，`end` 节点执行。
- [ ] 被跳过节点不再触发 "Unmet dependencies or cycles"（按所选语义）。
- [ ] 跳转目标拼写错误时，错误信息包含目标路径且无双空格。
- [ ] 新增测试在修复前失败、修复后通过（RED → GREEN 可复现）。
- [ ] 既有 assert 测试（`tests/test_*` 中 assert 相关）不回归。

## Capabilities

- `assert` 守卫可用于"失败早退"（例如静态展开 ReAct 的提前结束）。
- 为后续任何控制流增强（条件分支/循环）建立正确的跳转语义。

## Impact

- **改动面**：`src/modules/scheduler/topo_scheduler.*`（process_jump / finalize / skipped 集合）、`src/modules/executor/node_executor.cpp:369`（消息格式）、`docs/specs/dsl.md`。
- **风险**：`skipped_` 语义若过宽，可能掩盖"图断链"错误；需与既有 `finalize` 的严格性权衡。
- **估时**：1-2 天。
- **依赖**：无（与 turn loop 独立）。
