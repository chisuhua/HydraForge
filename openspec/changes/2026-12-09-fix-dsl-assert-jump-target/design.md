# Design — `assert.on_failure` 跳转（三层同批修）

## D1 范围：三层必须同批修（不接受「先修空格再看」）

**决策**：本 change 一次性修层 1（目标解析）、层 2（短路语义）、层 3（`on_failure` 目标被当根节点）。

**依据**：探针把失败按层分离后可见，现有 known-defect 用例（`tests/test_dsl_semantics.cpp:133`）
的失败**发生在层 3**（trace = `start, end`，`check` 根本没执行）⇒ 只修 1+2 时它**仍然红**，
"修复后通过"的验收判据无法成立。

**被否掉的替代方案**：

| 方案 | 否决理由 |
|---|---|
| 只修层 1（trim） | 错误从 `Node not found` 变成 `Unmet`（层 2），known-defect 用例仍红 |
| 只修层 1+2 | 层 3 让跳转根本没发生，用例仍红 |
| 分三个 change | 三层的验收判据互相依赖（同一个用例要全绿），拆开后前两个 change 无法独立判定完成 |

## D2 目标解析放在**调度侧**，不改 `node_executor` 的消息格式

**决策**：`process_jump` 对 `substr` 结果做空白裁剪；`node_executor.cpp` 的
`"Assert failed. Jumping to: " + target` **保持不变**。

**理由**：
- 消息是**人类可读文本**，格式未来还会变（加节点名/条件值等）；把解析做成"对 marker 之后的内容 trim"
  对两侧空白、尾随换行都鲁棒，而"把 marker 改成带空格"只对当前这一个格式成立。
- 改消息格式会让 `execution_session` 的 trace `message` 字段变化，扩大可观测面 diff。

**被否掉的替代方案**：把 marker 改成 `"Jumping to: "`（依赖消息恰好多一个空格，脆弱）；
或把跳转目标放进结构化错误（`NodeResult` 加字段）—— 那是更大的 ABI 变更，本 change 不做。

## D3 `on_failure` 是**条件边**：不参与 `in_degree`，但排除出 root seeding

**决策**：
- `parse_node_wait_for_deps` **不**为 `on_failure` 增加 `in_degree`（否则 assert 通过时目标永远不可达 ⇒ 死锁）。
- `seed_initial_ready_queue` **跳过**「是任何节点 `on_failure` 目标」的节点（除非它因 `next`/`wait_for`
  已有 `in_degree > 0`，那本来也不会被 seed）。

**理由**：错误处理分支只在失败时可达，**不应主动执行**。当前行为（无条件先跑）是活 bug：
`lib/` 下 8 个 DSL 的 `handle_error` 节点只有 `on_failure` 一个"入边" ⇒ 今天会被当根节点执行。

**风险与边界**：
- 若某图的 `on_failure` 目标**同时**是正常路径的节点（`in_degree > 0`），行为不变（本来就不 seed）。
- 若某图**只**靠 `on_failure` 到达某个节点，而 assert 通过 ⇒ 该节点不执行 ⇒ 它在 finalize 里算"未执行"。
  这是**正确**语义（错误处理没跑过），且与 `next` 分支未走时的处理一致（见 D5 的 skipped 口径）。

## D4 短路集合 `skipped_` 的定义（可达性，不是"沿 assert.next"）

**决策**：跳转发生时，`skipped_` = `{ n ∈ all_nodes_ | n ∉ executed_ ∧ n ≠ target ∧ n 不可从 target 经 next 边到达 }`。

**理由**：用户写的 `next` 图可能分叉/汇合，用"沿 assert.next 可达"会漏掉从别处汇入的节点。
从**目标**做前向可达性 BFS 得到的是"跳转后仍会执行"的集合，其补集正是"被短路"。

**被否掉的替代方案**（提案里的方案 B）：把 assert.next 可达节点直接标 executed —— 会掩盖真实断链，
且不解决"这些节点本不该执行"的语义问题。

## D5 短路必须**消费出边入度**，否则汇合点被饿死

**决策**：对每个 `s ∈ skipped_`，遍历其 `next`（及 `wait_for` 依赖方）：
若对端 `n ∉ skipped_` ⇒ `in_degree_[n]--`，归零则入队。

**理由**：`a→join` / `b→join` 形状中，`b` 被短路时 `join` 的 `in_degree` 永远差 1 ⇒ 永不执行 ⇒
finalize 报 `Unmet ... [join]`。这是层 2 的**第二个**失败点，只加 `skipped_` 而不消费入度修不掉。

**边界**：只对"对端未短路"的边做递减（对端也短路时递减无意义，且可能误激活）。

## D6 `finalize_execution` 的判定改为 `executed_ ∪ skipped_`

**决策**：`unexecuted = all_nodes_ - (executed_ ∪ skipped_)`；其余判定（预算超限、系统节点排除）不变。

**理由**：`skipped_` 是"控制流明确绕过的节点"，把它与"漏执行的节点"分开，既让跳转可用，
又**保留**了对真实断链的检测（没被 jump 覆盖到的未执行节点仍然报错）。

**不新增公开字段**：`ExecutionResult` 不变；被跳过集合的可观测性靠 trace（它们不出现在 trace 里）。
理由：公开字段是 ABI 面，本 change 不需要它就能满足全部 AC。

## D7 目标不存在：复用既有 `Node not found in map: <path>`

**决策**：`process_jump` 不校验目标是否存在；不存在的目标被 push 后由 `dispatch_ready_nodes`
报 `Node not found in map: /main/nope`（trim 后是**单空格**）。

**理由**：AC 只要求"错误信息含目标路径且无双空格"，复用既有路径改动最小。
已有测试 `assert on_failure with an unknown target fails readably` 覆盖"含路径"，
本 change 把它**加强**为断言单空格形式（`"map: /main/nope"`），从而成为层 1 的 RED→GREEN 守卫。

**被否掉的替代方案**：`process_jump` 返回结构化错误 —— 要改私有方法签名与两处调用点，
换来的只是"多一个更早的错误"，收益不抵改动面。

## D8 状态生命周期与 YIELD 快照

**决策**：`skipped_` 与 `executed_` 同生命周期：
- `serialize_dag_state` / `restore_dag_state` **都**增加 `skipped` 数组（additive JSON key）；
- `restore_dag_state` 里与 `executed_.clear()` 同处清空并回填。

**理由**：YIELD 会快照 DAG 状态并在 `resume_yield` 恢复；若 `skipped_` 不进快照，
"跳转 → YIELD → resume → finalize"会重新把被短路节点判成未执行（假 `Unmet`）。
这与既有 `executed` 的处理对称，改动小。

## D9 已知缺陷登记表的同步（本仓首次「缺陷被修复」闭环）

**决策**：修好后
1. `tests/test_dsl_semantics.cpp` 去掉该用例的 `KNOWN_DEFECT("assert-jump")`；
2. `tests/DSL_KNOWN_DEFECTS.md` 的「当前登记」段删除 `assert-jump` 行；
3. `python3 scripts/check-known-defects.py` 必须通过（两侧 id 集合相等）。

**理由**：`KNOWN_DEFECT` 是 `[!shouldfail]`，缺陷修好后用例会 **unexpected pass** ⇒ ctest 直接红。
登记表与源码标记由 `check-known-defects.py` 双向校验，漏改任一侧都会红 —— 这是本仓第一次
真正走完"缺陷 → 修复 → 摘牌"的闭环，顺带验证该机制可用。

## 风险

| 风险 | 缓解 |
|---|---|
| 短路范围算宽 ⇒ 掩盖真实断链 | `skipped_` 只在**发生 jump 的那次 run** 内生效；未覆盖的未执行节点仍报 `Unmet`（D6） |
| `on_failure` 目标不再被 seed ⇒ 既有图行为变化 | 该行为本身是 bug（D3 的影响面证据）；`test_dsl_semantics` 全量 + `test_scheduler` 等回归兜底 |
| 可达性 BFS 在大图上开销 | 只在 jump 时跑一次，O(V+E)，与 `finalize` 的集合差同量级 |
| fork/动态图与 jump 组合 | 本 change 不改 fork/动态图路径；若组合场景出现，按既有 `is_executing_fork_branches_` 守卫各自生效（测试覆盖主图场景，组合场景登记为遗留） |
