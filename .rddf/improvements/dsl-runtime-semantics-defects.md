# dsl-runtime-semantics-defects

**优先级**: 🟠 P1（DSL 语义缺陷，非阻塞 Phase 1 开工） | **来源**: Phase 0.7 测试矩阵（`tests/test_dsl_semantics.cpp`）实测发现
**阶段**: pi-alignment Phase 0.7 产出（不占路线图工时；与 `dsl-test-first-harness` 同批发现） | **分类**: dsl-runtime | **类型**: bugfix
**主题**: 两处「规格/契约说支持、实现静默失效」的 DSL 运行时缺陷
**Baseline items**: （无；DSL 运行时缺陷）

## Status: ✅ SHIPPED (2026-11-28，两处缺陷均已修 + known-defect 已翻转)

## Why

Phase 0.7 的语义矩阵在写「期望行为」断言时，实测暴露两处缺陷：

| 缺陷（known-defect id） | 现状 | 影响 |
|---|---|---|
| `termination-mode-top-level` | `docs/specs/dsl.md` §5.6 把 `termination_mode` 列为 `end` 的**顶层**字段，但 `parse_context` 只读 `metadata` 子对象（`src/modules/parser/node_factory.cpp:36`）⇒ 顶层 `termination_mode: soft` 被静默丢弃，分支内按 hard 处理并抛 `HardEndException` | 规格承诺的 `soft` 语义对用户**完全不可达**（只有 `metadata: {termination_mode: soft}` 有效）；错误形态是异常而非可读失败 |
| `fork-branch-multi-node` | `execute_single_branch` 只把分支内节点记入**局部** `branch_executed`；caller 只把 `last_node_path` 写入成员 `executed_`（`src/modules/scheduler/topo_scheduler.cpp:406-426`）⇒ 多节点分支的中间节点在 `finalize_execution` 里被判「未执行」 | **多节点 fork 分支整轮必失败**（`Unmet dependencies or cycles`，本次实测 `Unexecuted b1,b2`）。现有 fork/join 用例之所以绿，是因为 `lib/loop/fork_join.agent.md` 的分支都是单节点 |

两个缺陷都不是"没实现"，而是**实现与规格/直觉不一致且无守卫**——这正是 Phase 0.7 存在的理由。

## What Changes

### 1. 顶层 `termination_mode` 透传（parser）

`parse_context`（`node_factory.cpp`）在读取 `metadata` 之外，把 DSL 规范列出的顶层字段并入 metadata：

- 最小修复：`if (json.contains("termination_mode")) ctx.metadata["termination_mode"] = json["termination_mode"];`
- 要求：顶层与 `metadata` 同时出现时，明确优先级（建议顶层优先，并在 `docs/specs/dsl.md` §5.6 写明）。
- 不要顺手把任意未知顶层字段都塞进 metadata（会把拼写错误变成静默接受）。

### 2. fork 分支节点记入 `executed_`（scheduler）

`execute_single_branch` 每成功执行一个节点就写入成员 `executed_`（或在返回时把整个 `branch_executed` 交回 caller 合并）；保留现有 `update_successors(last_node_path, …)` 的 consumer 推进逻辑不变。

- 要求：单节点分支行为不变（`executed_.insert(last_node_path)` 现在是它的唯一来源）。
- 要求：`finalize_execution` 的 `all_nodes_ - executed_` 口径不变（不要改成按分支排除）。

## Acceptance Criteria

- [ ] `termination_mode: soft` 在**顶层**写法下生效：`tests/test_dsl_semantics.cpp` 的 `top-level termination_mode: soft is honored as documented` 去掉 `KNOWN_DEFECT("termination-mode-top-level")` 后通过。
- [ ] 顶层与 `metadata` 双写时的优先级有测试（新增 1 case）。
- [ ] 多节点 fork 分支成功：`multi-node fork branch still reports success` 去掉 `KNOWN_DEFECT("fork-branch-multi-node")` 后通过。
- [ ] 单节点分支回归：`soft END inside a fork branch ends only that branch` 仍通过；`test_loop_agent_fork_join` 与 `test_fork_join_dsl_real_parallel` 零回归。
- [ ] `tests/DSL_KNOWN_DEFECTS.md` 两行被移到「已修复」，且 `ctest -R housekeeping_known_defects` 通过。
- [ ] `docs/specs/dsl.md` §5.6 写明 `termination_mode` 的写法与优先级（若采纳顶层优先）。

## Capabilities

- `end` 节点的 soft 语义与规格一致（用户不用猜 `metadata:` 包裹）。
- 多节点 fork 分支可用（当前只能靠"分支恰好一个节点"绕过）。
- 两处缺陷由可翻转测试守住，回退即红。

## Impact

- **改动面**：`src/modules/parser/node_factory.cpp`（~3 行）、`src/modules/scheduler/topo_scheduler.cpp`（~2 行）、`tests/test_dsl_semantics.cpp`（去标记 + 1 新 case）、`tests/DSL_KNOWN_DEFECTS.md`、`docs/specs/dsl.md` §5.6。
- **风险**：① 顶层字段透传可能改变既有 DSL 的行为（若有仓库内 DSL 依赖"顶层被忽略"——实测 `lib/**` 无 `termination_mode` 用法）；② `executed_` 写入点变更会影响 `finalize` 的成功判据 → 用 fork/join 既有 2 个测试 binary 兜底。
- **估时**：0.5–1 天（含回归）。
- **依赖**：无；建议在 `dsl-generator-loop-hardening` 之前或同批做（两者都改 END/调度语义，同批可一起验证）。
- **不替代**：D1/D2/D3/D5（`generate_subgraph` 元循环）由 `dsl-generator-loop-hardening` 负责。


---

## 实施记录（2026-11-28）

**修复 1 — parser 顶层字段透传**（`src/modules/parser/node_factory.cpp`）:

```cpp
// 顶层字段透传（docs/specs/dsl.md §5.6：termination_mode 是 end 的顶层字段）
if (json.contains("termination_mode")) {
  ctx.metadata["termination_mode"] = json["termination_mode"];
}
```

- 优先级：**顶层覆盖 metadata**（顶层是更显式写法），已加用例锁定。
- 影响面核查：`lib/**` / `examples/**` 用到的 `termination_mode` 全是 `hard`（= 缺省值）⇒ 行为不变；
  `lib/utils/noop.md` 用的是 `metadata:` 形式 ⇒ 本就生效。**唯一行为变化**是顶层 `soft`（此前被忽略）。

**修复 2 — fork 分支 `executed_` 记账**（`src/modules/scheduler/topo_scheduler.cpp`）:

```cpp
branch_executed.insert(current_path);
executed_.insert(current_path);   // 新增：分支内每个节点写进成员集合
```

- `finalize_execution` 用 `all_nodes_ - executed_` 算未执行集合，此前只记 `last_node_path`
  ⇒ 多节点分支的中间节点被判未执行 → 整轮 `Unmet dependencies` 失败。
- 副作用核查：分支节点在主 ready_queue 里不会被 seed（`build_dag` 显式建 fork→branch 边，
  in_degree > 0），因此写入 `executed_` 不会造成"被跳过"。

**新增用例**（`tests/test_dsl_semantics.cpp`，现 30 cases）:
- "top-level termination_mode: soft is honored as documented"（去掉 known-defect 标记）
- "top-level termination_mode wins over the metadata form"（新，锁优先级）
- "multi-node fork branch still reports success"（去掉标记，改为规范 fork/join 形状：
  `fork.next → join`，分支 `task → mid → join`，`join.wait_for` 指向分支**末端**节点）

**注意（实测发现，写给后续维护者）**: `join.wait_for` 必须指向分支的**末端**节点
（`mid_a`），不能指向分支根（`task_a`）——分支内节点不经主循环的 `update_successors`，
只有分支**最后**执行的节点会触发 `update_successors`，`wait_for` 的 in_degree 才会被抵消。

**验证**: `test_dsl_semantics` 30 cases → 28 passed + 2 failed as expected（D1/assert-jump 属其他提案）；
`tests/DSL_KNOWN_DEFECTS.md` 两个 id 移入「已修复」；`scripts/check-known-defects.py` 两侧一致（5 个 id 仍登记）。
