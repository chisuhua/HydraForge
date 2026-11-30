# Proposal — 工具输出截断契约（Pi #39 / ADR-0091 §二.2.5）

## Why

coding agent 最高频的上下文杀手是**工具长输出**（读大文件、跑构建）。今天没有统一截断：

- `fs/read` 的 `max_bytes` 是工具自己的可选参数（默认无上限）；`shell/exec` 只有超时没有输出上限；
- `ToolMetadata::timeout_ms` 只管时间不管体积；
- 一次 10MB 的构建日志会**整段**回填给模型 ⇒ 上下文直接崩，且没有「完整输出还能去哪找」的路径。

ADR-0091 §二.2.5 已定契约（50KB / 2000 行先到者，可配；超限截断 + 落盘受 PathPolicy；文件名
`<session_id>/tool-<seq>-<tool_name>.txt`），但实现为零（V4a/V4b 未勾选）。

## What Changes

1. **`ToolOutputLimit`**（契约结构）：`max_bytes = 50KB` / `max_lines = 2000` / `dump_root`（空 = 不落盘）/
   `policy`（`IPathPolicy*`，可空）。
2. **`truncate_tool_output()`**：按**完整行**累计到先到者为止（单行本身超限才硬切）⇒ 前段 + 一行标记
   `[TRUNCATED: original=<B>/<L>, kept=<B>/<L>, full=<path>]`；完整输出落盘。
3. **文件名规则 + 净化**：`<dump_root>/<session_id>/tool-<seq>-<tool>​.txt`；`session_id` / `tool_name` 中
   非 `[A-Za-z0-9_-]` 一律换成 `_`（否则 `fs/read` 会被当子目录、`..` 会构成穿越）。
4. **执行回路接入**：`execute_tool_calls(..., const ToolOutputLimit&)`，截断的是**回填给模型的文本**；
   结构化信息进 `ToolResult.meta`（`truncated` / `original_bytes` / `original_lines` / `kept_bytes` /
   `dump_path` 或 `dump_skipped_reason`）；`result.data` **保持完整**（审计/调用方不被截断影响）。
5. **宿主接线**：`ChatSession` 在注入 `SessionManager` 时把 `dump_root` 设为 `persist_dir`，并构造一个
   `PathPolicy`（`allowed_prefixes = {persist_dir}`）锁住落盘根（ADR-0004）。

## Out of Scope

- **并行执行**（ADR-0091 V5）：串行是当前设计，接口不变。
- **切点白名单**（ADR-0091 §二.2.5 末句）：归 compaction v2（Phase 2）。
- **参数 schema 校验 + 宽松强制转换**（V2）：归 `ToolCoordinator` 接线（ADR-0091 §七.2）。

## Acceptance Criteria

- [ ] 未超限 ⇒ 原样返回（无标记、不落盘）。
- [ ] 超字节 / 超行 ⇒ 截断（按完整行切），标记行含原始规模与落盘路径。
- [ ] 单行超长（无换行）⇒ 硬切到 `max_bytes`。
- [ ] 落盘文件名符合规则且**净化**（无 `..`、无子目录）；文件内容 = **完整**原始输出。
- [ ] `PathPolicy` 拒绝 ⇒ 不落盘且 `dump_skipped_reason` 说明原因；`dump_root` 空 ⇒ 只截断不落盘。
- [ ] `execute_tool_calls` 集成：60KB 工具输出 ⇒ 回填消息被截断 + `meta.truncated == true` + `data` 完整。
- [ ] 既有 276 个测试零回归（新增 1 个 binary ⇒ 277）。
