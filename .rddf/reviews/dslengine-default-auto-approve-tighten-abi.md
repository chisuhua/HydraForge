# dslengine-default-auto-approve-tighten — ABI / 发布面判定

- **日期**: 2026-12-26
- **change**: `dslengine-default-auto-approve-tighten`
- **依据**: ADR-0098 D2 / 后果章；`docs/adr/adr-0098-global-approval-default-tighten.md`
- **判定**: **发布面（PDK 17 头契约面）不变（compatible）**；**SDK 条件安装路径（`AGENTICDSL_INSTALL_SDK=ON`）⇒ 源码破坏 + ABI 破坏（breaking）**
- **性质**: 已签批 ADR-0098 D2 明文接受的破坏面（「内部接口」口径；非发布面）

## 改动的头文件（`git diff --name-only` ∩ `*.h`）

| 文件 | 改动 | 面 |
|---|---|---|
| `include/agenticdsl/policy/approval_types.h` | 新增 `enum class ApprovalOutcome { approved, denied_by_policy, no_transport, denied_by_approval }` | `include/` ⇒ **SDK 安装**；**非** PDK 17 头 |
| `include/agenticdsl/policy/iapproval_handler.h` | `process_request` 返回类型 `bool` ⇒ `ApprovalOutcome`；include `approval_types.h` | `include/` ⇒ **SDK 安装**；**非** PDK 17 头（但被 `ican...` 见下） |
| `src/common/policy/approval_handler.h` | `process_request` 签名改；私有/成员不变语义 | `src/common/` ⇒ **SDK 安装**（`install(DIRECTORY src/common/ ... common)`） |
| `src/core/engine.h` | 新增公开 `bool set_approval_callback(ApprovalCallback)`；新增私有成员 `explicit_approval_callback_` / `has_explicit_approval_callback_` / `std::atomic<bool> run_in_flight_`（含 `#include <atomic>`） | `src/core/` ⇒ **SDK 安装**；**非** PDK 17 头 |
| `src/core/types/tool_result.h` | `DenialReason` 末尾追加 `denied_by_policy`（值 = 9）；`denial_reason_to_string` / `map_denial_to_error_code` 补 case | **在 PDK 发布面**（`PDK_HEADER_DEPS`：`src/core/types/tool_result.h`）⇒ 判据见下 |

## 逐面判定

### 1. PDK 17 头契约面（`sync-pdk.sh` 的 `PDK_CONTRACT_DEPS`）——**不变（compatible）**

- 实测：`bash tests/test_sync_pdk_contract.sh` ⇒ **4/4 PASS**（Test 1：`PDK_CONTRACT_DEPS = 17 头` 实测 17；Test 4 drift-guard 0 漂移）。
- `IApprovalHandler` / `ApprovalOutcome` **不在** `PDK_CONTRACT_DEPS` / `PDK_EXTRA_PUBLIC_HEADERS` / `PDK_HEADER_DEPS` 三清单 ⇒ 17 头清单**未增未减**。
- `src/core/types/tool_result.h` 属 `PDK_HEADER_DEPS`（随包发布）：本次改动为**append-only 枚举值**（`DenialReason::denied_by_policy` 追加在末尾）⇒ 既有枚举值 0–8 数值不变、`sizeof(DenialReason)` 不变（仍为底层 `int`）⇒ **源码兼容 + ABI 兼容**；新增 `case` 不改变既有函数对既有值的映射。

**独立仓同步证据（2026-12-26）**：

- `PDK_SYNC_NO_GIT=1 PDK_SYNC_WORKDIR=/workspace/main/hydraforge-pdk nice -n 10 bash scripts/sync-pdk.sh` ⇒ **rc=0**（日志 `/tmp/opencode/pdk_sync_offline.log`）：`Copied header dep: include/core/types/tool_result.h`；`Standalone build + tests + examples passed`（独立仓 ctest `3/3`、31 assertions / 4 cases；examples 2 个运行 OK）。**未 commit / 未 push**。
- `python3 tools/check_pdk_closure.py` ⇒ **rc=0**：`## J3 发布面内容一致（monorepo ↔ 独立仓）—— ✅ （检查 32 个逐字复制文件）`（同步前该守卫报 J3 漂移 ⇒ ctest `housekeeping_pdk_closure` 红；同步后绿）。
- 独立仓工作树状态：仅 `M include/core/types/tool_result.h`（+5 行，append-only 枚举值 + case）—— 提交/推送到 `hydraforge-pdk` 需用户确认（未做）。

### 2. SDK 条件安装路径（`AGENTICDSL_INSTALL_SDK=ON`）——**breaking**

依据 `CMakeLists.txt:394-406`：
- `install(DIRECTORY include/ ...)` ⇒ 安装 `agenticdsl/policy/iapproval_handler.h`、`approval_types.h`；
- `install(DIRECTORY src/core/ ... PATTERN "*.h")` ⇒ 安装 `core/engine.h`（类布局变化：新增 2 个成员 + `std::atomic<bool>`）；
- `install(DIRECTORY src/common/ ... PATTERN "*.h")` ⇒ 安装 `common/policy/approval_handler.h`。

| 破坏点 | 类型 | 说明 |
|---|---|---|
| `IApprovalHandler::process_request` 返回 `bool` ⇒ `ApprovalOutcome` | **源码破坏** | 任何 downstream `class X : public IApprovalHandler` 的 override 签名失配（编译期报错）；且 `if (!handler->process_request(...))` 类调用点对 enum class 不合法 |
| 同上 | **ABI 破坏** | 返回类型从 `al`（1 字节）变为 `int`-sized enum ⇒ 与既有编译产物不兼容 |
| `DSLEngine` 类布局（`engine.h` 增私有成员） | **ABI 破坏** | `sizeof(DSLEngine)` 变；SDK 消费者若已编译依赖 `engines` 静态库签名，须重编 |
| `DenialReason` 追加枚举值 | **compatible（additive）** | 见上 |

**SDK 侧缓解**：ADR-0098 D2 已明文接受（`AGENTICDSL_INSTALL_SDK=ON` 是条件安装，非默认 OFF；PDK 独立仓发布面不含这些头）。下游客以 `IApprovalHandler` 实现者须按新签名迁移（或经 `bool` 适配器承接——本 change 只对仓内桩做了适配，未新增公共适配器类；如需要另立 change）。

### 3. 仓内源码破坏点（已逐条适配）

- 8 个测试桩 `bool process_request(...) override` ⇒ 返回 `ApprovalOutcome`（`tests/test_{bus_pattern,composition_pattern,cross_cutting_e2e,cross_cutting_orchestrator,decorator_pattern,gepa_phase2,hook_pattern,mutation_governance}.cpp`）。
- 3 个调用点改 outcome 比较（`src/common/tools/tool_coordinator.cpp`、`src/common/governance/mutation_governor.cpp`、`src/modules/executor/node_executor.cpp`）。
- 1 个调用点显式丢弃 outcome（`src/common/governance/cross_cutting/hook_pattern.cpp` —— V1 简化钩子，语义不变）。
- 全仓 `grep -rn "process_request" --include='*.cpp' --include='*.h'` 复核：无遗漏的 bool 形态调用点。

### 4. 公开 API 增量（`DSLEngine`）

- 新增 `bool set_approval_callback(ApprovalCallback)`（additive 成员函数，仅新增符号 ⇒ 对未引用它的消费者不构成源码破坏）。
- `set_execution_policy(PolicyMode)` 保持 `void` 签名（ADR-0098 D3 规则 1：契约绑定引擎上改为抛 `std::logic_error` —— **行为**变化，非签名变化）。

## 结论

- **发布面（PDK 17 头）**：**不变 / compatible**；`test_sync_pdk_contract.sh` 4/4。
- **SDK 条件安装面**：**breaking（源码 + ABI）** —— 属 ADR-0098 D2 已裁决的接受面，须在 change 的 known breaking changes 中登记（本文件即登记）。
- **既有 `is_retryable` 行为翻转**：`ExecutionResult.is_retryable()` 在 `error_code == nullopt` 时 `return !success`（可重试）；宿主拒绝现产出 `ErrorCode::PermissionDenied` ⇒ 不可重试 ⇒ 依赖「可重试」的既有断言须登记（见 `migration-manifest.md` ④ 栏）。
