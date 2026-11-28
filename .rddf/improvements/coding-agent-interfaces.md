# coding-agent-interfaces

**优先级**: 🟠 P1 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §I (65-70)
**阶段**: pi-alignment P3（3.1） | **分类**: interface | **类型**: feature
**主题**: print / JSON / RPC / SDK 四种接口共用同一 agent + session
**Baseline items**: #65 #66 #67 #68 #69 #70

## Status: 🔴 OPEN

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
- [ ] RPC：`id` 回显正确；并发两个请求不串话；SIGTERM 有序关闭。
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
