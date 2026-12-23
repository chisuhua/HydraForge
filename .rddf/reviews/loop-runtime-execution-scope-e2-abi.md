# ABI 判定：loop-runtime-execution-scope-e2

- 日期：2026-12-23
- 基线 ref：`2851bed2`（主线，E2 之前；按 design.md §D6）
- 对比对象：worktree `loop-runtime-execution-scope-e2`（HEAD 3efb8703 + 本次 Task 5/6/7 改动，未提交）
- 报告路径：`.rddf/reviews/loop-runtime-execution-scope-e2-abi.md`

## 结论

**breaking（ABI） / source-compatible（源码层 additive）**

理由：本轮触及的发布面头文件发生了**结构体布局变更（字段追加）**，C++ ABI 不兼容；但均为末尾 additive 字段、默认值保持旧语义，源码侧兼容。

## 触及的发布面头（本轮实际 diff）

| 文件 | 变更 | 发布面属性 | 判定 |
|---|---|---|---|
| `include/agenticdsl/pdk/chat_session.h` | `AgentConfig` 末尾追加 `max_cost_usd/max_llm_calls/max_nodes/max_duration_sec`（默认关闭）；`ChatResult` 末尾追加 `constraint_scope/kind/also/stop_reason/input_tokens/output_tokens/error_code` | PDK 公共头 | **ABI breaking（struct layout）/ source-compatible** |
| `src/common/policy/execution_policy.h` | `ToolCallContext` 末尾追加 `std::shared_ptr<RunLedger> run_ledger`（前向声明；不 include 内部头） | `PDK_HEADER_DEPS`（sync-pdk 合约头） | **ABI breaking（struct layout）/ source-compatible** |

未触及：`ITurnProvider` 虚表、`IBudgetController` 纯虚表（仅新增带默认实现的虚方法 `set_run_ledger` —— 见下）、其他已发布虚接口。

## 额外说明（非发布面 / 注意点）

- `src/modules/budget/budget_controller.h`：`IBudgetController` 新增 `virtual void set_run_ledger(std::shared_ptr<RunLedger>) {}`（**带默认实现，不新增纯虚**，符合 design §D6）；该头不在 PDK 发布面，但若外部有继承该接口的二进制则仍属 ABI 变化（vtable 扩展）。本仓内使用按源码重编译。
- `src/common/runtime/run_ledger.h/.cpp`：新增**内部头/实现**，不进 `PDK_HEADER_DEPS` / `PDK_CONTRACT_DEPS` / `PDK_EXTRA_PUBLIC_HEADERS`。
- `pdk/chat_session/src/agent_harness.h/.cpp`、`pdk/chat_session/src/chat_session.cpp`：内部实现变更，不是发布面。

## 工具/命令（证据）

```bash
# 基线
git show --no-patch --oneline 2851bed2

# 发布面头差异（本 worktree 相对基线）
git diff --name-only 2851bed2 -- include/agenticdsl/pdk/chat_session.h src/common/policy/execution_policy.h
git diff --unified=5 2851bed2 -- include/agenticdsl/pdk/chat_session.h src/common/policy/execution_policy.h

# sync-pdk 合约守卫（结构/依赖）
bash tests/test_sync_pdk_contract.sh

# 独立仓构建（source/build 证据，不替代 ABI 判定）
PDK_SYNC_WORK_DIR=<tmp> PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh
```

## 备注

- “独立仓重构建通过”仅证明**源码/构建**兼容，**不替代** ABI 判定（design §D6 / AC-E2-9）。
- 本判定按“发布头 struct 字段追加 = ABI breaking”保守给出；若下游仅源码依赖并重编译，则不受影响。
