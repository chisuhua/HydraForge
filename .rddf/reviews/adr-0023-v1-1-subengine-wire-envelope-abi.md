# adr-0023-v1-1-subengine-wire-envelope — ABI / 发布面判定

- **change**: `adr-0023-v1-1-subengine-wire-envelope`（ADR-0023 v1.1 V1「子引擎 wire code 端到端信封」补证切片）
- **基线**: `46df1edc`（builder 开工基线 = planner 补「## 关键场景」段后的 main HEAD；见 improvement §change-base）
- **判定**: **breaking**（`ExecutionResult` / `ExecutionSession::ExecutionResult` 末尾追加 `std::optional<std::string>` ⇒ `sizeof` 变；**源码兼容**）
- **方法**: `git diff <base> -- <头清单>` + `scripts/sync-pdk.sh` 发布面清单核对 + **clean 全量重编**（含所有 dlopen 插件如 `LoopAgent`）

## 1. 发布面清单核对

`scripts/sync-pdk.sh` **未改动**（`git diff 46df1edc -- scripts/sync-pdk.sh` ⇒ 空，0 行差异）⇒ 三张发布面清单均不变：

- `PDK_HEADER_DEPS`（7 项，含 `src/core/types/tool_result.h`）
- `PDK_EXTRA_PUBLIC_HEADERS`（7 项）
- `PDK_CONTRACT_DEPS`（17 项）

⇒ **本次改动未新增 / 未删除 / 未修改任何 PDK 独立仓发布面头**，`tests/test_sync_pdk_contract.sh` 的清单口径不变（仍 PASS）。

## 2. 实际触碰的头（`46df1edc` → 工作树）

| 文件 | 是否发布面 | 改动性质 |
|---|---|---|
| `src/core/types/execution_result.h` | 否（不在 `sync-pdk.sh` 任一清单；`include/agenticdsl/**` 下无消费者） | **additive 成员**：结构体末尾追加 `std::optional<std::string> wire_error_code = std::nullopt;`（带默认值）。未改既有成员 / 顺序 / 函数。 |
| `src/modules/scheduler/execution_session.h` | 否（内部头） | **additive 成员**：嵌套 `ExecutionSession::ExecutionResult` 末尾追加同名字段（带默认值）。未改既有成员 / 顺序。 |
| `src/modules/executor/node_executor.h` | 否（内部头） | **新增类型** `ToolFailureWireError : std::runtime_error`（携带 wire 串 accessor）；**新增** `handle_tool_errors_for_test` 窄测试访问口（AC-3 授权面）。既有 `handle_tool_errors` 签名**不变**；既有 `ToolCallDeniedError` 层级**不变**（新异常为**兄弟**派生，非其子类 ⇒ 捕获顺序不破坏既有窄路径语义）。 |
| `src/core/types/tool_result.h` | **是**（`PDK_HEADER_DEPS` 第 6 项 ⇒ 独立仓 `include/core/types/tool_result.h`） | **零改动**：`git diff 46df1edc -- src/core/types/tool_result.h` ⇒ 空。`enum class ErrorCode` 枚举体**逐字相同**（19 值 → 19 值，diff 无输出）；`ProviderNotConfigured` 在该文件出现 **0** 次（非枚举 wire 码，不进枚举面）。 |

其余改动全部位于内部实现 / 测试：`src/modules/executor/node_executor.cpp`、
`src/modules/scheduler/execution_session.cpp`、`src/modules/scheduler/topo_scheduler.cpp`、
`pdk/loop_agent/src/pdk_entry.cpp`（插件实现，`sync-pdk.sh` 不拷 `pdk/loop_agent` ⇒ 非发布面）、
`tests/test_subengine_wire_envelope.cpp`（新）、`tests/test_tool_result.cpp`（仅追加）、
`tests/CMakeLists.txt`（dlopen 先例授权）。

## 3. 布局 / ABI 分析（如实）

- `ExecutionResult` 与 `ExecutionSession::ExecutionResult` 各追加 1 个 `std::optional<std::string>`
  成员（libstdc++ 下 `std::optional<std::string>` 非 storage-reusing 实现 ⇒ 追加 `sizeof` 必增）
  ⇒ **`sizeof` 变** ⇒ 对**以该头编译的既有二进制**为 **binary ABI breaking**
  （按值传该 struct 的调用边界会错位）。
- **源码兼容**：既有源码不改即可重编。新成员带默认值（`std::nullopt`）、**追加在成员末尾**
  ⇒ 既有多处聚合初始化（`topo_scheduler.cpp` / `execution_session.cpp`）不被破坏
  （**由 clean 全量重编实测**，见 §5）。
- 不改变任何既有枚举值（`ErrorCode` 19→19 逐字相同）、不改变任何既有函数签名、
  不新增发布面头 / 发布面符号依赖。
- **为什么必须触碰**（不粉饰为 compatible）：`ExecutionResult.error_code` 是
  `std::optional<ErrorCode>`（封闭枚举）⇒ 任何**非枚举** wire 码（含
  `ProviderNotConfigured`、任意调用方自定义扩展码）在该载体上必被压回 `Unknown`。
  ADR-0023 v1.1 D1 要求「lossless wire string」，跨层传递的唯一既有载体就是
  `ExecutionResult` ⇒ 只能在其末尾**追加**一个并行的 string 载体（append-only，
  不动既有 typed 成员 ⇒ ADR-0094 D3 的 typed 语义与 `is_retryable()` 行为不变）。
- **PDK 独立仓影响**：**无**。发布面清单与 `tool_result.h` 均未改 ⇒ 独立仓消费者
  无需重编、无源码改动。独立仓重建 / 发布不在本 change 范围。

## 4. 残余（不得写成「全链无损」）

- **R1**（`to_tool_result`）：子引擎失败码到 `ToolResult` 的转换路径本切片未改
  （wire 载体只到 `ExecutionResult` + `pdk_entry` 输出点）。
- **R2**（`is_retryable`）：按 P0-8 裁决 **(b) wire-only** —— `ExecutionSession` 捕获新 typed
  异常时**只写** `wire_error_code`，typed `error_code` 保持 `nullopt` ⇒ `is_retryable()`
  行为**不变**（这是**刻意保留**，不是缺陷）。

⇒ 本切片闭合的是 **V1 指定投影面（tool message / end / audit）经 A′ 矩阵**，
**不是**「全链无损」。

## 5. 结论

**breaking**（两个内部公开结构体末尾追加 `std::optional<std::string>` 成员 ⇒ `sizeof` 变；
源码兼容）。PDK 独立仓发布面**零影响**（清单未改、`tool_result.h` 未改）。

**clean 全量重编**（AC-9 要求：禁「只增量编部分 target 就跑测试」）：

```
rm -rf build-test
cmake -S . -B build-test -DAGENTICDSL_BUILD_TESTS=ON
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
```

- **clean 重编 rc**：**0**（`rm -rf build-test` → `cmake -S . -B build-test -DAGENTICDSL_BUILD_TESTS=ON` → `cmake --build build-test -j2` ⇒ rc=0；326 个测试目标全部为本次 clean configure 驱动编译的产物）。
- **同一产物的门禁**：`ctest --test-dir build-test -LE must_realllm -j2 --output-on-failure` ⇒ **100% tests passed, 0 tests failed out of 326**（77.19 sec）；逐项见 `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-verify.md` §AC-9（避免重复构建）。
- **受影响目标（重编覆盖面核对）**：
  - `src/core/types/execution_result.h` ⇒ `src/core/types/budget.h`、
    `tests/test_execution_result_error_taxonomy.cpp`、`tests/test_transition_guard.cpp`
  - `src/modules/scheduler/execution_session.h` ⇒ `src/modules/executor/node_executor.cpp`、
    `src/modules/executor/yield_stream_bridge.h`、`src/modules/scheduler/topo_scheduler.h`、
    `src/modules/scheduler/execution_session.cpp`、`tests/test_module_state.cpp`、
    `tests/test_yield_node.cpp`
  - `src/modules/executor/node_executor.h` ⇒ `src/modules/executor/node_executor.cpp`、
    `src/modules/scheduler/execution_session.cpp`

## 6. 证据

- `git diff 46df1edc -- scripts/sync-pdk.sh` ⇒ 空（0 行）
- `git diff 46df1edc -- src/core/types/tool_result.h` ⇒ 空（发布面头零改动）
- `enum class ErrorCode` 枚举体基线 vs 工作树 `diff` ⇒ **逐字相同**（19 值 → 19 值）
- `grep -c 'ProviderNotConfigured' src/core/types/tool_result.h` ⇒ **0**
- `git diff --stat` ⇒ 9 个 tracked 文件（+109 / −17），另 3 项 untracked
  （`tests/test_subengine_wire_envelope.cpp`、`openspec/changes/adr-0023-v1-1-subengine-wire-envelope/`、
  `.rddf/plans/adr-0023-v1-1-subengine-wire-envelope.md`）
- `grep -rn "#define private public" tests/ src/ pdk/ include/` ⇒ **0**（见 verify 报告 §AC-3）
- clean 全量重编 + `ctest --test-dir build-test -LE must_realllm` ⇒ 见 verify 报告 §AC-9
