# coding-agent-interfaces

**优先级**: 🟠 P1 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §I (65-70)
**阶段**: pi-alignment P3（3.1） | **分类**: interface | **类型**: feature
**主题**: print / JSON / RPC / SDK 四种接口共用同一 agent + session
**Baseline items**: #65 #66 #67 #68 #69 #70

## Status: 🟡 PARTIAL（3.1 已完整 ship：前半 2026-12-01 + 后半 RPC #67/#68 于 2026-12-02）

**Ship evidence**（`openspec/changes/archive/2026-12-01-interfaces-json/`）：

- ✅ **#65 共用同一 agent/session**：`interactive` / `print` / `json` 三模式共用同一 `ChatSession` +
  事件总线 + 持久化路径，差异只在「输入从哪来、结果写到哪」。非 TTY 自动降级到 `print`；
  死 flag `--offline` 已删除（`--help` 不再撒谎）。
- ✅ **#66 严格 JSONL**：`JsonEventHandler` —— 首行 session header、`seq` 连续、
  `message_update` **delta-only**、`result` / `shutdown` 前 `wait_for_drain()`（否则异步总线会让
  `result` 抢到更小的 `seq`，实测）、stdout 只放协议。
- ✅ **#69 有序关闭**：EOF ⇒ `eof`；第一次信号 ⇒ 优雅退出；**第二次信号 ⇒ `_Exit(130)`**。
- ✅ **#70 SDK `dispose()`**：幂等；取消在途 run、关输入线程、释放 provider/harness；
  之后 `chat()` 恒失败且不再调 provider；demo 在 `dlclose` 插件前显式调用。
- ✅ **2026-12-02 已补：3.1 后半 —— `--mode rpc`（#67/#68）**
  —— `examples/pdk_chat_demo/rpc_handler.{h,cpp}`（新建）：stdin 逐行 JSON 请求 →
  stdout JSONL 响应/事件；**12 个命令**（`prompt` / `steer` / `follow_up` / `abort` /
  `get_state` / `get_messages` / `compact` / `set_model` / `get_tree` / `fork` / `clone` /
  `shutdown`）；`id` **原样回显**（`ok:true`+`result` / `ok:false`+`error{code,message}`），
  事件行**无 `id`**（`type:"event"`）⇒ 消费方可判别。
  守卫 `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_mode.cpp`（8 例 / 43 assertions：
  id 回显 / 未知 method 仍回显 id / 非法输入不抛 / prompt 走 mock / **并发两请求不串话**
  （带外 `get_state` 在 prompt 还在跑时先回）/ abort 带外生效 / steering 入队 / shutdown 收尾）。
  ⚠️ **诚实边界**：Pi 的 RPC 是 **33 个命令**，本批只落地 **12 个** ⇒ **#67 记 🟡（部分）**，
  不是 ✅；**#68 记 ✅**。逐条现状见 as-built §二.8。
  ⚠️ **未做**：standalone PDK 仓库双仓同步（新增 `ChatSession::push_steering` /
  `push_follow_up` 公开 API，ADR-0021 §7）—— 需 `git push`，等用户确认。
- ⚠️ **诚实边界**：`message_update` 是「一轮一条 delta」的诚实版（消费方累加即得全文）。
  真·增量需把 2.3 的 provider 层流式（**零生产调用方**）穿透到 harness —— 独立改进项。

## Why

- `--print` / `-p` 与 `--offline` 在 `cli_args_parser.cpp:42-43` 解析，但 `main.cpp` 零消费——「有 flag 无能力」。
- 无 JSON 事件流：事件日志是纯文本 `[HH:MM:SS] topic: summary`（`event_handler.cpp:94`），脚本无法消费。
- 无 RPC：IDE / 其它语言无法驱动 agent。
- 嵌入 API（`ChatSession`）可用，但没有 `dispose()` / runtime 替换契约，扩展生命周期不明确。

Pi 的判据是「所有接口共用同一 agent 与 session 机制」——不是四套实现。

## What Changes

1. `--print`：一次性执行，输出最终 assistant 文本；error/aborted → 非零退出码；非 TTY 自动降级。
2. `--mode json`：严格 JSONL（只按 LF 切分）；首条 session header；`message_update` delta-only；stdout 只放协议，诊断走 stderr。
3. `--mode rpc`：stdin 命令 + stdout 响应/事件；`id` 关联；最小命令集：`prompt / steer / follow_up / abort / get_state / get_messages / compact / set_model / fork / clone / get_tree / shutdown`。
4. SDK 契约：`dispose()`（中止 + 失效扩展上下文 + 解除订阅）、runtime 替换（new/switch/fork）后的订阅重绑。
5. 统一事件模型：interactive / print / json / rpc 都由同一份事件定义驱动（不各自翻译）。
6. **死 flag 处置**：`--print` 实现；`--offline` **删除**（当前无本地模型路径，保留会误导；未来本地引擎接入时由 `coding-agent-model-metadata` 恢复）。审计 Q4。

## Acceptance Criteria

- [ ] 同一验收任务在 interactive / print / json 三种模式下结果等价（文本与工具序列一致）。
- [ ] `--print` 在 provider 错误时退出码非 0，stdout 无杂讯。
- [ ] JSON 流可被脚本回放：按行解析出 turn/tool 事件，重建工具序列。
- [x] RPC：`id` 回显正确；并发两个请求不串话；SIGTERM 有序关闭。
  > **2026-12-02 兑现**：守卫 `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_mode.cpp`
  > （8 例 / 43 assertions）。「并发不串话」用**顺序**判定：带外的 `get_state`（id=s1）
  > 必然排在排队的 `prompt`（id=p1）**之前**（若实现是全串行则顺序相反 ⇒ 有区分度）。
  > 「SIGTERM 有序关闭」：外部停止信号 ⇒ 收尾行 `reason="signal"`；`shutdown` 命令 ⇒ `reason="command"`。
- [ ] SDK：`dispose()` 后无回调触发（ASan/TSan 0）。
- [ ] `--offline` 不再被解析（`grep -rn '"offline"' src/` = 0）；CLI `--help` 不含该 flag。

## Capabilities

- 可脚本化（CI、批处理）。
- 可被 IDE/其它语言驱动。
- 事件流可回放（测试与审计）。

## Impact

- **改动面**：`examples/pdk_chat_demo/main.cpp`、新增 `modes/`、`pdk/chat_session`（dispose/订阅）。
- **风险**：stdout 协议与现有日志混用会污染；需先分离日志通道。
- **估时**：7 天。
- **依赖**：`coding-agent-turn-loop`、`coding-agent-streaming-real`。
