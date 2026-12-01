# Proposal — Phase 3.1（前半）：print / json 两种接口 + 有序关闭 + SDK dispose

## Why

基线 §I 的 6 条（#65–#70）里，只有 interactive 一种接口是真的：

| 缺口 | 现状 | 后果 |
|------|------|------|
| **#65 共用同一 agent/session** | 只有 interactive + 嵌入 `ChatSession` | 脚本/CI 没有可用的入口 |
| **#66 JSON 事件流** | 事件日志是纯文本 `[HH:MM:SS] topic: summary` | 脚本无法消费；验收脚本只能**抓日志排版**（`phase2-compaction.sh` 的 V19-5 判据就被并发打印坑过一次） |
| **#69 有序关闭** | 有 `app.shutdown` + 信号 flag | 二次信号无「立即退出」；没有统一的 EOF/信号语义 |
| **#70 SDK 边界** | 11 参构造可嵌入 | 没有 `dispose()` ⇒ 宿主卸载插件 `.so` 前无法保证会话已释放 |

`--print` / `--offline` 是**死 flag**（解析了但零消费）—— 这比没有更糟：`--help` 在撒谎。

**D5 已签批**（接口优先级：先 JSON，再 RPC）⇒ 本 change 只做 JSON 侧；`--mode rpc` 与
`#67/#68`（命令面 / id 关联）留给后续 change。

## What Changes

1. **`--print` / `-p`**（#65）：一次性执行。prompt 取自位置参数或整个 stdin；stdout **只输出**
   最终 assistant 文本；失败 → 非零退出；诊断走 stderr。
2. **`--mode json`**（#66）：严格 JSONL（一行一对象，按 LF 切分）。首行 = session header；
   之后 `input` / `message` / `message_update`（**delta-only**）/ `tool_execution_*` /
   `turn_*` / `run_end` / `result` / `shutdown`。stdout 只放协议。
3. **非 TTY 自动降级**：未显式指定模式且 stdin 不是 TTY ⇒ 走 `print`（脚本里不该卡在交互提示上）。
4. **有序关闭**（#69）：EOF / 第一次信号 ⇒ 优雅退出；**第二次信号 ⇒ 立即退出**。
5. **SDK `dispose()`**（#70）：幂等；取消在途 run、关输入线程、释放 provider / harness 引用；
   之后 `chat()` 恒失败（`session disposed`）。demo 在 `dlclose` 插件前显式调用它。
6. **死 flag 处置**：`--offline` **删除**（无本地模型路径，保留会误导）。

## Out of Scope

- **`--mode rpc` / `#67` / `#68`**：D5 规定「先 JSON 再 RPC」；命令面与 `id` 关联是独立 change。
- **真·增量 `message_update`**：harness 的 `ITurnProvider::generate` 是同步契约，2.3 的
  provider 层流式（`CloudStreamingGenerationStream`）至今**零生产调用方**。本 change 的
  `message_update` 是**一轮一条 delta**（累加语义正确、绝不重发全文），
  把「流式 delta 穿透到 harness」记为独立改进项。
- **provider 运行时切换**：`set_model()` 只改生效模型名 + 落 `model_change` entry。
- **3.2 扩展事件面**（#36/#52–#58）：需 D3 签批。

## 验收标准

- [ ] `--mode json`：每行都能被严格 JSON 解析；首行 `type=session`；`seq` 从 0 连续递增；
      `message_update` 的 `seq` **小于**同轮 `result`；stdout 无任何诊断文本。
- [ ] `--print`：stdout 只有最终 assistant 文本（无 `[main]` / 事件日志）；空 prompt ⇒ exit 2；
      运行失败 ⇒ 非零退出。
- [ ] 非 TTY 且未指定模式 ⇒ 输出与 `--print` 逐字节一致。
- [ ] `dispose()`：幂等；释放后 `chat()` 返回 `session disposed` 且不再调用 provider；
      `session.disposed` 事件只发一次。
- [ ] `--offline` 被拒绝（非零退出 + 诊断）。
- [ ] 全量门禁不降（288 → 290）；5 守卫全绿。

## Impact

- **改动面**：`examples/pdk_chat_demo/{cli_options.h,cli_args_parser.{h,cpp},json_event_handler.{h,cpp},main.cpp,CMakeLists.txt}`、
  `include/agenticdsl/pdk/chat_session.h`、`pdk/chat_session/src/chat_session.cpp`、
  `external/cxxopts/cxxopts.hpp`（stub 的「flag 吞掉位置参数」缺陷）、`scripts/acceptance/*.sh`（显式 `--mode interactive`）。
- **行为变更**：非 TTY 且未指定模式时，默认从 interactive 改为 print（roadmap 3.1 明文要求）。
- **数据迁移**：无（协议是新增输出面，会话文件格式不变）。
- **估时**：3 天（3.1 共 6 天，RPC 一半留给后续）。
