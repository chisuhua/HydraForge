# coding-agent-toolcall-delta-progress — 验收报告

- **角色**：verifier（角色内建；`role.json` source=state-file）
- **验收时间**：2026-12-18T07:10:00Z
- **实现锚点**：`openspec/coding-agent-toolcall-delta-progress` @ `57cd99d19c8a9eced76b9a3718192ab994836fbd`
- **判据来源**：`openspec/changes/coding-agent-toolcall-delta-progress/proposal.md` §`## Acceptance`（AC-S1…S8 + AC-F1…F4，共 12 条）
- **verdict cache**：`.rddf/state/verifier/.ac-verdict-coding-agent-toolcall-delta-progress.json`（`verification_state=passed`，`failed_acs=[]`）
- **loop state**：`.rddf/state/verifier/coding-agent-toolcall-delta-progress.json` → `route=archive-ready`，`loop_count=0`
- **已用轮次**：1 / `max_loops=3`

## 逐条判定与证据

| AC | 判定 | 证据摘要 |
|---|---|---|
| AC-S1 | pass | `cloud_adapter.cpp:273-299` 片段到达即回调（释放 `mu_` 后）；adapter 测试 `realtime callback and payload fields`（50ms 夹具，`total_ms - first_ms > 3*50`）；harness e2e 真实链同裕量断言 PASS |
| AC-S2 | pass | adapter `zero-callback paths`（no tools / `enable_streaming=false` + capability-false）；harness `zero-event paths` 六组（含 non-streaming provider / free-text / pure text）均 0 事件；`turn_provider_adapter.cpp:163` 工具+能力门控注册 listener |
| AC-S3 | pass | (a) `progress event does not mean tool executed`：`last_delta < decision < tool.execution.start` 且 `tool.execution.start` 恰 1 次；(b) `out.tool_calls equals non-streaming generate()` PASS；(c) `test_pdk_chat_session_toolcall_streaming` 回归 PASS |
| AC-S4 | pass | harness `failure paths`：aggregate failure → `tool_calls=0` + `run.error` 在 `last_delta` 之后；stream error mid-way → 1 delta 后 `run.error`；cancel → `error_code=="Cancelled"`。adapter 层三条 SECTION 同绿 |
| AC-S5 | pass | `length truncation executes no tools`：`res.success` + `tool_calls=0` + delta 1 条 + `turn.end.decision == respond` |
| AC-S6 | pass | `extension rewrite to respond skips execution`：扩展改 `turn.decision` → `tool_calls=0`、delta 仍 1 条；ADR-0068:206 + `chat-agent-cli.md:104` 明写「只读进度 ≠ 决策」 |
| AC-S7 | pass | `docs/adr/adr-0068-event-emission-contract.md:206` 新增登记行（主题 + 必填字段 + 注明不属扩展事件目录）；`docs/guides/chat-agent-cli.md:100-105` 协议段；`docs/specs/extension-events.md` 未登记该事件；`docs_drift_audit.py` exit 0（0 DRIFT） |
| AC-S8 | pass | `git diff --name-only 6c413004..57cd99d1` 不含 `illm_turn.h` / `llm_types.h` / 任何既有 `PDK_CONTRACT_DEPS` 头；`PDK_SYNC_DRY_RUN=1 tests/test_sync_pdk_contract.sh` 全 PASS（17 头，drift-guard 0 漂移）；`check_pdk_closure.py` exit 0（J1/J2/J3 ✅）；全量 ctest 381/381 |
| AC-F1 | pass | `payload minimal set and ordering`：`turn`/`index`/`arguments_delta` 必填；`tool_call_id`/`name` 空则省略键；`seq`/`tokens`/`usage`/`timestamp` 均不出现；`missing index defaults to 0`（事件恒带 index，无非法 payload） |
| AC-F2 | pass | `decision > last_delta`、`turn_end > last_delta`、`run_done > last_delta`；`mixed round interleaves` 到达序 = token, tool_call, token, tool_call；real chain e2e 裕量 > 3*50 |
| AC-F3 | pass | 总线主题 + ADR 登记行（主题 + 必填字段同写）；`extension-events.md` 未纳入；`illm_turn.h` 未改 ⇒ 无 minor bump / 无三仓同步 |
| AC-F4 | pass | `interleaved indexes attributed per slot`：index 0,1,0,1 交错 ⇒ 事件 `(0,"{\"q\":") (1,"{\"x\":") (0,"\"cat\"}") (1,"1}")` 逐项相等；空片段不发、首片仅 name/id 照发；文档写明忽略空 `arguments_delta` |

## 失败项与路由建议

- **无 AC 失败**。结论：`passed`，route = `archive-ready`，可进 P3 归档。

## 遗留清扫结果

- 本次改动范围（`src/common/llm/**`、`pdk/chat_session/src/agent_harness.cpp`、新增 contract 头、`docs/**`、新增测试）内 grep `TODO` / `FIXME` / `std::cerr` / 临时调试输出 = **0**。
- `tests/test_toolcall_delta_progress.cpp`、`tests/test_pdk_chat_session_toolcall_delta.cpp` 为正式守卫，无 skip 测试、无未替换 mock。
- 已知边界（均非遗留缺陷，已记录于 design）：首片仅带 `name`/`id` 时发出空 `arguments_delta`（文档写明忽略）；未命中 `IToolCallChunkStreamListener` 的旧流保留排空回退路径；listener 异常路径仅代码级处理（design 声明守卫可不覆盖）。

## 已用轮次

- 1 / 3（首次验收通过；无失败回环）

## 修复后复查记录（builder 追加，commit `c7e9267f`）

- critic 第 1 轮 BLOCKER 修复：`IToolCallChunkStreamListener` 补链内能力查询 `supports_tool_call_chunk_listener()`；
  装饰器向下递归转发；适配器以「cast 非空 + 能力查询为真」判定 `used_listener`；返回前 RAII 注销回调；
  新增夹具 `CostTrackingDecorator(NonListenerProvider)`（修复前必红）。
- 新实现锚点：`c7e9267ff1baad705e7db08b007447f57cdbfc98`（verdict cache `codebase_commit` 已同步，`rddf rdd-verify` exit 0）。
- 复跑：`ctest -R 'test_toolcall_delta_progress|test_pdk_chat_session_toolcall_delta'` 2/2 passed；
  `ctest --test-dir build-test -LE must_realllm -j4` 381 passed / 1 skipped（`housekeeping_pdk_closure` 需 PDK_REPO，
  手动 `check_pdk_closure.py` exit 0，J1/J2/J3 绿）；`openspec validate --strict` valid；
  `PDK_SYNC_DRY_RUN=1 tests/test_sync_pdk_contract.sh` 0 错误 / drift-guard 0 漂移。
- 结论不变：12 AC 全 pass，route = `archive-ready`；critic 第 2 轮 APPROVE。
