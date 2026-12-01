# Proposal — Phase 2.2 压缩 v2（Pi #19-#25 / #27 / #28 / #30）

## Why

现状的「压缩」是一条**破坏性**路径：

| 缺口 | 现状 | 后果 |
|------|------|------|
| **压缩重写文件**（#23 / #31） | `SessionManager::compact()`（`src/core/session_manager.cpp:406-491`）把活跃分支拷到 `.tmp` 再 `rename` 覆盖 | 非活跃分支、换枝历史前缀**被不可逆删除**；`/tree` 看不到真实历史 |
| **无切点语义**（#22） | 没有 `first_kept_entry_id`，也没有 `keepRecentTokens` | 无法回答「切在哪、切掉多少」，也无法回放；可能在 tool call / tool result 之间切断 |
| **无迭代压缩**（#24） | 每次压缩都从「当前全部历史」重算 | 第二次压缩会把第一次的摘要再摘要一次（信息双损） |
| **无边界 checkpoint**（#25） | 压缩 entry 里没有 system prompt / 工具声明快照 | 压缩后首轮请求的 system 段与压缩前不一致，模型规则漂移 |
| **无溢出恢复**（#27） | 模型输出被 `length` 截断时任务直接失败 | 长任务在最需要韧性的时候失败 |
| **无分支摘要**（#28） | 换枝后上下文断裂 | `/tree` 换枝等于「失忆」 |
| **不可拦截**（#30） | 只有 `context.compact.before/after` 事件，且未接进 chat 路径 | 宿主无法取消/替换压缩；压缩是「静默发生的副作用」 |
| **压缩根本没接进 chat 路径**（#20） | `grep compact` 在 `pdk/chat_session` 只命中配置项 `compact_threshold_tokens`（未使用） | 阈值、切点、摘要全部只存在于 `/compact` 手动命令里 |

决策权威：`docs/adr/adr-0079-v1-3-amendment-append-only-compaction.md`（✅ Approved 2026-12-01，
作者显式覆盖 24h cooling-off）。本 change 只兑现该 ADR 的 §二 D11-D18 与 §五 V1-V21。

## What Changes

1. **`SessionNode` 扩展**（D11）：末尾追加 `type`（缺省 `message`，仅非 message 才写出）与
   `meta`（缺省 `null`，写出时省略）⇒ 消息行**逐字节不变**，老读取器读新文件降级为「全量原始历史」。
2. **投影**（D12）：新增 `SessionManager::project_context(leaf)` —— 表驱动：
   `message` 原样 / `compaction` 摘要置顶 + 跳过被压缩区 / `branch_summary` 按链位插入 /
   `context_edit` 按 `target_id` 替换（`replacement == null` ⇒ 丢弃）/ `model_change` /
   `usage` / `session_meta` / 未知 type 不进上下文。`build_context_entries()` **保留原义**（原始链）。
3. **压缩 entry**（D13）：`append_compaction_entry()` —— `meta` 承载
   `summary` / `first_kept_entry_id` / `tokens_before` / `usage` / `system_message`（可选）。
4. **切点与摘要**（#19 #22 #24 #25）：新增 `src/core/compaction.{h,cpp}` ——
   尾部累计到 `keepRecentTokens`、切点白名单（`user` / `assistant`，**禁止切在 tool result 与
   带 tool_calls 的 assistant 之前**）、迭代压缩从上一轮 `first_kept_entry_id` 起算、
   固定摘要模板（Goal / Constraints / Progress / Decisions / Next Steps / files）。
5. **chat 路径检查点**（#20 #21 #27）：`ChatSession` 在「新 prompt 前」与「每轮 provider 调用前
   （= 工具批次后）」两个检查点按 `compaction_threshold_tokens(model, reserve)` 触发压缩；
   `stop_reason == "length"` 时做**一次**溢出恢复（压缩 + 重跑一次），第二次失败不再重试。
6. **Layer B 形状**（#16 #17 #18 #28）：`append_usage_entry()` / `append_model_change_entry()` /
   `append_context_edit_entry()` / `append_branch_summary_entry()` + 对应投影行为。
7. **前置修复包**（D17 P1 / P2）：计数器从文件 seed（跨进程 id 不重用）；
   分支叶 = 该分支**文件序最后一条**；`append_to_branch(message, parent_id)` 支持显式 parent。
8. **退役旧路径**（D15）：`SessionManager::compact()` → `[[deprecated]]` + 运行时抛错；
   `/compact` 命令改走「摘要 + 追加 entry」新路径。
9. **事件面**（#30 + D12 未知 type 告警）：`context.compact.before` / `.success` / `.failed`；
   `session.persisted` 的 args 增 `type`；未知 entry type 发 `session.entry.unknown_type`。

## Out of Scope

- **不做** Pi #26（超长单条 user span 双摘要合并）—— baseline 明示「不采用」。
- **不做** Pi #29（摘要关闭 prompt-cache）/ #31 的独立条目 —— 无 prompt cache 机制；
  #31 由本 change 的 append-only 语义**事实上满足**（原始 entry 不删）。
- **不做** `.tmp` 残留清理、`SessionWriter::rotate_if_needed()` 的轮转可见性（ADR D14/D16 明示留独立 change）。
- **不做** `/tree` 换枝的**交互**接线（`examples/pdk_chat_demo` 的 `/tree` 仍是 stub）⇒
  #28 只交付「entry 形状 + 投影 + API」，换枝触发点留给 `/tree` 实现批次。
- **不做** 导出接口（V7b 明示当前不可判定）。

## 验收标准

- [ ] V1 / V4：压缩后主文件行数**只增不减**，`load_jsonl()` 返回 entry 数 == 压缩前 + 1。
- [ ] V5 / V5a / V5b：投影 = `[system 快照（可选）] + [摘要 user 消息] + [保留区] + [其后 entry]`；
      摘要 `role == "user"` 且带固定前后缀；system 快照排在摘要**之前**。
- [ ] V6：`usage` / `model_change` / `session_meta` 不进投影；`usage` 可被统计读到。
- [ ] V7a / V12：`context_edit` 只改投影（原始 entry 不变）；`replacement == null` ⇒ 目标消失；
      同一 `target_id` 两条 ⇒ 后者胜。
- [ ] V8：切点不落在 tool result 内（tool call 与其 result 同区）。
- [ ] V9 / V10 / V11：迭代压缩只有一条摘要；`first_kept_entry_id` 不可达 ⇒ 保留区为空；
      指向非 message ⇒ 从该 entry 起保留且不丢后续消息。
- [ ] V13 / V14 / V15：老文件零迁移可读；新文件被老读取器降级为全量历史；被旧 `compact()`
      重写过的文件（含缺失父节点）不抛异常。
- [ ] V16 / V17：跨进程重开 id 不冲突；多叶时分支叶 = 文件序最后一条。
- [ ] V19 / V20 / V21（行为）：长任务压缩后继续完成；压缩后首轮工具声明与压缩前一致；
      换枝产生 `branch_summary` 且新枝上下文含该摘要（`role == "user"`）。
- [ ] #27：`stop_reason == "length"` 触发一次恢复后成功；第二次失败不再无限重试。
- [ ] #30：宿主 gate 返回 cancel ⇒ 不压缩且发 `context.compact.failed`；自定义 summarizer
      可替换摘要正文。

## Impact

- **改动面**：`src/core/session_manager.{h,cpp}`、`src/core/compaction.{h,cpp}`（新增）、
  `pdk/chat_session/src/chat_session.cpp`、`pdk/chat_session/src/agent_harness.{h,cpp}`、
  `include/agenticdsl/contract/illm_turn.h`（additive `finish_reason`）、
  `src/common/llm/turn_provider_adapter.cpp`、`examples/pdk_chat_demo/commands/compact_command.cpp`。
- **数据迁移**：**零**（老文件 `type` 缺省 = `message`；新文件的老读取器降级）。
- **既有测试**：`tests/test_session_manager.cpp` 的 4 个 `compact()` 用例**必须改写**
  （它们把「非活跃分支被移出主文件」断言为契约 —— ADR 判其为缺陷 A）。
- **估时**：5 天（原提案 7 天；压缩只做会话树一侧，导出/轮转/`/tree` 交互不在内）。
