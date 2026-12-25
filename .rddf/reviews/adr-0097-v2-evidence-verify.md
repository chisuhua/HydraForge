# ADR-0097 V2 证据补证 — 验收报告（verifier，第 1 轮）

- **任务**: ADR-0097 V2 判据的证据补证（quick 任务；归档后的补证，**不产生 openspec change**）
- **提交面**: `18f0f3d2 test(subengine): ADR-0097 V2 证据补证 —— 两码各走完 harness 四层`（1 文件 +30/-9：`examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp`）
- **判据来源**: ① architect 复审记录 `.rddf/reviews/adr-0097-e3-5-backfill-review.md` §「V2 补证路径（可直接执行）」= 本任务的可判定验收规格；② ADR-0097 Verification V2 判据原文 + D4 两码语义区分；③ AC-1 的「两码全链断言」要求
- **skill 分流**: **未命中** `rdd-verifier`（`rddf rdd-verify --dry-run` ⇒ `No eligible changes to verify (empty queue)`；本任务无 openspec change、无 AC 段、无 P3 归档门）⇒ 走「verifier 产出契约」**本地验收 1–5 步**
- **已用轮次**: 1 / 3
- **结论**: **PASS**（5 条判据全过；无失败项、无路由）

---

## 1. 逐条判定

### AC-V2a 两码各一用例 + 四层断言齐备 — **PASS**

- **要求**（architect 复审记录「V2 补证路径」）：复制现有 harness 用例，输入改 `llama-default`（子引擎 registry 有 tool 无注册元数据 ⇒ `missing_metadata` ⇒ `PermissionDenied`），四处断言改 `PermissionDenied`；**保留**原 `ToolNotRegistered` 用例（两码各一，互不替代）；不得为造码开放宿主转发。
- **证据**:
  - `Read` `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp:194-250` —— helper `check_harness_error_code_chain(tool_name, expected_code)`；四层断言对 `expected_code` 参数化：① `ToolResult.meta.error_code`（`:236`）② tool message 含码（`:240`）③ `tool.execution.end` args.error_code（`:243`）④ `tool.audit.completed` args（`:246`）+ meta（`:248`）。
  - `Read` 同文件 `:252-263` —— 两个 `TEST_CASE`：`check_harness_error_code_chain(f, "foo/not_registered", "ToolNotRegistered")`（`:255`，原用例保留）与 `check_harness_error_code_chain(f, "llama-default", "PermissionDenied")`（新用例）。
  - `Bash` `ctest --test-dir build-test -R test_subengine_error_code_e2e` ⇒ **Passed**；直接跑二进制 ⇒ `All tests passed (62 assertions in 9 test cases)`（补证前 51 assertions / 8 test cases ⇒ **+11 断言 / +1 用例**）。
  - `Bash` `./build-test/examples/pdk_chat_demo/tests/test_subengine_error_code_e2e --list-tests` ⇒ 9 个用例（AC-1 × 6 + AC-3 × 3），标签 `[subengine][v2][error-code][e2e]`，**不带 `must_realllm`**。
- **判定理由**: 两码各自走完同一条 harness 四层链路 ⇒ ADR-0097 V2 的「错误码能穿透 ADR-0023 信封到达 harness/事件/审计」与 D4 的「权限拒绝 vs 工具不存在」区分**在全链上**成立，不再是单码全链。

### AC-V2b 未开放宿主工具转发（D4 保持）— **PASS**

- **证据**: `Bash` `git diff --stat 86896fd2 HEAD -- pdk/loop_agent/src/pdk_entry.cpp src/common/policy/execution_policy.h src/modules/executor/node_executor.cpp src/modules/executor/node_executor.h` ⇒ **空**（生产实现与归档 ship commit `86896fd2` **逐字一致**）；本次提交面 = 1 个测试文件（`git show --stat 18f0f3d2`）。
- **判定理由**: 补证只加测试断言，`fs/*` / `shell/*` 宿主转发面零改动 ⇒ ADR-0097 D4「宿主工具转发默认关闭」保持。

### AC-V2c 未改发布面（ABI 不变）— **PASS**

- **证据**: `Bash` `bash tests/test_sync_pdk_contract.sh` ⇒ **4/4 PASS，0 错误**（drift-guard：所有 contract include 已注册，0 漂移）；`ToolCallContext` 无新增成员 ⇒ 独立仓 `hydraforge-pdk` 无需再同步。
- **判定理由**: 发布面逐字一致 ⇒ E3.5 已记录的 ABI **breaking**（`subengine_audit_sink`）范围不变，本次补证不引入新的 ABI 变更。

### AC-V2d 判别力（消融对照）— **PASS**（含角色边界说明）

- **要求**: 新断言必须能因实现漂移而变红（否则是空断言）。
- **证据**: `Bash` `git log -1 --format=%B 18f0f3d2` ⇒ 记录了消融结果：临时把 `child_result_error_code()` 的 `PermissionDenied` 折叠为 `ToolNotRegistered` ⇒ **新用例四层全红**（`:236/:240/:243/:246/:248`）+ 既有用例 `:151`；恢复后 62/9 全绿。
- **verifier 侧交叉核对**: 记录的红点行号与**当前源码逐字一致** —— `:236` = `CHECK(result.meta.value("error_code", ...) == expected_code)`；`:240` = tool message 含码；`:243` = `tool.execution.end` args；`:246` / `:248` = `tool.audit.completed` args / meta；`:151` = 既有用例 `REQUIRE(out.value("error_code", ...) == "PermissionDenied")`。⇒ 记录的红输出归属当前源码，非旧版本残留。
- **角色边界说明**: 消融由 builder 执行并留痕；**verifier 角色不改实现**（验收时改实现 = 角色污染），故未重复施加突变，改以「实现面与归档 commit 逐字一致（突变已完全恢复）」+「记录红点行号与当前源码逐字一致」两条独立核对佐证。

### AC-V2e 全量门禁不减少 — **PASS**

- **证据**: `Bash` `ctest --test-dir build-test -LE must_realllm`（verifier 独立跑）⇒ **100% tests passed, 0 tests failed out of 397**（rc=0）；`ctest --test-dir build-test -N` ⇒ **Total Tests: 411**（与补证前一致，未增未减）。
- **补强**: 本轮 `housekeeping_pdk_closure`（发布面闭包守卫）在主仓**实跑通过**（补证前在 worktree 内为环境 SKIP）⇒ 独立仓与 monorepo 的发布面一致性守卫真实执行过，不是跳过。

---

## 2. 遗留清扫复核（verifier 自查项）

- 改动文件 `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp`：grep `TODO|FIXME|MUTATION|XXX|HACK|#if 0|空 catch` ⇒ **0 命中**（无半截实现、无注释掉的代码、无临时调试日志）。
- 无被 skip 的测试（无 `SKIP` / `GTEST_SKIP`）；唯一的 `mock` 命中是 `#include "common/llm/mock_provider.h"`（既定测试替身，非未替换的残留 mock）。
- 工作树 `git status` **干净**；`git diff 86896fd2 HEAD` 在 4 个生产实现文件上为**空** ⇒ 消融突变已完全恢复，无实现面漂移。

---

## 3. 失败项与路由建议

- **无失败项**（5/5 判据 PASS）。
- **下游路由**: 本任务通过 ⇒ ADR-0097 V2 的证据缺口已闭合，**可切 architect 回填 V2**（勾选 `[x]` + AC 映射补 AC-1 + 头部状态摘要改为「V1–V6 已闭合（V3/V4 含限定）」+ 更新 `.rddf/reviews/adr-0097-e3-5-backfill-review.md` 的「V2 补证路径」小节为已完成 + AC-5 由 partial 转闭合）。
- **范围外残留**（登记，不在本次验收范围）：① 生产 `loop/*` 父策略透传通道（E3.5 范围裁决选项 b）⇒ 另立 ADR/change（planner 立项）；② 全局 `DSLEngine` 默认 auto-approve（`engine.cpp:113,471-476`）⇒ 本 ADR 范围外，另案。

---

## 4. 复现命令

```bash
cd /workspace/main/HydraForge
ctest --test-dir build-test -R test_subengine_error_code_e2e --output-on-failure
./build-test/examples/pdk_chat_demo/tests/test_subengine_error_code_e2e          # ⇒ 62 assertions in 9 test cases
ctest --test-dir build-test -N | tail -2                                         # ⇒ Total Tests: 411
ctest --test-dir build-test -LE must_realllm -j"$($HOME/.config/opencode/scripts/build-budget.sh)"   # ⇒ 397/397
bash tests/test_sync_pdk_contract.sh                                             # ⇒ 4/4 PASS, 0 错误
git diff --stat 86896fd2 HEAD -- pdk/loop_agent/src/pdk_entry.cpp src/common/policy/execution_policy.h src/modules/executor/node_executor.cpp src/modules/executor/node_executor.h   # ⇒ 空
```
