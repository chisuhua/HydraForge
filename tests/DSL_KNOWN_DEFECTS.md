# DSL 已知缺陷登记（known-defect registry）

> **用途**: 让"已知是坏的"变成**可自动翻转的测试**，而不是注释或口头约定。
> **机制**: `KNOWN_DEFECT("id")` 展开为 Catch2 的 `[!shouldfail][known-defect:id]`。
> - 缺陷存在 → 测试失败 → `[!shouldfail]` 视为通过；
> - 缺陷修好 → 测试通过 → Catch2 报 **unexpected pass** → ctest 失败 → 强制更新本表并移除标记。
> **校验**: 本表列出的 id 必须与 `grep -rho 'known-defect:[a-z0-9-]*' tests/ | sort -u` 完全一致。
> **依据**: `.rddf/improvements/dsl-test-first-harness.md`；缺陷详情见 `docs/research/2026-11-27-*.md`。

## 当前登记

（当前无 —— 全部已修复；新增缺陷时在下方表格加行，并同步给用例加标记）

| id | 用例 | 修复提案 | 翻转条件（缺陷消失的判据） |
|----|------|----------|------------------------------|

## 已修复（保留记录，不再打标）

| id | 修复 | 证据 |
|----|------|------|
| `assert-jump` | `assert.on_failure` 跳转永久失效（三层：目标带前导空格 / 无短路语义 / `on_failure` 目标被当根节点提前执行） | change `2026-12-09-fix-dsl-assert-jump-target`：`process_jump` 裁剪目标空白 + 短路集合 `skipped_` 并消费出边入度 + `conditional_only_` 排除初始 seed；`finalize` 用 `all − (executed ∪ skipped)`。守卫：`test_dsl_semantics` 的 `[jump]` 6 例全绿（含 3 个新增用例） |
| `D1` 就绪序 | 生成节点带 `next` 时动态图被主图 `/main/end` 抢先终止 → `Unmet dependencies` | `topo_scheduler.cpp`：`check_end_termination` 在**存在未执行 `/dynamic/**` 节点**时延后终止（排序不够：动态图内部节点在根之后入队）；`rebuild_dynamic_graph` 同时把新动态根排到队首 |
| `D2` 动态 END | `/dynamic/**` 的硬 `end` 终止整个调度器 → 后续动态图不执行 | `topo_scheduler.cpp`：`check_end_termination` 对 `/dynamic/` 前缀节点不返回终止（只结束本图） |
| `D3` 预算硬失败 | `max_subgraph_depth` 达上限直接 `Budget exceeded` 失败 | `execution_session.cpp`：该上限改为**优雅收尾**（`success=true` + `terminated_by_budget`）→ `run_main_loop` 直接返回 success（跳过 Unmet 检查）；`ExecutionResult` 增 `terminated_by_budget`（additive） |
| `D5` 重复路径 | 同 `/dynamic/x` 二次注册被静默接受 → 下游派生误导性 `Unmet` | `append_dynamic_graphs` 在**注册阶段**抛可读错误（含路径 + `Duplicate`）；新增 `registered_dynamic_paths_`（不受 rebuild 的 move 掏空影响）；executor 不再吞掉注册异常 |
| `termination-mode-top-level` | 顶层 `termination_mode` 被 parser 丢弃 → 分支内 soft END 按 hard 抛 `HardEndException` | `src/modules/parser/node_factory.cpp`：`parse_context` 把顶层 `termination_mode` 透传进 `metadata`（顶层覆盖 metadata）· 用例 `test_dsl_semantics.cpp` · "top-level termination_mode: soft is honored as documented" / "top-level termination_mode wins over the metadata form" · 提案 `dsl-runtime-semantics-defects` |
| `fork-branch-multi-node` | 多节点 fork 分支的中间节点不进 `executed_` → 整轮 `Unmet dependencies` 失败 | `src/modules/scheduler/topo_scheduler.cpp`：`execute_single_branch` 把分支内每个节点写入成员 `executed_` · 用例 `test_dsl_semantics.cpp` · "multi-node fork branch still reports success" · 提案 `dsl-runtime-semantics-defects` |
| `agent_loop-mock` | `examples/agent_loop` 两处缺陷：① provider 未解 `CostTrackingDecorator`；② llm_call 节点找不到 `llama-default` LLM tool | 修 `agent_loop.cpp`（解装饰层 + 注册 `ProviderLLMTool`）+ `examples_agent_loop_smoke` 冒烟断言 `Steps executed: 3` |

## 新增 known-defect 的流程

1. 先写**期望行为**的断言（不是现状断言）；
2. 加 `KNOWN_DEFECT("<id>")` 到 `TEST_CASE`，确认当前确实失败（否则它不是缺陷，是测试写错）；
3. 在本表登记：id / 用例 / 修复提案 / 翻转条件；
4. 修复该缺陷的 change 的 AC 必须包含"本表对应行被移除，且用例转为普通测试"。
