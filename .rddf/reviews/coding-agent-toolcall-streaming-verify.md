# coding-agent-toolcall-streaming — 验收报告

- **角色**：verifier（`role.json` source=state-file）
- **验收时间**：2026-12-17T03:48:28Z
- **实现锚点**：`openspec/coding-agent-toolcall-streaming` @ `d8004465159daae6c04d3a6079c25cfc07f57c9c`
- **判据来源**：`openspec/changes/coding-agent-toolcall-streaming/proposal.md` §`## Acceptance`（AC-1…AC-15）
- **verdict cache**：`.rddf/state/verifier/.ac-verdict-coding-agent-toolcall-streaming.json`（`verification_state=passed`，`failed_acs=[]`）
- **loop state**：`.rddf/state/verifier/coding-agent-toolcall-streaming.json` → `route=archive-ready`，`loop_count=0`
- **已用轮次**：1 / `max_loops=3`

## 逐条判定与证据

| AC | 判定 | 证据摘要 |
|---|---|---|
| AC-1 | pass | `llm_types.h:132,180` 能力位 + 投影；`cloud_adapter.cpp:859` Cloud 宣告；`turn_provider_adapter.h:28` 构造期缓存；`test_toolcall_streaming_delta` AC-1 case |
| AC-2 | pass | `turn_provider_adapter.cpp:123` 能力位 false 请求前回落；AC-2 夹具（能力表剥离装饰器 + HttpMockServer stream:true=0/stream:false=1）PASS |
| AC-3 | pass | 3 个装饰器条件转发（`cost_tracking_decorator.h:100` / `compliance_decorator.h:98` / `rate_limit_decorator.h:116`）；`turn_provider_adapter.cpp:150` 探测回落；AC-3 guard a/b PASS（真实链命中 + 断链回落、tool_calls 保留、兜底扣费恰 1 次） |
| AC-4 | pass | `cloud_adapter.cpp:319-376` SSE 解析；`tool_call_stream.cpp` 按 index 聚合；交错 index 样例逐字相等 PASS |
| AC-5 | pass | `cloud_adapter.cpp:347` finish_reason 记录；tool_calls/length 尾块与 usage-only 尾块处理 PASS |
| AC-6 | pass | `cloud_adapter.cpp:330` 流内 error 映射；`!is_available()` 返回 `ErrorStream`；两种情形 ok=false PASS |
| AC-7 | pass | 聚合器失败判定（缺 id/name、非法 JSON、index 冲突、空聚合）四形态全部 ok=false PASS |
| AC-8 | pass | `agent_harness.cpp:637` 截断判定前移（清空 tool_calls）；流式/非流式各一例工具执行 0 PASS |
| AC-9 | pass | Harness 工具执行 1 次且参数 q=cat 等值；AC-14 e2e 同样 1 次 |
| AC-10 | pass | `design.md` §2 记录 D2=a1 与备选；`llm_types.h:63` next 签名未变；`sync-pdk.sh` 无 `tool_call_stream`/`IToolCallChunkStream`；`openspec validate` valid |
| AC-11 | pass | 混合轮 5 个 `harness.token.delta` 且首 delta 早于完成；纯工具轮 delta=0；事件主题未新增 |
| AC-12 | pass | `agent_harness.cpp:547` 取消终态映射到 `Cancelled`、`:683` 工具前取消检查；两例取消工具执行 0 PASS |
| AC-13 | pass | `turn_provider_adapter.cpp:35` `completion_chars`；generate / generate_stream 共用；工具轮 completion_tokens>0 且 estimated=true PASS |
| AC-14 | pass | `--enable-streaming`（cli_args_parser.cpp:58,88；main.cpp:1067）；文档 `chat-agent-cli.md:53`；e2e 真实装饰链 stream:true>=1 且 token.delta>0 PASS |
| AC-15 | pass | 既有 ctest（`-LE must_realllm`）：376/377；唯一失败 `housekeeping_stream_redaction_perf` 是 worktree Debug 构建产物计时（主仓 Release 同脚本 158.9us ≤ 500us 通过），非本次代码回归；`test_pdk_chat_session_token_streaming` PASS |

## 失败项与路由建议

- **无 AC 失败**。结论：`passed`，route = `archive-ready`，可进 P3 归档。

## 遗留清扫结果

- 本次改动范围（`src/common/llm/**`、`pdk/chat_session/src/agent_harness.cpp`、`examples/pdk_chat_demo/**`、`docs/guides/chat-agent-cli.md`、新增测试）内 grep `TODO` / `FIXME` / 临时调试输出 = **0**。
- `test_toolcall_streaming_delta.cpp` / `test_pdk_chat_session_toolcall_streaming.cpp` 均为正式守卫，无 skip 测试、无未替换 mock。
- 已知边界（非遗留缺陷，均已登记于 proposal/design）：流式下预算按 `max_tokens` 兜底扣费；断链兜底路径会留 1 次流式请求；tool_call 参数进度事件移出为后续单 `coding-agent-toolcall-delta-progress`。

## 已用轮次

- 1 / 3（首次验收通过；无失败回环）
