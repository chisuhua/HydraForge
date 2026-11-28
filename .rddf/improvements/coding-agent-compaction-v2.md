# coding-agent-compaction-v2

**优先级**: 🟠 P1 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §D (19-31)
**阶段**: pi-alignment P2（2.2） | **分类**: session-memory | **类型**: feature
**主题**: 压缩语义对齐 Pi：追加 entry、切点白名单、迭代压缩、overflow 恢复、分支摘要
**Baseline items**: #19 #20 #21 #22 #23 #24 #25 #27 #28 #30（#26 不采用；#29 #31 ⚠ 不计）

## Status: 🔴 OPEN

## Why

现有压缩是「阈值 + LLM 摘要 + 重写文件」：
- `SessionManager::compact()` 生成临时文件再 rename（`src/core/session_manager.cpp:401-464`），不是追加 entry；原始 entry 是否保留取决于重写逻辑。
- 无 `firstKeptEntryId` / `tokensBefore`，无法迭代压缩，也无法回放「为什么这样切」。
- 无切点白名单，可能在 tool result 中间切断（tool call 与 result 分离 = 模型看到孤儿结果）。
- 无 overflow/length 恢复；模型输出被截断时任务直接失败。
- 无分支摘要（`/tree` 换枝后上下文断裂）。

## What Changes

1. 压缩产物 = 追加 `compaction` entry（`summary` / `firstKeptEntryId` / `tokensBefore` / `usage`），**不重写文件**。
2. 触发：`contextTokens > contextWindow - reserveTokens`（默认 16384）；`keepRecentTokens` 默认 20000；按模型可覆盖。
3. 三处检查点：工具批次结束、新 prompt 前、run 结束后的最终溢出恢复；批次终止且无排队时跳过。
4. 切点：尾部向前累计到 `keepRecentTokens`；白名单 user/assistant/bash/custom；**禁止切在 tool result**。
5. 迭代压缩从上轮 `firstKeptEntryId` 起算。
6. overflow/length：持久化响应 → 剔除编辑 → 压缩 → 全新 run 重试一次；失败保留编辑不自动再试。
7. 分支摘要：`/tree` 换枝时摘要弃枝，写 `branch_summary` entry。
8. 摘要模板固定（Goal / Constraints / Progress / Decisions / Next Steps / read-files / modified-files）。
9. 摘要请求的 usage 计入会话统计。

## Acceptance Criteria

- [ ] 长任务（> 上下文 1.2 倍）压缩后继续完成，目标与关键决定在摘要中可查。
- [ ] 压缩后 `/tree` 仍能看到全部原始消息。
- [ ] 构造「tool call + 超大 tool result」场景：切点不落在 result 内。
- [ ] `firstKeptEntryId` 指向的消息在下一次请求中仍存在。
- [ ] `stopReason=length` 触发一次恢复后成功；第二次失败不无限重试。
- [ ] 换枝产生 `branch_summary`，新枝上下文含摘要。

## Capabilities

- 长会话可持续（coding agent 的核心）。
- 压缩可解释、可回放。
- 溢出可恢复。

## Impact

- **改动面**：`src/core/session_manager`（entry 类型 + 投影）、`src/core/context_compactor`（切点/摘要）、`pdk/chat_session`（检查点）。
- **数据迁移**：旧 `compact()` 重写过的文件需能被新读取器解析（保留只读兼容 + 迁移测试）。
- **估时**：7 天。
- **依赖**：`coding-agent-turn-loop`（检查点 + token 计数，1.3）、**路线图 2.0 最小模型目录**（`contextWindow`/价格，从本提案的前置切片提供，Phase 4 只做 thinking/路由）。**不依赖 Phase 4**。
