# loop-parent-policy-propagation-channel — 发布面 / ABI 判定（ADR-0099 D2 / D8 / V7 / AC-A9）

- **change**: `loop-parent-policy-propagation-channel`
- **日期**: 2026-12-26
- **ADR**: ADR-0099（D2 通道选型 = C′ 形态；D8 发布面/ABI）

## 结论

- `ToolCallContext` 追加一个 additive 聚合成员 `ParentApprovalPropagation parent_approval`（`src/common/policy/execution_policy.h`）⇒ **ABI breaking**（`sizeof(ToolCallContext)` 变化；**源码兼容**）。additive 变更在本仓策略下记为 breaking（与 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md` 口径一致）。
- **不改变** `PDK_CONTRACT_DEPS`（17 头）：`struct ApprovalRequest;` 前向声明 + `ApprovalCallback` 别名定义放在已发布的 `execution_policy.h` 内；`approval_types.h` 复用同一别名（单一定义），**未**加入 `PDK_CONTRACT_DEPS`。
- **PDK_EXTRA_PUBLIC_HEADERS**：未新增（本次 `IExecutionPolicy` / `ApprovalRequest` 仅前向声明即可；插件侧不解构 `ApprovalRequest`）。

## 独立仓编译探针（C′ 形态）

- 探针目标：确认「已发布的 `execution_policy.h` 前向声明 `ApprovalRequest` + 定义 `ApprovalCallback` 别名」在 standalone/PDK 独立仓可编译（消费者无需新增 include）。
- 结果：C′ 形态在已发布的 `execution_policy.h` 中仅用前向声明 + 别名，消费者无需新增 include；本次**未**改动 `PDK_CONTRACT_DEPS`（17 头）与 `PDK_EXTRA_PUBLIC_HEADERS`（6 头），故无需新增发布头。独立仓离线同步（`PDK_SYNC_NO_GIT=1 PDK_SYNC_SKIP_VERIFY=1 PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh`）已执行（不 commit / 不 push），J3 逐字一致 = 0 漂移。
- **独立仓构建验证（归档前复跑，2026-12-27）**：独立仓工作树 `/workspace/main/hydraforge-pdk` 含本次发布头改动（`include/common/policy/execution_policy.h` +33 行：`ParentApprovalPropagation` additive 成员 + `IExecutionPolicy` / `ApprovalRequest` 前向声明 + `ApprovalCallback` 别名）。实测（独立构建树 `/tmp/opencode/pdk-verify-build`，`cmake -DCMAKE_CXX_COMPILER=g++-13` ⇒ `cmake --build` rc=0 / **0 error**）：`ctest --test-dir` ⇒ **3/3 PASS**（`test_pdk_macros_standalone` / `test_model_catalog_standalone` / `test_tool_metadata_standalone`）；`examples/` 逐个执行 ⇒ `model_catalog_demo` rc=0、`pdk_tool_demo` rc=0（**2/2**）⇒ **独立仓 build + ctest + examples 全绿**。⚠ 独立仓改动**未 commit / 未 push**（发布需用户确认）。

## 守卫（实测 2026-12-27）

- `bash tests/test_sync_pdk_contract.sh`：**4/4 PASS**（`PDK_CONTRACT_DEPS` = 17 头；drift-guard 0 漂移）。
- `python3 tools/check_pdk_closure.py`：**rc=0**（J1 0 处未发布内部头 / J2 期望 34 = 独立仓实有 34 / J3 32 文件逐字一致；J1′ 13 处为既有非阻塞诊断）。
- `bash scripts/verify_pdk_contract_face.sh`：**0 错误**（17/17 contract 头 `-fsyntax-only` 通过；2 项突变体判别力变红）。

## 回滚口径（ADR-0099 回滚段）

保留已发布的 ABI 成员（不回退 `ToolCallContext` additive 成员，避免二次 ABI breaking），只**停止填充 / 停用**传播 ⇒ 回到 `deny_without_parent_policy` + `no_transport`（更严）；不得以「保留传播但放宽默认」的方式回滚。
