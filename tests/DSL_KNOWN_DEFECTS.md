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

## 已修复（保留记录，不再打标）

| id | 修复 | 证据 |
|----|------|------|
| `termination-mode-top-level` | 顶层 `termination_mode` 被 parser 丢弃 → 分支内 soft END 按 hard 抛 `HardEndException` | `src/modules/parser/node_factory.cpp`：`parse_context` 把顶层 `termination_mode` 透传进 `metadata`（顶层覆盖 metadata）· 用例 `test_dsl_semantics.cpp` · "top-level termination_mode: soft is honored as documented" / "top-level termination_mode wins over the metadata form" · 提案 `dsl-runtime-semantics-defects` |
| `fork-branch-multi-node` | 多节点 fork 分支的中间节点不进 `executed_` → 整轮 `Unmet dependencies` 失败 | `src/modules/scheduler/topo_scheduler.cpp`：`execute_single_branch` 把分支内每个节点写入成员 `executed_` · 用例 `test_dsl_semantics.cpp` · "multi-node fork branch still reports success" · 提案 `dsl-runtime-semantics-defects` |
| `agent_loop-mock` | `examples/agent_loop` 两处缺陷：① provider 未解 `CostTrackingDecorator`；② llm_call 节点找不到 `llama-default` LLM tool | 修 `agent_loop.cpp`（解装饰层 + 注册 `ProviderLLMTool`）+ `examples_agent_loop_smoke` 冒烟断言 `Steps executed: 3` |

## 新增 known-defect 的流程

1. 先写**期望行为**的断言（不是现状断言）；
2. 加 `KNOWN_DEFECT("<id>")` 到 `TEST_CASE`，确认当前确实失败（否则它不是缺陷，是测试写错）；
3. 在本表登记：id / 用例 / 修复提案 / 翻转条件；
4. 修复该缺陷的 change 的 AC 必须包含"本表对应行被移除，且用例转为普通测试"。
