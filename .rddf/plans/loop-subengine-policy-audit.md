# loop-subengine-policy-audit Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use skill_use("execute") to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 收口子引擎安全面 —— 工具面默认 `isolated` + 审批面 fail-closed + 可断言审计（ADR-0097 V1–V6），并交付 **≥20 行两轴真值表**（唯一真值表定义处 = `openspec/changes/loop-subengine-policy-audit/design.md` §4）。

**Architecture:**
- **契约层**（新增内部头）：`src/common/policy/subengine_contract.h` —— `ToolFaceMode` / `SubEngineApprovalMode` / `SubEngineOrigin` / `SubEngineContract` / `IAuditSink`；**不进发布面**（`PDK_*` 清单不动）。
- **注入 seam**：`DSLEngine::apply_subengine_contract()`（`src/core/engine.h`，非发布头）—— 只替换 `approval_handler_` + 记 `audit_sink` / `origin` / `tool_face`；**全局默认 auto-approve 不动**。
- **错误码单点**：`map_denial_to_error_code(DenialReason)`（内部头）—— DSL 路径与 `ToolCallExecutor` 共用；两码经 `ensure_error_envelope` 落到 `meta.error_code`。
- **审计层**：`NodeExecutor::dispatch_to_tool` 的「拒绝 / 执行」出口写 `SubEngineAuditRecord`（5 项固定字段），**不依赖** `ToolCoordinator` / bus。
- **装配层**：`pdk/loop_agent/src/pdk_entry.cpp` 三处 child 创建点（`:485` / `:674` / `:1077`）+ `register_react_support_tools_for_child`（`:236-330`）显式注入契约（isolated / deny / sink / origin）。

**Tech Stack:** C++20 · Catch2（`tests/`）· CMake 3.20+ `target_include_directories`（禁 `include_directories()`）· `nlohmann/json`（既有）· 无新依赖。

**Task → AC 映射：**

| Task | AC | 设计锚点 |
|---|---|---|
| T1 | —（类型基座） | design §3 D1 |
| T2 | AC-E3-2 | design §3 D3 |
| T3 | AC-E3-3 / AC-E3-4 | design §3 D2 |
| T4 | AC-E3-7 / AC-E3-8 | design §3 D4 |
| T5 | AC-E3-1 / AC-E3-3 / AC-E3-6 | design §3 D2 + D6（M1–M4） |
| T6 | AC-E3-5 / AC-E3-6 | design §3 D6（M6） |
| T7 | AC-E3-4 | design §3 D5 |
| T8 | AC-E3-1 / AC-E3-2 / AC-E3-3 | design §4 T1–T13 |
| T9 | AC-E3-4 / AC-E3-7 / AC-E3-8 | design §4 T14–T26 |
| T10 | AC-E3-5 / AC-E3-6 | design §3 D6（M7） |
| T11 | AC-E3-9 / AC-E3-10 | design §3 D8 |

---

## File Structure

### Production Code（新增）

| File | Responsibility |
|---|---|
| `src/common/policy/subengine_contract.h` | 契约类型 + `IAuditSink` + `SubEngineAuditRecord`（内部头，不发布） |
| `src/common/policy/subengine_denial.h` | `DenialReason` 枚举 + `map_denial_to_error_code()`（错误码单点） |
| `tests/test_subengine_policy_matrix.cpp` | 表驱动矩阵（T1–T13）+ 审批传播（T16–T19） |
| `tests/test_subengine_security_defaults.cpp` | 默认安全 / 生成图自签 / 审计字段 / 回滚（T14–T26） |

### Production Code（修改）

| File | Change |
|---|---|
| `src/core/engine.h` / `src/core/engine.cpp` | 新增 `apply_subengine_contract()`（additive）；**不动** `:109-113` / `:468-474` 的全局 auto-approve |
| `src/modules/scheduler/factory.h` | `SchedulerConfig` 增 `audit_sink` / `subengine_origin`（非拥有指针） |
| `src/modules/executor/node_executor.h` / `.cpp` | 审计记录产出 + 拒绝改为产出 `ToolResult`（不抛裸 `runtime_error`）+ 生成图自签不自签 |
| `include/agenticdsl/tools/tool_call_executor.h` | 错误码改调 `map_denial_to_error_code()`（与 DSL 路径同源） |
| `pdk/loop_agent/src/pdk_entry.cpp` | 三处 child 注入契约 + `origin` + 默认 builtin 清理 |

### Tests（修改）

| File | Change |
|---|---|
| `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` | 新增宿主工具默认关闭负向 + `fs/read` ⇒ `ToolNotRegistered` 兼容行（**只增不减**，旧 SECTION 标题逐字保留） |
| `tests/CMakeLists.txt` | 注册 2 个新 test target |

### 报告 / 文档

| File | Responsibility |
|---|---|
| `.rddf/reviews/loop-subengine-policy-audit-abi.md` | ABI 判定（基线 `1a60761e` + 方法 + 结论） |
| `.rddf/reviews/loop-subengine-policy-audit-verify.md` | verifier 验收报告（逐 AC 证据） |

---

### Task 1: 契约类型与内部头（基座）

**Files:**
- Create: `src/common/policy/subengine_contract.h`
- Create: `src/common/policy/subengine_denial.h`

- [ ] **Step 1: Write the failing test** —— 新增 `tests/test_subengine_contract_types.cpp`（最小）：`ToolFaceMode` 默认 `isolated`；`SubEngineContract` 默认 `approval_mode=deny_without_parent_policy`；`DenialReason` → `ErrorCode` 映射（此时函数不存在 ⇒ 编译失败）。
- [ ] **Step 2: Run to verify failure** —— `ctest --test-dir build-test -R test_subengine_contract_types` ⇒ 编译失败（未定义符号）。
- [ ] **Step 3: Implement** —— 写两个内部头（类型 + 枚举 + 映射函数 + `IAuditSink` 接口与 `SubEngineAuditRecord` 5 字段）。
- [ ] **Step 4: Verify pass** —— 同 Step 2 命令 ⇒ PASS；`grep -rn "subengine_contract" scripts/sync-pdk.sh` ⇒ **0 命中**（未进发布面）。
- [ ] **Step 5: Record** —— 在验收报告登记：发布面零变更的证据（grep 结果）。

### Task 2: 错误码单点映射（AC-E3-2）

**Files:**
- Modify: `src/common/policy/subengine_denial.h`
- Modify: `include/agenticdsl/tools/tool_call_executor.h`（`:383-388` 改调映射函数）

- [ ] **Step 1: Write the failing test** —— `tests/test_subengine_denial_mapping.cpp`：`not_registered → ToolNotRegistered`；`denied_by_approval` / `no_transport` / `no_policy` / `missing_metadata` / `denied_by_tool_face` → `PermissionDenied`；`cancelled → Cancelled`；且映射**唯一**。
- [ ] **Step 2: Run to verify failure** —— ⇒ FAIL（映射函数尚未被两处共用）。
- [ ] **Step 3: Implement** —— `tool_call_executor.h` 的 `approval_denied ? PermissionDenied : ToolNotRegistered` 折叠改为调用映射函数（**行为等价**，但单点）。
- [ ] **Step 4: Verify pass** —— 新 test PASS；`grep -rn "approval_denied ?" include/agenticdsl/tools/tool_call_executor.h` ⇒ 0 命中（折叠已消除）。
- [ ] **Step 5: Record** —— 记录「同场景同码」的单点证据。

### Task 3: 注入 seam（AC-E3-3 / AC-E3-4）

**Files:**
- Modify: `src/core/engine.h` / `src/core/engine.cpp`（`apply_subengine_contract`）
- Modify: `src/modules/scheduler/factory.h`（`SchedulerConfig` 增 `audit_sink` / `origin`）

- [ ] **Step 1: Write the failing test** —— `tests/test_subengine_contract_injection.cpp`：构造 child `DSLEngine` → `apply_subengine_contract({isolated, deny_without_parent_policy, policy=nullptr, transport={}, sink, origin})` → 需审批工具调用被拒（**不得**出现 auto-approve 放行）。
- [ ] **Step 2: Run to verify failure** —— ⇒ FAIL（无 seam ⇒ 仍是 auto-approve）。
- [ ] **Step 3: Implement** —— `apply_subengine_contract` 只替换 `approval_handler_`（policy 非拥有；transport 空 ⇒ 不可答复）+ 存 `audit_sink` / `origin` / `tool_face`；`SchedulerConfig` 透传；**不动** `engine.cpp:109-113`。
- [ ] **Step 4: Verify pass** —— 新 test PASS；`git diff src/core/engine.cpp | grep -n "make_test_auto_callback"` ⇒ 仍为 2 处**原样**（全局默认未动）。
- [ ] **Step 5: Record** —— 记录「子引擎路径不再继承 auto-approve」+「全局默认未动」双向证据。

### Task 4: 审计 sink（AC-E3-7 / AC-E3-8）

**Files:**
- Modify: `src/modules/executor/node_executor.h` / `.cpp`（拒绝 / 执行出口写记录；拒绝改产出 `ToolResult`）

- [ ] **Step 1: Write the failing test** —— `tests/test_subengine_audit_sink.cpp`：① 记录 5 字段非空且语义正确；② sink 写失败 ⇒ 危险操作**拒绝**；③ 缺 `trace_id` ⇒ 记 `unavailable`（**不得**伪造）。
- [ ] **Step 2: Run to verify failure** —— ⇒ FAIL（无审计产出）。
- [ ] **Step 3: Implement** —— `dispatch_to_tool` 的拒绝 / 执行出口写 `SubEngineAuditRecord`；拒绝路径改抛/返带 `meta.error_code` 的结果（经 `ensure_error_envelope`）。
- [ ] **Step 4: Verify pass** —— 新 test PASS；`grep -rn "denied by execution policy" src/modules/executor/node_executor.cpp` ⇒ 0 命中（裸 `runtime_error` 已消除）。
- [ ] **Step 5: Record** —— 记录审计字段断言输出。

### Task 5: 三处装配点注入（AC-E3-1 / AC-E3-3 / AC-E3-6）

**Files:**
- Modify: `pdk/loop_agent/src/pdk_entry.cpp`（`:485` / `:674` / `:1077` 之后 + `:236-330` 派生路径）

- [ ] **Step 1: Write the failing test** —— `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 新增 SECTION：`loop/meta_loop` 子引擎内危险工具调用被拒（错误码非 `Unknown`）且审计记录可读。
- [ ] **Step 2: Run to verify failure** —— ⇒ FAIL（子引擎仍 auto-approve）。
- [ ] **Step 3: Implement** —— 三处 child 创建后注入契约（`origin.parent_tool` 分别为 `loop/meta_loop` / `loop/run` / `loop/execute_plan`）。
- [ ] **Step 4: Verify pass** —— 新 SECTION PASS；旧 SECTION **标题逐字仍在**（`git diff --numstat` 只增不减）。
- [ ] **Step 5: Record** —— 登记 M1–M4 迁移状态。

### Task 6: 默认 builtin 清理（AC-E3-5 / AC-E3-6）

**Files:**
- Modify: `pdk/loop_agent/src/pdk_entry.cpp`（`loop/run` / `loop/execute_plan` 子引擎侧清理 `web_search` / `get_weather` / `calculate`）

- [ ] **Step 1: Write the failing test** —— 子引擎内 `web_search` / `get_weather` 不可达 ⇒ `ToolNotRegistered`（与 `fs/*` 同口径）。
- [ ] **Step 2: Run to verify failure** —— ⇒ FAIL（默认 builtin 仍在子 registry）。
- [ ] **Step 3: Implement** —— 与 `apply_meta_loop_tool_whitelist` 同口径清理。
- [ ] **Step 4: Verify pass** —— 新断言 PASS；`loop/meta_loop` 的 `calculate` 白名单行为**不变**（既有断言仍绿）。
- [ ] **Step 5: Record** —— 登记 M6。

### Task 7: 生成图权限不自签（AC-E3-4）

**Files:**
- Modify: `src/modules/executor/node_executor.cpp`（`check_permissions` 与授权路径分离）

- [ ] **Step 1: Write the failing test** —— 生成图声明 `permissions: ["tool:fs/read"]` 而未授权 ⇒ 拒绝（码按 D3 映射）。
- [ ] **Step 2: Run to verify failure** —— ⇒ FAIL（现状抛裸 `runtime_error` / 语义不一）。
- [ ] **Step 3: Implement** —— `check_permissions` 保留为声明校验；授权判定只走注册表元数据 + 策略；拒绝统一走 D3 映射。
- [ ] **Step 4: Verify pass** —— 新断言 PASS；生成图内**已注册且允许**的工具仍可调用（正向）。
- [ ] **Step 5: Record** —— 记录「自签不放大能力」的正负向证据。

### Task 8: 表驱动矩阵测试（AC-E3-1 / AC-E3-2 / AC-E3-3）

**Files:**
- Create: `tests/test_subengine_policy_matrix.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write the failing test** —— 按 `design.md` §4 **T1–T13** 逐行构造（行 id 稳定），断言：预期码 / 审批询问次数 / 审计记录次数 / 审计必填字段。
- [ ] **Step 2: Run to verify failure** —— ⇒ FAIL（矩阵未实现）。
- [ ] **Step 3: Implement** —— 表驱动 harness（行数据与 design §4 逐行对应，**行 id 与表一致**）。
- [ ] **Step 4: Verify pass** —— `ctest --test-dir build-test -R test_subengine_policy_matrix` ⇒ PASS（13/13 行）。
- [ ] **Step 5: Record** —— 记录每行的断言输出（行 id + 码 + 次数）。

### Task 9: 安全默认 / 审计 / 回滚负向测试（AC-E3-4 / AC-E3-7 / AC-E3-8）

**Files:**
- Create: `tests/test_subengine_security_defaults.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write the failing test** —— 按 `design.md` §4 **T14–T26** 逐行构造（生成图自签 / 嵌套父拒绝 / 只问一次 / 并发互不去重 / 深度不漂移 / 无 bus 仍审计 / 缺 sink 构造即拒 / sink 写失败拒绝 / 字段缺失记 unavailable / 取消态 / 回滚无 auto-approve 残留）；并发用**确定性 barrier**（**禁 sleep**）。
- [ ] **Step 2: Run to verify failure** —— ⇒ FAIL（场景未实现）。
- [ ] **Step 3: Implement** —— 补齐场景用例（含嵌套子引擎与并发去重计数）。
- [ ] **Step 4: Verify pass** —— `ctest --test-dir build-test -R test_subengine_security_defaults` ⇒ PASS（13/13 行）。
- [ ] **Step 5: Record** —— 记录每行断言输出 + 静态守卫基线（`uncensored` = 0；`make_test_auto_callback(true)` 命中集合不增）。

### Task 10: 迁移清单与宿主工具默认关闭（AC-E3-5 / AC-E3-6）

**Files:**
- Modify: `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（负向 + 兼容行）

- [ ] **Step 1: Write the failing test** —— `fs/read` / `fs/write` / `shell/exec` 在子引擎内 ⇒ `ToolNotRegistered`；既有 SECTION `ToolNotRegistered: generated graph calls a host tool (fs/read)` **原文保留**。
- [ ] **Step 2: Run to verify failure** —— ⇒ 部分 FAIL（新负向未实现）。
- [ ] **Step 3: Implement** —— 补负向用例；**不改**旧断言正文。
- [ ] **Step 4: Verify pass** —— 新旧用例同时 PASS；`git diff --numstat -- examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` ⇒ 只增不减。
- [ ] **Step 5: Record** —— 登记 M7（依赖全局 auto-approve 的既有测试迁移批次清单 + 期限）。

### Task 11: ABI 判定 + 全量验证 + 治理回填（AC-E3-9 / AC-E3-10）

**Files:**
- Create: `.rddf/reviews/loop-subengine-policy-audit-abi.md`
- Modify: `.rddf/reviews/loop-subengine-policy-audit-verify.md`（verifier 写）

- [ ] **Step 1: Write the failing test** —— 无（验证类任务）。
- [ ] **Step 2: Run to verify failure** —— `bash tests/test_sync_pdk_contract.sh` + `ctest --test-dir build-test -LE must_realllm` ⇒ 先跑一遍取基线。
- [ ] **Step 3: Implement** —— ABI 判定：基线 `1a60761e` + `git diff <base> -- <发布面头清单>` + 独立仓本地重建（`PDK_SYNC_NO_GIT=1`，**不** push）；报告写结论 `compatible` / `breaking`（**如实**）。
- [ ] **Step 4: Verify pass** —— 全量 ctest 全绿（新用例无 `must_realllm`）；独立仓构建 + ctest + examples 通过；三次判别力实验（移除 seam / 折叠错误码 / 审计失败放行）各自**必须**让对应 AC 变红，输出记入验收报告后**恢复实现**。
- [ ] **Step 5: Record** —— ADR-0097 指针回填**登记待办**（architect 侧动作，builder 不改已签批 ADR 正文）；objective §11 台账追加归档条目；ship commit 带 `[Reverse Indicator]` 五字段。

---

## 验证命令汇总

```bash
# 单点验证
ctest --test-dir build-test -R "test_subengine" --output-on-failure
# 发布面 / 契约同步
bash tests/test_sync_pdk_contract.sh
# 全量回归（门禁命令，禁写死并发）
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
ctest --test-dir build-test -LE must_realllm -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
# 独立仓（不 commit / 不 push）
PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh
# 静态守卫
grep -rn "uncensored" src/ pdk/ include/ | wc -l          # 期望 0
grep -rn "make_test_auto_callback(true)" src/ pdk/ include/ examples/ tests/   # 基线清单（不增）
```
