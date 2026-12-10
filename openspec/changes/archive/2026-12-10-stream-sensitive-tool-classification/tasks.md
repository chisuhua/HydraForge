# Tasks — 工具「输出敏感性」的可机判来源

> 门禁目录：`build-test`。TDD 顺序：先写测试（红）→ 实现（绿）→ 守卫（突变体证明非空）。
> ⚠️ 本文件已按 critic 第 1 轮 REJECT（3 BLOCKER / 7 SHOULD_FIX）**重写**：
> 兜底从「按 category 猜」改为「未表态 ⇒ 敏感」；「能产流」拆成 contextual 生产者 / V1 回放两面。

## 0. 前置（✅）

- [x] 0.1 调研事实基线（design `§D0`，含 **V1 切片回放**这条被第一版漏掉的外发面）。
- [x] 0.2 裁决敏感性来源（design D1 三态 + 未表态⇒敏感；D2 逐条否决 6 个替代方案）。
- [x] 0.3 建 change 工件（`.openspec.yaml` / proposal / design / tasks / specs）。

## 1. 契约层（`src/common/policy/execution_policy.h`，属 PDK_CONTRACT_DEPS）

- [x] 1.1 `ToolMetadata` **末尾追加** `std::optional<bool> sensitive_output;`（`nullopt` = 未表态）。
      ⚠️ 用三态而非 `bool`：裸 bool 下「默认 false」与「显式 false」不可区分 ⇒
      「显式表态才放行」这条 fail-safe 判据无法成立（实测确认）。
- [x] 1.2 `enum class SensitivityBasis { kExplicitTrue, kExplicitFalse, kUndeclared }`
      + `struct ToolSensitivity { bool sensitive; SensitivityBasis basis; }`
      + `inline ToolSensitivity classify_tool_sensitivity(const ToolMetadata&)`（未表态 ⇒ 敏感）。
      ⚠️ 刻意**不**按 category / open_world 兜底 —— 见 design D2 方案 B 的否决理由。
- [x] 1.3 **不得**把判定做成 `ToolMetadata` 的成员函数（会破坏 aggregate 指定初始化）。

## 2. 测试（红 → 绿，已实测）

- [x] 2.1 `tests/test_tool_sensitivity.cpp`（GLOB 自动注册，3 cases / 29 assertions）：
      - 显式 true（ReadOnly 工具）⇒ `{true, kExplicitTrue}`
      - 显式 false（**Execute** 工具）⇒ `{false, kExplicitFalse}` ⇒ 证明「显式表态对兜底有效」
      - 未表态 × 5 个 category ⇒ **全部** `{true, kUndeclared}`
      - `open_world == true` 且未表态 ⇒ 仍 `{true, kUndeclared}`（无「按注解放行」路径）
      - **真实插件元数据**：`shell/exec` / `shell/env` / `shell/which` 三者（不是手搓结构体）
- [x] 2.2 红验证：先跑得到**编译红**（`sensitive_output` / `classify_tool_sensitivity` / `SensitivityBasis`
      均不存在），实现后转绿。⚠️ 如实记录：这是**编译红**，不是断言红（critic 指出的形态差异）。

## 3. 表态现有工具

- [x] 3.1 `pdk/shell_tools/src/pdk_entry.cpp`：`shell/exec` ⇒ `sensitive_output = true`
      （真流式生产者 + 命令执行 ⇒ 输出不可控）。
- [x] 3.2 `shell/env` ⇒ `sensitive_output = true`（`read_only` 但输出即环境变量；
      今天不产流，标注为将来加流式时不被默认漏判）。
- [x] 3.3 `shell/which` ⇒ `sensitive_output = false`（输出只是可执行文件路径；**对照组** ——
      证明「显式 false」这条唯一放行通道真实可用）。
- [x] 3.4 `fs_tools` / `pdk/chat_session` / `src/core/engine.cpp` 的既有注册点**零修改**
      （AC-1：全部编译通过；未表态 ⇒ 按敏感处理，本 change 不消费该结论 ⇒ 行为不变）。
      ⚠️ **登记（不是"将来"）**：`fs/read`（`ReadOnly`）**今天**就能经 V1 回放把文件内容切片写出，
      且未表态 ⇒ 现被判**敏感**（正确侧）。它的闸口责任在 `adr-0072-d1-stream-redaction`。

## 4. 守卫（非空断言，已实测）

- [x] 4.1 `scripts/check-tool-sensitivity.sh`：对每个 `register_tool_function_contextual(` 生产调用点，
      用**括号配对**定位 `ToolMetadata{...}` 块，要求**块内**出现 `sensitive_output`。
      排除清单：`registry.cpp`（定义）/ `secure_tool_registry.cpp`（转发）/ `include/**`（接口）/
      `tests/**`、`examples/**`（fixture）—— 不排除会恒红。
- [x] 4.2 `--self-test`：**2/2 突变体实测变红**（① 删 `shell/exec` 的声明 ② 把声明挪到 metadata 块外）
      + 空变异对照保持绿。突变体 ② 专门证明判据是「块内」而非全文 grep。
- [x] 4.3 注册 ctest `housekeeping_tool_sensitivity`（`tests/CMakeLists.txt`）。
- [x] 4.4 **覆盖边界写进脚本头注释与 spec**：本守卫只覆盖 contextual 生产者；
      V1 切片回放路径归 redaction 闸口。

## 5. 文档

- [x] 5.1 `docs/specs/dsl.md`：登记「输出敏感性」字段 + 三态判定 + **两条限定语**
      （`kUndeclared` ≠ 已验证敏感；`kExplicitFalse` ≠ 已证明安全）。
- [x] 5.2 注解真源处留指针：`execution_policy.h` 的字段注释已写（✅）；另在
      `docs/adr/adr-0091-native-tool-calling-protocol.md` 的注解段补一行指针（**不改决策内容**），
      并**同时**指向父决策 `adr-0072-amendment-d1-scope.md` §D4（风险 owner 在那里）。
- [x] 5.3 ⚠️ **不**把 `sensitive_output` 加进 `tool.execution.start` 的 `annotations` payload
      （design D7；否则改既有事件载荷、与 AC-6 冲突）。

## 6. 门禁与收口

- [ ] 6.1 root `ctest -LE must_realllm`、examples 51/51、evolution 9/9 零回归；
      定向 `test_tool_stream_update` / `test_stream_runtime` / `test_tool_annotations` 必须零断言变化。
- [ ] 6.2 `adr_lint` / `docs_drift_audit` 0/0 / `check_spec_baseline` / `rddf_status` / 索引 /
      `openspec validate --strict`。
- [ ] 6.3 `bash scripts/sync-pdk.sh` 预检（`execution_policy.h` 属契约面）。
      ⚠️ 「非 BREAKING」只主张**源码级**（design D8：按值跨 DSO 传参 ⇒ 部署期 stale `.so` 不在保证内）。
- [ ] 6.4 归档 + 提案 `## Status`（H 提案 A 部分标 PARTIAL，B 部分仍 OPEN）+ 索引同 commit。
