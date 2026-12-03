# Pi 对齐验收报告（verifier，2026-12-03）

- **范围**：`origin/main..HEAD` 的 7 个 commit（Pi 对齐 Phase 3.2a → dtor race → V8 → V7 → V5 → 3.1b → 3.2c）
- **角色**：verifier（`role-switch.sh verifier --by user`）
- **分流**：`rdd-verifier` skill **未命中** —— active OpenSpec change = 0 ⇒ P3 archive gate 未触发 ⇒ 走**本地 1–5 步验收**
- **轮次**：1（本地验收；无失败重试）

## 一、判据来源（按优先级）

1. 用户本次明确要求「审查 Pi 对齐所完成的内容」⇒ 判据 = 各 commit 的**承诺行为** + 各 change 的 AC 段。
2. 归档 change 的 AC：`openspec validate --archived --strict` ⇒ **本轮 6 个 change 全 ✓**（`128 passed / 125 failed` 中的 failed 全部是**历史**归档 change，与本批无关）。
3. ADR-0091 §五 的 V5 / V7 / V8 判据：已勾 **3**、未勾 **0**。

## 二、逐条判定（每条 ≥1 条工具证据）

| 判据 | 结论 | 证据 |
|---|---|---|
| 3.2a hook 通路接通（#36） | ✅ | `test_hook_wiring` 11 断言/6 例、`test_hook_wiring_e2e` 30/5、`test_pdk_chat_session_hook_result_rewrite` 7/1 ⇒ 全 exit 0；TSan 下 0 warning |
| dtor race 缺陷 A（先 join input thread 再收尾 timer） | ✅ | `test_chat_session`（含 7.C32-1 churn ×50）33 断言/12 例 PASS；TSan **0 warning** |
| V8 能力位（§二.7.4） | ✅ | `test_agent_harness_capability` 23 断言/4 例；TSan 0 warning |
| V7 协议标注（§二.7.3） | ✅ | `test_pdk_chat_session_protocol_labeling` 36 断言/7 例；TSan 0 warning |
| V5 并行执行（§二.3/§二.7.1/§二.7.2） | ✅ | `test_tool_parallel_execution` 53 断言/6 例（含消融对照 `parallel=false`）；`test_coordinator_backend` 30/5（顺序断言已改为按 `tool_call_id` 配对 + 计数）；TSan 0 warning |
| 3.1b RPC 命令面（#67） | ✅（命令面 22/33，11 条**显式 N/A**） | `test_pdk_chat_demo_rpc_commands` 91 断言/10 例（表驱动 + 8 定向）、`test_pdk_chat_demo_rpc_mode` 43/8；TSan 0 warning；**真实进程 e2e**：`--mode rpc` 实跑输出 ready/get_state/get_available_models/get_commands/clear_queue/unknown_method/shutdown 七行，id 回显与错误码正确 |
| 3.2c Skills frontmatter（#57） | ✅（**部分达成**，见 GAP-2） | `test_skill_frontmatter` 23 断言/5 例；`test_code_review_skill` 15/3 未回归 |
| ADR-0068 附录 A 登记 `tool_call_id`（handoff 的「同批义务」） | ✅ | `adr-0068:198-199` 两行均含 `tool_call_id?` + 配对键说明 |
| 编译 / 静态检查 | ✅ | `cmake --build build-test -j4` exit 0、**0 error**；`adr_lint` ✓；`docs_drift_audit` **0 DRIFT / 0 WARNING**；`gen-improvement-index --check` ✓（99 份一致） |
| 全量回归 | ✅ | core `302/302` PASS；examples `41/41` PASS |
| 归档完整性 | ✅ | 本轮 6 个 change 在 `openspec validate --archived --strict` 中全 ✓（5 文件齐、tasks 全勾） |

## 三、缺口 / 失败项（**2 个，均为「验收债」而非行为缺陷**）

### GAP-1 ｜ RPC「后台路径异常不逃逸」**已实现但无守卫**
- 承诺：OpenSpec `2026-12-03-interfaces-rpc-commands` 的 Requirement「后台路径 MUST NOT 让异常逃逸」。
- 实现：`rpc_handler.cpp` 的 worker 与读线程两处 `try/catch` ⇒ 转成 `ok:false` + `error.code="command_failed"`。
- 证据缺口：全仓 grep `command_failed` **零断言** ⇒ 承诺无回归守卫。
- 路由：**builder**（补一条用例，或把该承诺降级为「实现细节」并从 spec 勾掉）。

### GAP-2 ｜ 3.2c 守卫**注释声称覆盖**「越权工具在子进程侧被拒」，实际只测了 capability 派生
- `test_skill_frontmatter.cpp` 头注释写「越权工具在子进程侧被拒（"tool not allowed"）」，但 5 个用例只断言了 **frontmatter 解析 / 可见性 / capability 派生**。
- 被声称的拒绝逻辑是**既有代码**（`src/modules/skill_interpreter/skill_interpreter.cpp:778`），本轮**未新增端到端断言**。
- 路由：**builder**（补端到端断言，或把注释改成与证据一致的表述）。

### 观察项（非本批责任，不判失败）
1. **`scripts/check-lsp-discipline.sh` exit=2**（`pdk/model_router/*` 的 clangd false positive）—— 这些文件**不在** `origin/main..HEAD` 的 diff 内（`git diff --name-only | grep -c model_router` = 0）⇒ 与本批无关（AGENTS.md 记录的 LSP 缓存类问题；建议 `rm -rf .cache/clangd` 重索引）。
2. **#67 评分未决**：命令面 22/33 + 11 条显式 N/A ⇒ #67 是否升 ✅、Phase 3 出口 O1（53 vs 52）**待作者裁决**（本仓只登记事实与裁决请求）。
3. e2e 副作用：`--mode rpc` 实跑写入了宿主真实会话目录（`~/.hydraforge/sessions/default.jsonl`）—— demo 的默认 persist 行为，**非缺陷**；但 e2e 脚本宜用隔离 HOME（测试套件已是 hermetic）。

## 四、遗留清扫（本轮 diff，7 commits）

| 项 | 结果 |
|---|---|
| TODO / FIXME / XXX / HACK | **0**（2 处命中是注释文案，非未完实现） |
| 临时调试日志（新增 `cerr`/`cout`/`printf`/`LOG_DEBUG`） | **0**（1 处新增 `cerr` 是**产品行为**：WARN 走 stderr，保持「stdout 只放协议」） |
| `SKIP()` / `[!shouldfail]` / `DISABLED_` / `#if 0` | **0** |
| 注释掉的代码块 | **0** |
| 未替换的 mock / 临时替身 | **0**（新增守卫均自备替身，无占位 TODO） |

## 五、结论

**判定：通过（有条件）** —— 6 个 change 的 AC 与 7 个 commit 的承诺**全部有工具证据且全绿**；
两个缺口均为「**承诺 / 注释 > 证据**」的验收债（不影响已实现行为的正确性），须由 builder 补守卫或收敛表述；
无 BLOCKER ⇒ 不需要回滚重做。
