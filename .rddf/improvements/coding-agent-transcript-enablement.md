# coding-agent-transcript-enablement

**优先级**: 🟠 P1 | **来源**: `coding-agent-harness-transcript-topics` 的 **D 条**（该提案的 C 裁决已于 2026-11-30 落定：`harness.*` 不落 transcript）
**阶段**: pi-alignment Phase 1 收尾（行为变更） | **分类**: agent-runtime | **类型**: feature
**主题**: 在 chat 路径启用 `SessionWriter`（transcript 落盘），补齐 `conversation.*` 的发射方，并修掉该 sink 的析构/隔离缺陷
**Baseline items**: 无（Pi 70 条之外）

## Status: ✅ SHIPPED（2026-11-30）

> **实现**：`SessionWriter` 修订阅 token / `stop()` drain+unsubscribe / session 过滤 / 0700-0600 权限；
> `SessionConfig::enable_transcript`（默认关）+ `transcript_dir`；ChatSession 自持 writer 并在 `load_from_disk` 后重建；
> `conversation.user_message|assistant_message` 发射（payload 自带 `session_id`）；
> `ChatSession::flush_transcript()` = `wait_for_drain()` + `flush_sync()`；demo `--transcript`。
> **测试**：`tests/test_pdk_chat_session_transcript.cpp` 7 例（默认关 / 行内容 / C 裁决守卫 / 单 writer / 跨会话隔离 /
> 失败轮 / 权限）；全量 **280/280 PASS**；`--mock` 验收冒烟 OK；真跑 `--transcript --mock` 实测落盘
> `<HOME>/.hydraforge/sessions/transcripts/sess_<hex>.v1.jsonl`。
> **OpenSpec**：`openspec/changes/archive/2026-11-30-transcript-enablement/`（5 文件，strict valid）。

> **来源链路**：ADR-0090 §二.6 的 `harness.*` 落盘裁决为否（2026-11-30，见该 ADR「修订记录 2026-11-30」）；
> 但「transcript 到底有没有人写」是**另一件事**：`DSLEngine::enable_session_writer()`（`src/core/engine.cpp:228`）
> 全仓**零生产调用方**，demo 也未构造 `SessionWriter` ⇒ 今天 chat 路径**不产出任何 transcript**。

### metis 结论（2026-11-30，session `ses_dd3370af6ffeE2dFZtfiftN1e7`）

首轮 gap 分析给出 **8 项 P0 + 7 项 P1**，其中 4 项直接改变了实现形态。全部处置如下：

| # | finding（已核实） | 处置 |
|---|------------------|------|
| P0-1 | `session_id` 有三个候选（`ChatSession::session_id()` / `SessionManager` 的 `default` / `ToolCoordinator` 的 `default`），AC 不指定则实现任选都能「过」 | 统一为 **`ChatSession::session_id()`**；并在 payload 内写 `session_id` |
| P0-2 | 同目录冲突：`list_sessions()` 按 `.jsonl` 收集 ⇒ `.v1.jsonl` 被当成假会话（stem = `<id>.v1`）；`cleanup_stale()` 的 ext 白名单含 `.jsonl` ⇒ 会删 transcript，且 `keep_session_id` 保护对 `<id>.v1` 恒不成立 | transcript 默认落 **`<persist_dir>/transcripts/`**（独立子目录），不动 `list_sessions`/`cleanup_stale` |
| P0-3 | `SessionWriter` **不做 `~` 展开** ⇒ 传原始 `persist_dir` 会落到 cwd 下 `./~/` | 传 `persist_dir_expanded` / `expand_home(transcript_dir)` |
| P0-4 | **析构 UAF**：`subscribe_to_bus()` 丢弃 token，`stop()` 不 unsubscribe、不 `wait_for_drain()` ⇒ ChatSession 先死后仍被 bus 回调（且停机丢尾批） | 见 What Changes 3（存 token + drain → unsubscribe → join → flush） |
| P0-5 | writer 只按 topic 过滤，**不按 session 过滤** ⇒ 同一 bus 上多会话互相写 | 按 `payload.meta.session_id` 过滤（缺失则接受），并加隔离测试 |
| P0-6 | 异步 flush 与 `read()` 无同步 ⇒ 测试必 flaky | `ChatSession::flush_transcript()` 公开方法（转调 `flush_sync()`），测试先 flush 再 read |
| P0-7 | 「两次 chat 不抛 already enabled」是恒真弱 AC；真正的错误是惰性重建 writer ⇒ 双订阅、行数翻倍 | 改为「连续 3 次 chat ⇒ `role=user` 行数 == 3 且 writer 实例数 == 1」 |
| P0-8 | C 裁决守卫写成 `type ∉ {harness_*}` 恒真（`type` 只有 5 个值） | 改为「白名单 13 项且不含 `harness.*`」+「payload 不含 `harness.` 前缀」+「`type` ∈ 5 值」 |
| P1-9 | 「对话 + LLM + 工具行可回放」是超额声明（harness 模式只有 `conversation.*`） | Capabilities 降级并分路径列明 |
| P1-10 | payload schema 未定义；`SessionWriter` 只写 `event.payload.data`（**meta 被丢弃**） | `session_id` 写进 `data`；ADR-0068 附录 A 按三列表登记 |
| P1-11 | 「响应非空」未定义；失败路径未定义 | 定义：非空白才算非空；`success==false` 不发 assistant 行 |
| P1-12 | transcript 含用户输入/模型输出，权限无保证 | 目录 0700 + 文件 0600（stat 断言） |
| P1-13 | demo 硬编码开启会让每次跑都写盘 | 改为 CLI `--transcript`（默认 false，与库默认一致） |
| P1-15 | `SessionWriterConfig::session_writer_enabled` **未被 ctor 读取**（装饰品） | gate 只放 `ChatSession::enable_transcript`；在该字段加注释说明现状 |
| P2-16/17 | 多 writer 同文件 / rotation 残留 | 写入「已知边界」，本提案不修 |

## Why

**层 1：现状（可复核）**

1. `SessionWriter` 已完整实现（白名单过滤 + 异步 flush + rotation），但**无生产调用方**：
   `DSLEngine::enable_session_writer()` 只有定义与声明。
2. 白名单 13 项（`session_writer.cpp:31-48`）里的 `conversation.user_message` / `conversation.assistant_message`
   **零生产者**（全仓仅命中 `session_writer.cpp` 自身；ChatSession 发的是 `user.input`）⇒ 即使启用，transcript 里也没有一条「对话」行。
3. sink 自身有两处缺陷（metis P0-4/P0-5）：订阅 token 丢弃 + `stop()` 不 drain/unsubscribe（UAF 与丢尾批）；
   且不按 `session_id` 过滤（与 ADR-0079 D6「只写当前会话相关事件」不符）。

**层 2：为什么单独成一个提案**

- ADR-0090 的 C 裁决只回答「`harness.*` 落不落白名单」，不回答「transcript 是否启用」；两者绑死会让未来改任一项都要动另一项。
- 启用属**行为变更**（磁盘产生新文件），必须 opt-in（fail-safe，AGENTS.md 模式 #5）。

**层 3：与 C 裁决的边界（写死）**

- **不新增任何 `harness.*` 主题**（C 裁决）；验证方式见 AC 的守卫断言。
- 不改 ADR-0079 v1.1 D6 的 13 主题表内容。

## What Changes

1. `SessionConfig`（`include/agenticdsl/pdk/chat_session.h:146`）末尾追加：
   `bool enable_transcript = false;`、`std::string transcript_dir;`（空 = `<persist_dir>/transcripts/`）。
2. `ChatSession::Impl` 在 `enable_transcript && bus` 时**自持** `std::unique_ptr<SessionWriter>`：
   - 在 `session_id_` 赋值之后创建；`load_from_disk()` 成功并改变 `session_id_` 后**重建**（旧 writer 先 `stop()`）；
   - `writer_dir = transcript_dir.empty() ? persist_dir_expanded / "transcripts" : expand_home(transcript_dir)`；
   - **不**走 `DSLEngine::enable_session_writer()`（同 engine 只允许启用一次，且它是另一入口）。
3. `SessionWriter` 修两处（影响所有消费者，含既有单测）：
   - 保存 `subscribe_to_bus()` 的 token；`stop()` 顺序 = `bus_->wait_for_drain()` → `unsubscribe(token)` → `notify_all` → `join` → `flush + close`；
   - `on_bus_event` 增加 `session_id` 过滤：事件 `payload.meta.session_id` 存在且 ≠ `config.session_id` ⇒ 丢弃；缺失则接受。
4. 补发射方（`conversation.*`，payload 内含 `session_id` 因为 writer 只写 `data`）：
   - `conversation.user_message`：`{"session_id": id, "content": input}`（与既有 `user.input` 并存）；
   - `conversation.assistant_message`：`{"session_id": id, "content": text, "steps": n, "tokens": n}`，仅当 `success && 非空白文本`。
5. `ChatSession::flush_transcript()` 公开方法（转调 `SessionWriter::flush_sync()`；未启用时 no-op）——供宿主与测试同步读。
6. **ADR-0068 附录 A** 按三列（发射方 / 触发时机 / payload 必填字段）登记上述两个主题。
7. demo：新增 CLI `--transcript`（默认 false）+ README 一行；不再硬编码开启。

## Acceptance Criteria

- [ ] `SessionConfig{}` 默认 `enable_transcript == false` ⇒ 构造与 chat **不创建目录、不产生文件**；cwd 下**无** `./~/`。
- [ ] 开启后 `chat("hi")` + `flush_transcript()` ⇒ `SessionWriter::read(session.session_id(), dir)` 恰有 1 条 `{type:"conversation",role:"user"}` 与 1 条 `{role:"assistant"}`；payload 含 `session_id`。
- [ ] **C 裁决守卫**：`whitelisted_topics()` 大小 == 13 且集合内不含任何 `harness.` 前缀项；整份 transcript 无 `payload` 含 `"harness."` 的行；`type` ∈ {`conversation`,`attempt`,`step`,`execution`,`convergence`}。
- [ ] **不重复 writer**：同一 ChatSession 连续 3 次 `chat()` ⇒ `role=user` 行数 == 3，且 `conversation.user_message` 的 bus 回调次数 == 3（用测试订阅同一主题计数）。
- [ ] **析构安全**：销毁 ChatSession 后继续 emit `user.input` / `tool.execution.end` 各 10 次 ⇒ 不崩溃（ASan/TSan 零报告）；且销毁前的最后一批记录**不丢**（`stop()` 内 drain + flush）。
- [ ] **跨会话隔离**：同一 bus 两个 session 各开 transcript ⇒ 各自文件只含自己 `session_id` 的行。
- [ ] **不进入模型上下文**：第二次 `chat()` 的 provider 请求里不含任何 transcript 行（不变量）。
- [ ] **权限**：transcript 目录 0700、文件 0600（`stat` 断言）。
- [ ] legacy（`loop/run`）路径同样产出 `conversation.*`；`success==false` 时只有 user 行。
- [ ] ADR-0068 附录 A 已登记两主题（三列齐全）。
- [ ] 全量回归零退化；`adr_lint` / `docs_drift_audit` / `gen-improvement-index.py --check` 全绿。

## Capabilities

- legacy（`loop/run`）路径：transcript 含 `conversation.*` + `tool.execution.*`（经 `ToolCoordinator`）；`llm.*` 仅在启用 `TracingDecorator` 的宿主出现。
- harness（`enable_turn_loop=true`）路径：transcript **仅含 `conversation.*`**（C 裁决排除 `harness.*`）。
- 修掉 sink 的析构 UAF 与跨会话写串（对既有 `EventLogWriter` 同族缺陷是参照）。

## Impact

- **改动面**：`src/core/session_writer.{h,cpp}`（token + drain + 过滤）、`include/agenticdsl/pdk/chat_session.h`（+2 字段 + 1 方法）、
  `pdk/chat_session/src/chat_session.cpp`（writer 生命周期 + 2 处 emit）、`examples/pdk_chat_demo/main.cpp`（CLI）、
  `docs/adr/adr-0068`（附录 A 2 行）、新增测试 binary。
- **兼容性**：库默认关 ⇒ 既有用户零影响；`SessionWriter` 的过滤/析构修复对既有单测可见（`test_session_writer` 需补 `session_id` 语义断言）。
- **已知边界（不修）**：同一 `session_id` 多 writer（跨进程/重复加载）会 append 同一文件并互相破坏 rotation（无锁文件）；
  `read()` 不读 `.1-.3` ⇒ 不承诺跨 rotation 回放；`.1/.2/.3` 不被 `cleanup_stale` 清理（扩展名不匹配）。
  **另（本提案范围外的既有缺陷，实施时实测暴露）**：demo 的 `SessionManager` 用**未展开**的
  `config.session.persist_dir`（`"~/.hydraforge/sessions/"`）⇒ 在 cwd 下写出字面 `~/` 目录。
  transcript 侧已用 `persist_dir_expanded` 规避；会话树侧未修（属 demo 既有问题，另行处理）。
- **估时**：**1.5–2 天**（实现 1 + 测试 0.5–0.8 + 文档 0.2）。
- **依赖**：无。

## 非目标

- 不新增 `harness.*` 落盘主题（C 裁决，2026-11-30）。
- 不改 ADR-0079 D6 的 13 主题表内容、不改 `kWhitelistedTopicCount`。
- 不实现跨 rotation 回放、不提供 transcript → 上下文的桥接。
- 不删除 `DSLEngine::enable_session_writer()`；但明确 **ChatSession 自持 writer 为 chat 路径的 canonical 入口**，
  engine 入口保持「无生产调用方」状态，后续 change 再决定废弃或改签名（避免两个 writer 同时订阅同一 bus）。
