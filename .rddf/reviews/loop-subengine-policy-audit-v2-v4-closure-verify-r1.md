# loop-subengine-policy-audit-v2-v4-closure — 验收报告（verifier，第 1 轮）

- **change**: `loop-subengine-policy-audit-v2-v4-closure`（ADR-0097 V2/V3/V4 证据缺口 + D8 判别力实验）
- **验收对象**: worktree `/workspace/main/HydraForge/.rddf/wt/loop-subengine-policy-audit-v2-v4-closure`（分支 `openspec/loop-subengine-policy-audit-v2-v4-closure`，tip `86896fd2`）
- **判据来源**: `openspec/changes/loop-subengine-policy-audit-v2-v4-closure/proposal.md` §Acceptance（AC-1..AC-5，worktree 权威副本）
- **skill 分流**: **命中** `rdd-verifier`（`iteration.json` tasks_done=9/9、`rddf rdd-verify --dry-run` 列出本 change、skill 可加载）→ 按 SKILL.md v2.0 LLM Verification Protocol 执行
- **机器 verdict（权威）**: `.rddf/state/verifier/.ac-verdict-loop-subengine-policy-audit-v2-v4-closure.json`（schema v3，`codebase_commit=86896fd2…`，`ac_fingerprint=48e08d55…`，`verification_state=passed`，`failed_acs=[]`，状态分布 pass×4 + partial×1）
- **CLI 汇总**: `rddf rdd-verify` ⇒ `✅ aggregate exit 0 (states: ['passed'])`；`iteration.json` `verification.route=archive-ready`、`archive_ready=true`；loop state `route=archive-ready`、`loop_count=0`
- **归档门自检**: `check_archive_readiness(gate_root=worktree, state_root=主仓)` ⇒ `ready=true / archive_ready=true / cache_failed=false / cache_root=主仓`（门根无 cache、canonical 根兜底命中，与契约一致）
- **已用轮次**: 1 / 3
- **结论**: **PASS（AC-1..AC-4 全绿；AC-5 partial —— 未闭合，路由 architect）**

> ⚠️ 文件名带 `-r1` 后缀：分支上已有 builder 写的同名文件 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-verify.md`。
> 主仓若再放同名未跟踪文件，P3 归档的 `_merge_untracked_conflict_check` 预检会**拒绝合并**（"未跟踪工作树文件会被合并覆盖"）⇒
> 本报告用独立文件名，两份并存，互不覆盖。

---

## 1. 逐条判定

### AC-1 V2 错误码端到端 — **PASS**（confidence 0.95）

| 判据要素 | 证据 |
|---|---|
| 两路径不再折叠 `Unknown` | `pdk/loop_agent/src/pdk_entry.cpp`（分支 diff）：新增 `child_result_error_code()`（`error_code.has_value()` ⇒ `error_code_to_string(*error_code)`；`nullopt` ⇒ `"Unknown"`）；`run_execute_plan`（`output["error_code"]`）与 `loop/run` 均改用之；`loop/meta_loop` 与早退路径未动（符合范围） |
| `PermissionDenied` / `ToolNotRegistered` 全链断言 | `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp`：ToolNotRegistered、PermissionDenied（`llama-default` 有 tool 无注册元数据 ⇒ `missing_metadata` ⇒ PermissionDenied）、`nullopt` 负向保留 `Unknown`、`loop/run` 透传、harness 三层 E2E 四处断言（`ToolResult.meta.error_code` / tool message 含码 / `tool.execution.end` args.error_code / `tool.audit.completed` args+meta.error_code） |
| 实测 | `ctest --test-dir build-test -R "test_subengine_error_code_e2e\|test_subengine_policy_matrix\|test_subengine_security_defaults"` ⇒ **3/3 PASS**；全量轮 `test_subengine_error_code_e2e` 亦 Passed |
| 既有 `Unknown` 断言迁移清单 | proposal §Impact 清单逐条命中且**未改**：`test_simple_orchestrator.cpp:176`、`test_tool_result.cpp:59/397`、`test_loop_agent_plugin.cpp:357`、`test_meta_loop_bridge.cpp:588/644` —— 全量 397/397 绿 |

### AC-2 V3 真实嵌套与确定性并发 — **PASS**（confidence 0.9）

| 判据要素 | 证据 |
|---|---|
| 真实父子引擎嵌套链 | `tests/test_subengine_policy_matrix.cpp` 新增 `real parent-child DSLEngine nested denial`：真父子 `DSLEngine` + `inherit_parent_policy` + 共享 policy/transport/sink + origin ⇒ 父侧 transport 拒绝**传导到子**（`child_tool_calls==0`）、`asks==1`、审计 `caller_source` 逐层可辨（`loop/probe:parent` / `loop/run:nested-child`，后者 `policy_result=denied_by_approval`） |
| 确定性并发 | `std::barrier{2}` 双线程同一 `tool_call_id` ⇒ `asks==1`、审计 1 次、`elapsed_ms<5000`、审批 `default_timeout_ms=200`；**全程无 `sleep` 轮询** |
| 实现侧原子化 | `src/modules/executor/node_executor.{h,cpp}`：`SubEngineCallMemo` 增 `in_flight` / `audit_in_flight` / `audit_failed` + `condition_variable`（有界等待 5s，等不到 ⇒ fail-closed 不重复询问/不重复写）；占位移到危险命令守卫**之后**（避免早退留悬空 `in_flight`）；`deny_tool_call` 改为「先写审计 → 再发布结论 → `notify_all`」 |
| fail-closed 覆盖 | 无策略 / 无元数据 / 无 transport 三类仍在表驱动矩阵内（既有覆盖未删）+ `test_subengine_security_defaults` |
| 实测 | `ctest -R test_subengine_policy_matrix` ⇒ Passed |

**caveat**：按 proposal 范围裁决 (a)，**生产 `loop/*` 的父→子策略透传通道不在本 change**（ADR-0097 V3「父拒绝则子拒绝」在生产路径是否整条闭合 ⇒ architect 判）。

### AC-3 V4 实际 loop 路径审计可断言 — **PASS**（confidence 0.92）

| 判据要素 | 证据 |
|---|---|
| 父侧可读 sink | `src/common/policy/execution_policy.h`：`ToolCallContext` 追加 additive 成员 `std::shared_ptr<IAuditSink> subengine_audit_sink`（前置声明，不新增 include）；`pdk_entry.cpp`：`LoopScopeBinding::audit_sink` ← `ctx.subengine_audit_sink` ⇒ `apply_loop_subengine_contract` **优先用父侧 sink**（空 ⇒ 每次调用新建，行为不变） |
| 5 字段可断言 | e2e 用例：实际 `loop/execute_plan`（`caller_source=loop/execute_plan:execute_plan`）与 `loop/run`（`loop/run:run`）路径，父侧 sink `records≥1`，`tool` / `policy_result` / `trace_id` / `tool_call_id` 齐备 |
| 审计明细不进模型可见 JSON | 同用例断言 `out.dump()` 不含 `policy_result` / `caller_source` |
| 写失败 fail-closed | `FailingAuditSink` seam ⇒ `attempts>=1` 且 `error_code==PermissionDenied`（生产 `InMemoryAuditSink::record` 恒 true，未伪造失败） |
| ABI | `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md` ⇒ 判定 **breaking**（发布面 struct 追加成员 ⇒ `sizeof` 变；源码兼容），**如实记录未粉饰** |
| 实测 | `bash tests/test_sync_pdk_contract.sh` ⇒ **4/4 PASS，0 错误** |

### AC-4 D8 判别力实验 — **PASS**（confidence 0.85）

| 判据要素 | 证据 |
|---|---|
| 三突变 ↔ 用例名映射 + 命令/输出落盘 | 分支已提交的 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-verify.md`：① 移除 seam 注入 ⇒ e2e 4 断言红；② PermissionDenied 折叠 ⇒ e2e 红；③ 审计写失败放行 ⇒ e2e/matrix/security_defaults 3 红；每次记命令 + 输出，恢复后重跑全绿 |
| 恢复后干净 | 本次改动 6 个源文件 grep `TODO\|FIXME\|MUTATION\|XXX\|HACK` ⇒ **0 命中**；worktree 干净 |
| 全量不减少 | `ctest --test-dir build-test -LE must_realllm` ⇒ **397/397 PASS，0 failed**（`housekeeping_pdk_closure` 环境 SKIP）；`ctest -N` 总数 **411**（基线 410 +1） |
| sync_pdk | `bash tests/test_sync_pdk_contract.sh` ⇒ 4/4 PASS |
| 验收报告落盘 | 分支内 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-verify.md` 已提交 |
| ship commit 五字段 | `git log -1` ⇒ `[Reverse Indicator]` 含 `new_up` / `old_down(drop_ratio=0%)` / `failure_traces` / `ablation` / `context_ids` |
| 附加 | `openspec validate --specs` ⇒ **139 passed, 0 failed** |

**caveat**：突变复跑由 builder 执行并留痕于已提交的验收报告；**verifier 角色不改实现**，故未重复施加突变，改以「恢复态干净 + 判别断言确实存在于当前源码 + 记录的红输出与当前断言一致」独立佐证。

### AC-5 ADR-0097 回填 — **PARTIAL**（confidence 0.85）⚠️ 未闭合

| 判据要素 | 状态 |
|---|---|
| architect 按 oracle→critic 复审后勾选 V2/V3/V4 | ❌ **未做**：`docs/adr/adr-0097-subengine-capability-approval-audit.md` 的 Verification V2 / V3 / V4 仍为 `[ ]`，头部仍写「V2/V3/V4 未闭合」 |
| 更新 AC 映射 / 证据指针 | ❌ 未做（同上；头部 AC 映射仍指 E3） |
| `.rddf/reviews/` 新复审记录（critic APPROVE） | ❌ 无本 change 的复审记录（现存 `adr-0097-e3-backfill-review.md` 属 E3 回填，2026-12-24） |
| 回填 commit 落盘 | ❌ 未做 |
| builder 侧义务（登记待办、不越权改 ADR） | ✅ 已履行（builder 报告明确记「AC-5 待 architect」） |

**为何记 partial 而非 fail**：proposal §Out of Scope 明文「不改已签批 ADR 正文（ADR-0097 V2/V3/V4 勾选与 AC 映射回填 = architect 侧动作，AC-5 只登记待办）」⇒ 该条是**跨角色依赖**，不是 builder 可修的实现缺口。判 `fail` 会被 `_classify_route` 一律路由回 `rdd-builder`（两类失败都回 builder），把 architect 的活错误回灌进 builder 重试回路并白烧额度。故记 `partial` + 明确 caveat，并在本报告与 verdict cache 中留痕。

---

## 2. 遗留清扫复核（verifier 自查项）

- 本次改动的 6 个源文件（`pdk_entry.cpp` / `execution_policy.h` / `node_executor.{h,cpp}` / 两个测试文件）：`TODO` / `FIXME` / `XXX` / `HACK` / `MUTATION` 标记 **0 命中**；无注释掉的代码块、无临时调试日志。
- 测试文件：无 `SKIP` / `#if 0` / 空 catch；新增用例标签 `[subengine][v2][error-code]` / `[v4][audit]` / `[adr-0097][subengine][matrix][v3][nested|concurrent]`，**不带 `must_realllm`**（真实 LLM 项未新增）。
- 未替换的 mock：无。
- 已知遗留（**登记，不在本 change 范围**，与 builder 报告一致）：
  1. ADR-0097 V3「父拒绝则子拒绝」在**生产 `loop/*`** 路径仍不成立（范围裁决 (a)：生产父策略通道 (b) 另立 ADR/change）⇒ 归 architect 判断是否整条闭合。
  2. `node_executor` 的 `tool_call_count_++` 在并发下为既有数据竞争（E3 遗留，非本 change 引入）。
  3. 独立仓 `hydraforge-pdk` 未重建/未同步（发布面 ABI 已 breaking，需用户确认同步时机）。

---

## 3. 路由建议

| 项 | 路由 | 说明 |
|---|---|---|
| AC-1..AC-4 | — | 已闭合，P3 归档门具备放行条件（`check_archive_readiness` ⇒ `ready=true`） |
| **AC-5** | **architect** | 需切 architect 做 oracle→critic 复审 ⇒ 勾选 ADR-0097 V2/V3/V4 + 更新 AC 映射/证据指针 + 落 `.rddf/reviews/` 复审记录 + 回填 commit；其中 V3 是否整条闭合取决于「生产 `loop/*` 父策略通道」是否纳入（本次裁决 (a) 仅测试侧成立） |
| ABI breaking | 用户 / builder | 发布面 `ToolCallContext` 追加成员 ⇒ `sizeof` 变；独立仓重建与同步时机待用户确认（`scripts/sync-pdk.sh`） |

---

## 4. 复现命令

```bash
# 1) 构建（worktree 内，预算并发）
cd /workspace/main/HydraForge/.rddf/wt/loop-subengine-policy-audit-v2-v4-closure
nice -n 10 cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"

# 2) 全量门禁（411 总数 / 397 有效）
ctest --test-dir build-test -N | tail -2
ctest --test-dir build-test -LE must_realllm -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --output-on-failure

# 3) 定向用例（AC-1 / AC-2 / AC-3）
ctest --test-dir build-test -R "test_subengine_error_code_e2e|test_subengine_policy_matrix|test_subengine_security_defaults" --output-on-failure

# 4) 发布面契约 + spec 基线
bash tests/test_sync_pdk_contract.sh
openspec validate --specs

# 5) verdict（主仓）
rddf rdd-verify            # ⇒ aggregate exit 0 (states: ['passed'])
```
