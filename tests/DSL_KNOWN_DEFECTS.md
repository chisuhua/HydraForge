# DSL 已知缺陷登记（known-defect registry）

> **用途**: 让"已知是坏的"变成**可自动翻转的测试**，而不是注释或口头约定。
> **机制**: `KNOWN_DEFECT("id")` 展开为 Catch2 的 `[!shouldfail][known-defect:id]`。
> - 缺陷存在 → 测试失败 → `[!shouldfail]` 视为通过；
> - 缺陷修好 → 测试通过 → Catch2 报 **unexpected pass** → ctest 失败 → 强制更新本表并移除标记。
> **校验**: 本表列出的 id 必须与 `grep -rho 'known-defect:[a-z0-9-]*' tests/ | sort -u` 完全一致。
> **依据**: `.rddf/improvements/dsl-test-first-harness.md`；缺陷详情见 `docs/research/2026-11-27-*.md`。

## 当前登记

| id | 用例 | 修复提案 | 翻转条件（缺陷消失的判据） |
|----|------|----------|------------------------------|
| `assert-jump` | `test_dsl_semantics.cpp` · "assert on_failure jumps forward to the target" | `fix-dsl-assert-jump-target` | 跳转目标解析去掉前导空格，且"被跳过节点"语义落地（`finalize` 不再报 Unmet） |
| `D1` | `test_dsl_semantics.cpp` · "generate_subgraph still runs when the node has a next edge"；`test_generate_subgraph_e2e.cpp` · A | `dsl-generator-loop-hardening` | `rebuild_dynamic_graph` 后新根节点先于主图下游执行（新根插队或 END 延迟） |
| `D2` | `test_generate_subgraph_e2e.cpp` · D | `dsl-generator-loop-hardening` | `/dynamic/**` 的硬 `end` 只结束本图，不终止调度器 |
| `D3` | `test_generate_subgraph_e2e.cpp` · E | `dsl-generator-loop-hardening` | 达到 `max_subgraph_depth` 时返回 success + `terminated_by_budget`，无 Unmet 报错 |
| `D5` | `test_generate_subgraph_e2e.cpp` · F | `dsl-generator-loop-hardening` | 重复 `/dynamic/` 路径在注册阶段被拒绝：错误信息含该路径、含 `duplicate`（或等价文案），且**不再**伪装成 `Unmet dependencies` |
| `termination-mode-top-level` | `test_dsl_semantics.cpp` · "top-level termination_mode: soft is honored as documented" | `dsl-runtime-semantics-defects`（parser 顶层字段透传；`node_factory.cpp:36` 只读 `metadata`） | 顶层 `termination_mode: soft` 生效（不再按 hard 抛 `HardEndException`），与 `docs/specs/dsl.md` §5.6 一致 |
| `fork-branch-multi-node` | `test_dsl_semantics.cpp` · "multi-node fork branch still reports success" | `dsl-runtime-semantics-defects` | 多节点 fork 分支的每个节点都写入 `executed_`，`finalize_execution` 不再报 Unmet（当前只写 `last_node_path`，`topo_scheduler.cpp:406-426`） |

## 已修复（保留记录，不再打标）

| id | 修复 | 证据 |
|----|------|------|
| `agent_loop-mock` | `examples/agent_loop` 两处缺陷：① provider 未解 `CostTrackingDecorator`；② llm_call 节点找不到 `llama-default` LLM tool | 修 `agent_loop.cpp`（解装饰层 + 注册 `ProviderLLMTool`）+ `examples_agent_loop_smoke` 冒烟断言 `Steps executed: 3` |

## 新增 known-defect 的流程

1. 先写**期望行为**的断言（不是现状断言）；
2. 加 `KNOWN_DEFECT("<id>")` 到 `TEST_CASE`，确认当前确实失败（否则它不是缺陷，是测试写错）；
3. 在本表登记：id / 用例 / 修复提案 / 翻转条件；
4. 修复该缺陷的 change 的 AC 必须包含"本表对应行被移除，且用例转为普通测试"。
