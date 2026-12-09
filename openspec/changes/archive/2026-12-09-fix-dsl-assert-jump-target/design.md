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

## D4 短路集合 `skipped_` 的定义（只取「被放弃的部分」）

**决策**：跳转发生时，**被放弃的部分** `abandoned` =
① 失败节点 `next` 之后（沿 `next` 边前向可达）的分支 ∪ ② **跳转时仍在待跑队列里的兄弟节点**
（跳转会清空队列 —— 既有行为，不快照下来它们会变成假 `Unmet`）；
`skipped_` = `abandoned` 中 未执行 ∧ ≠ target ∧ 不可从 target 到达 者，
再取**死分支闭包**（见 D12）。

**理由**：
- 只沿 `assert.next` 一层会漏（分支会分叉）；所以从 `next` 做**前向可达性**，得到整条被放弃分支。
- **不能**取「全图中不可达的节点」：那会把**环 / 孤立组件**也标成 skipped，
  从而把真实断链静默掩盖成 `success`。这一条是实施时用「跳转 + 无关环」用例抓到的
  （`tests/test_dsl_semantics.cpp` · "a jump does not mask an unrelated cycle"）。
- 再用「从 target 可达」做减法：被放弃分支里若有一部分仍能从跳转目标走到，那部分会正常执行，不能短路。
- **队列兄弟必须计入**：`process_jump` 清空队列是既有行为，若不把它们纳入 `skipped_`，
  它们既没执行也不被短路 ⇒ `finalize` 报假 `Unmet`（critic SHOULD_FIX 2 的用例）。

**被否掉的替代方案**（提案里的方案 B）：把 assert.next 可达节点直接标 executed —— 会掩盖真实断链，
且不解决"这些节点本不该执行"的语义问题。

## D5 短路必须**消费出边入度**（含失败节点自身），否则汇合点被饿死

**决策**：短路时对两类节点都释放出边入度：
1. **被短路节点**（`skipped_`）的 `next` 与 `wait_for` 依赖方；
2. **失败节点自身**（它不会走 `handle_node_completion → update_successors`）。

规则：对端在 `skipped_` 时不递减（它不执行，入度无意义）。

**理由**：
- ① 解决 `a→merge` / `b→merge`：`b` 被短路时 `merge` 的 `in_degree` 差 1 ⇒ 永不执行。
- ② 解决**失败节点直连汇合点**：`validate --next--> proceed` + `repair --next--> proceed`，
  跳转后 `validate` 那条边若不释放，`proceed` 永远不 ready ⇒ 假 `Unmet`
  （critic BLOCKER 1，已用 `jump keeps the shared continuation of the failed node running` 钉住）。

**幂等性**：`mark_skipped` 只对**本次新加入** `skipped_` 的节点释放一次（重复调用不会二次递减），
且派发前会跳过 `skipped_` 节点 —— 否则「两个 assert 共用同一 `on_failure` 目标」场景会二次释放入度。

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

## D10 通过侧对称：assert 通过时 `on_failure` 分支也必须被短路（**实施时发现的 D3 缺口**）

**背景**：D3 只规定「目标不被 seed」。实施 T1.3 用例时发现它**单独不成立**：

- assert 通过 ⇒ 目标不执行 ⇒ ① `finalize` 把它算「未执行」⇒ 假 `Unmet`；
- ② 若目标是汇合点的一条入边来源（`handler → merge`），`merge` 的 `in_degree` 永远差 1 ⇒ `merge` 永不执行。

这不是假想形状：`lib/inference/*.md` 就是 `check_status --on_failure--> handle_error → end_soft` +
`check_status --next--> success_output → end_soft`，`end_soft` 入度 2。

**决策**：与 D5 对称 —— assert **通过**时，把「仅经 `on_failure` 可达」的目标及其**死分支闭包**
标为 `skipped`，并复用同一个 `mark_skipped`（消费出边入度）。

**死分支闭包（D12）**：节点判死的判据是「**所有硬入边来源都已死**」，不是「自身 `in_degree == 0`」。
后者只覆盖第一跳：`handler → cleanup → end` 中 `cleanup` 的 `in_degree` 是 1（来自已死的 `handler`），
用「遇硬入边即停」会让 `cleanup` 被 `handler` 的出边释放**激活并真的执行**
（critic BLOCKER 2；若 `cleanup` 是 `tool_call` / `llm_call` 就是真实副作用 + 上下文污染）。

**嵌套 `on_failure`**：已死的 assert 的 `on_failure` 目标也死（子 assert 不会执行，它的错误处理同样不可达），
但只在该目标「仅经 `on_failure` 可达」（`conditional_only_`）时判死 —— 有硬入边的目标可能被活路径激活。

**不动点**：`add_conditional_targets`（条件目标）与 `expand_dead_closure`（闭包）会互相扩展，
交替到不动点（上限 4 轮）。

**为何用 `conditional_only_` 作入口判据**：如果目标本身有硬入边（正常路径也会到达），那它根本不是
"死分支"，不该被短路 —— 用静态集合判断可避免在运行期猜测"是否还会被激活"。

**被否掉的替代方案**：在 finalize 里把「所有 on_failure 目标」一律视为"可选" —— 那会让
「assert 失败但跳转目标其实没跑」这种真错误被静默放过（掩盖断链）。

## D11 实施中与 `execute_dag_loop`（并行路径）的关系

**事实**：`process_jump` 是**共享实现** —— `execute_dag_loop`（Taskflow 并行）也会走到它，
因此并行路径**也会**执行短路计算（写 `skipped_` / `in_degree_` / `ready_queue_`），
且发生在 worker 线程、**无锁**。该路径改动前已有 `ready_queue_` / `in_degree_` 的既有竞争，
本 change 把竞争面扩大到 `std::set`（节点式容器，并发 insert 是 UB）。

**决策**：**不在本 change 修并行路径的线程安全**，但必须如实登记：
- `execute_parallel` 当前**无生产调用方**（只命中 tests 与自身）⇒ 不构成现实缺陷；
- 并行路径下的短路语义**未定义、未测试**；
- 若要启用并行调度，必须先给调度器加同步或为 `process_jump` 提供不写共享状态的变体（独立 change）。

**为什么不在本轮修**：线程安全改造会触及整个调度器的状态所有权，属独立议题；
本 change 的验收判据（主图语义）不依赖并行路径。

**登记的验证项**：`ctest -R test_execute_parallel` 必须保持绿（既有行为不变）。

## 风险

| 风险 | 缓解 |
|---|---|
| 短路范围算宽 ⇒ 掩盖真实断链 | `skipped_` 只在**发生 jump 的那次 run** 内生效；未覆盖的未执行节点仍报 `Unmet`（D6） |
| `on_failure` 目标不再被 seed ⇒ 既有图行为变化 | 该行为本身是 bug（D3 的影响面证据）；`test_dsl_semantics` 全量 + `test_scheduler` 等回归兜底 |
| 可达性 BFS 在大图上开销 | 只在 jump 时跑一次，O(V+E)，与 `finalize` 的集合差同量级 |
| fork/动态图与 jump 组合 | 本 change 不改 fork/动态图路径；若组合场景出现，按既有 `is_executing_fork_branches_` 守卫各自生效（测试覆盖主图场景，组合场景登记为遗留） |

## D12 死分支闭包（判据：所有硬入边来源都已死，且**排除活节点**）

**决策**：`expand_dead_closure(dead, live)` 迭代到不动点，把满足
「`reverse_edges_[n]` 非空 ∧ 其中每个前驱都 ∈ `dead` 或 ∈ `skipped_` ∧ `n ∉ live`」的节点 `n` 加入 `dead`。
`live` = **从跳转目标可达的节点**（跳转侧）或**从 assert 的 `next` 可达的节点**（通过侧）。

**为什么不能用「自身 `in_degree == 0`」**：那只覆盖第一跳。`handler → cleanup` 里 `cleanup` 的
`in_degree` 是 1（来自已死的 `handler`），于是 `cleanup` 既不在 `conditional_only_` 也不会被判死，
而 `mark_skipped` 释放 `handler → cleanup` 又恰好把它的入度减到 0 ⇒ **它会被激活并真的执行**
（critic BLOCKER 2 实测：`cleanup` 出现在 trace 里）。

**为什么必须排除 `live`**（critic 第 2 轮新 BLOCKER，最隐蔽的失败形态）：
跳转目标的入度**常常只来自被短路节点** —— `check --on_failure--> report` 且 `work --next--> report`，
`report` 的前驱只有已死的 `work` ⇒ 满足「前驱全死」⇒ 被判死 ⇒ `mark_skipped` 写入 `skipped_` ⇒
**派发守卫 `skipped_ → continue` 让它永不执行**，而 `finalize` 因 `skipped_` 抹除返回 `success`
⇒ **错误处理一次没跑却报成功**。同理，两个 assert 共用同一 `on_failure` 目标时，该目标正是本次跳转目标，
也会被 `add_conditional_targets` 误判死。两条都有专门用例钉住。

**为什么不会误杀活分支**：若某节点能从活路径到达，那条活入边的前驱不在 `dead`/`skipped_` 里 ⇒ 不判死；
且 `live` 再做一层排除。`reverse_edges_` 覆盖 `next` / `wait_for` / fork 三类硬边，与 `in_degree_` 的计数来源一致。

**环的处理**：闭包是单调递增的不动点，环内节点要么全部满足（外部入边全死）要么都不满足，不会死循环。

**收敛**：`expand_dead_fixpoint` 让「条件目标」与「闭包」交替到 `size` 不再变化为止（**不设轮数硬上限** ——
深度嵌套的 `on_failure` 链会被硬上限截断而欠扩展）。

**级联边界（如实登记）**：跳转会清空待跑队列，队列里的兄弟节点及其「前驱全死」的下游也会被短路。
即「一次 assert 失败 = 放弃目标子树以外的整个待跑前沿」。这是既有「跳转清空队列」行为的直接后果，
已在 `docs/specs/dsl.md` §5.4 第 3 条写成契约；**不在队列里、也不在被放弃分支里的独立组件仍会报 `Unmet`**
（用例 `a jump does not mask an unrelated cycle` 钉住）。
