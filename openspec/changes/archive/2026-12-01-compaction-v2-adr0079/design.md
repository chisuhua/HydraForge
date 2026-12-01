# Design — 压缩 v2（ADR-0079 v1.3 实施）

决策权威：`docs/adr/adr-0079-v1-3-amendment-append-only-compaction.md`（✅ Approved）。
本文件只记**实施细节与偏差**，不重新裁决。

## D1 — `SessionNode` 的字段位置与写出规则

```cpp
struct SessionNode {
  std::string id;
  std::string parent_id;
  std::string branch_id;
  nlohmann::json content;
  std::string type = "message";   // 新增（末尾追加 ⇒ 4 参聚合初始化仍可编译）
  nlohmann::json meta = nullptr;  // 新增
};
```

`to_json()`：始终写 `id` / `parent_id` / `branch_id` / `content` 四个键；
`type != "message"` 时才写 `type`；`meta` 非 `null` 时才写 `meta`。
⇒ **消息行与今天的形状逐字节相同**（V13/V14 的降级前提）。

`load_jsonl()`：`type` 缺省读成 `"message"`（老文件无该键），`meta` 缺省 `null`。
⚠ 读默认值一律用 `std::string{"message"}` 而不是 `"message"` 字面量 ——
`json.value(key, "literal")` 的返回类型是 `const char*`，指向 JSON 对象内部的临时串。

## D2 — 投影是纯函数，且在锁外计算

`project_context(leaf)` 先 `build_context_entries(leaf)`（持 `index_mutex_` 取快照后返回副本），
再在**锁外**做投影 —— 遵守 ADR D16 S4「禁止持 `index_mutex_` 计算投影后再调 `flush_append`」。

投影实现（表驱动，单次遍历 path）：

1. 记 `apply_idx` = path 中**最后**一个 `type == "compaction"` 的下标（R2 最新胜出）。
2. `first_kept_entry_id`（`K`）从 `apply_idx` 的 `meta` 取；在 `0..apply_idx-1` 里找 `K` 的下标 `k`；
   找不到 ⇒ `k = apply_idx`（保留区为空，R1）。
3. 输出序列：
   - `apply_idx` 存在时：`meta.system_message`（非空）⇒ 一条 `{"role":"system"}`；
     `meta.summary`（非空）⇒ 一条 `{"role":"user","content": render_summary(summary)}`；
   - 保留区 = `path[k .. apply_idx-1]`（`apply_idx` 不存在时 = 全 path）；
   - `apply_idx` 之后的 entry 全部参与。
4. 逐 entry 投影（`message` 原样；`branch_summary` ⇒ 一条 user 摘要；`context_edit` 记入
   `edits[target_id] = replacement`（后者胜）；其余类型跳过）。
5. 应用 edits：对保留集里每个 entry，若其 `id` 在 `edits` 中 ⇒ `null` 则丢弃，否则用
   `replacement` 的内容替换（`{"content": ...}` 时取 `content` 字段，否则整个 replacement 作为 content）。
6. 未知 `type`（非 message 且不在表内）⇒ 跳过 + `LOG_WARN` 一条（本仓偏离 Pi 的静默丢弃）。

**兼容层**：`content.type == "session_meta"` 的 entry（`rename_session` 现状形状）按
`session_meta` 处理 ⇒ 不进上下文。顶层 `type == "session_meta"` 同样处理。

## D3 — 切点算法（#22 / #24）

`compaction::select_cut_point(path, keep_recent_tokens)`：

- 从 path **尾部向前**累计 `estimate_tokens(entry.content)`（chars/4，与 `count_tokens` 同口径）；
- 累计 ≥ `keep_recent_tokens` 时，若当前 entry 是**合法切点** ⇒ 返回它的 `id`；
- 合法切点 = `type == "message"` ∧ `role ∈ {user, assistant}` ∧ 不含 `tool_call_id`
  ∧ 不是「带 `tool_calls` 的 assistant 之前那条 user」（即切在该 assistant **上**是合法的，
  因为它的 tool result 紧随其后会被一起保留）；
- 找不到合法切点（或切点就是 path[0]）⇒ 返回空串 = **不压缩**（避免零收益压缩）。

**迭代压缩（#24）**：`select_cut_point` 的输入是 `build_context_entries(leaf)` 的**原始链**，
而压缩时把 `K_prev` 之前的 entry 视为已压缩 —— 实现方式：调用方（`ChatSession`）传入
**上一轮 compaction 的 `first_kept_entry_id` 起**的 path 切片（见 D5），因此切点单调后移。

## D4 — 摘要模板（#25 / 固定格式）

摘要 prompt（`compaction::build_summary_prompt(projection)`）：

```
Summarize the conversation above for continuation. Use these sections:
Goal:
Constraints:
Progress:
Decisions:
Next Steps:
Files read:
Files modified:
Keep it under 2000 characters. Do not invent facts.
```

（原 `"Summarize<200:\n"` 保留为 `ContextCompactorImpl::compact()` 的既有行为，不改它 ——
它有自己的测试；本 change 的新路径用新模板。）

摘要消息渲染：`kCompactionSummaryPrefix + summary + kCompactionSummarySuffix`，
`role == "user"`（V5a）。

## D5 — chat 路径的两个检查点 + 一次溢出恢复

`ChatSession::Impl::maybe_compact(reason)`：

1. 前置：`session_manager_` 非空、`last_node_id_` 非空、`turn_provider_` 非空
   （无 provider ⇒ 发 `context.compact.failed`（`reason="no_provider"`）并返回 false ——
   **不静默**、不抛错）；
2. `projection = project_context(last_node_id_)`；`tokens_before = Σ estimate_tokens(content)`；
3. `threshold = compaction_threshold_tokens(lookup_model(agent_cfg.model), reserve_tokens)`
   （`reserve_tokens` 默认 16384）；`tokens_before <= threshold` ⇒ 返回 false（不发事件）；
4. gate（#30）：宿主 gate 返回 `kCancel` ⇒ 发 `context.compact.failed`（`reason="cancelled"`）+ false；
5. 发 `context.compact.before`；摘要（自定义 summarizer 优先，否则 `turn_provider_->generate`
   一次 `TurnRequest{messages={{user, prompt}}, tools={}, model=agent_cfg.model}`）；
   空/失败 ⇒ 发 `context.compact.failed`（`reason="summary_failed"`）+ false；
6. 切点：`select_cut_point(链, keep_recent_tokens)`（`keep_recent_tokens` 默认 20000）；
   空 ⇒ 发 failed（`reason="no_cut_point"`）+ false；
7. `append_compaction_entry({summary, first_kept, tokens_before, usage, system_message})`
   ⇒ `last_node_id_` 推进到新 entry id（INV-7 ③）；
8. `messages = project_context(last_node_id_)`（INV-7 ④ —— **不得**手工 push 摘要）；
9. 发 `context.compact.success`（含 `tokens_before` / `tokens_after` / `summary_length`）。

检查点位置：
- **新 prompt 前**：`chat()` 在「追加本次 user 消息」**之前**调用 `maybe_compact("before_prompt")`
  （此时文件里的最后一条是上一轮的叶，压缩不会把本次输入算进去）；
- **每轮 provider 调用前（= 工具批次后）**：harness 的 `turn_boundary_hook_`，从第 2 轮起调用；
  返回非空历史时 harness 用它替换 `history`（run 内 `conversation` 不动 ⇒ 不丢本轮工具结果）。
  跳过条件（#21）：`settled` 的那一轮不再调用（批次终止且无排队 ⇒ 无需压缩）；
- **run 后溢出恢复**（#27）：`hres.stop_reason == "length"` ⇒ 先 `persist_messages()`，
  再 `maybe_compact("overflow")`，成功则**重跑一次** `harness_->run(...)`；
  第二次仍 `length` ⇒ 不再重试（`result.error_message` 写明）。

## D6 — `stop_reason == "length"` 的来源

`GenerationResult::finish_reason`（`src/common/llm/llm_types.h:101`）已存在，但
`TurnProviderAdapter` 丢弃它、`TurnResponse` 无该字段。⇒ **additive**：
`TurnResponse::finish_reason`（string，空 = 未知）由适配器直传；
`AgentHarness` 在 `!wants_tools` 且 `finish_reason == "length"` 时把 `stop_reason` 设为 `"length"`
（`ok` 仍为 true —— 截断是**可恢复**的失败，不是 provider 错误）。

## D7 — 事件面（#30 + D12 未知 type）

| 事件 | 何时 | args |
|------|------|------|
| `context.compact.before` | 压缩开始前 | `session_id`, `tokens_before`, `threshold`, `reason` |
| `context.compact.success` | 压缩 entry 落盘后 | `session_id`, `tokens_before`, `tokens_after`, `summary_length`, `first_kept_entry_id`, `reason` |
| `context.compact.failed` | 取消 / 无 provider / 摘要失败 / 无切点 | `session_id`, `reason`, `tokens_before` |
| `session.persisted`（扩展） | 每次 append | 增 `type`（订阅方可区分非消息 entry） |
| `session.entry.unknown_type` | 投影遇到未知 type | `session_id`, `entry_id`, `type` |

`context.compact.after`（`ContextCompactorImpl::on_compact_after`）**保留不动** ——
它是 `IContextCompactor` 自己的回调，与本 change 的新路径并行，不互相覆盖。

## D8 — 前置修复包 P1 / P2 的实施细节

**P1**：新增私有 `seed_counters_from_file()` —— 逐行解析 `id` / `branch_id`，
按 `node_<hex>` / `branch_<hex>` 前缀解析出数值取 `max+1` 写回 `node_counter_` / `branch_counter_`
（只升不降）。调用点：`open()`（拿完 `current_path_` 后）与 `load_jsonl()` 末尾。
⇒ `next_node_id()` 不再与文件内任何 id 冲突（V16）。

**P2**：新增 `std::vector<std::string> node_order_`（文件序 id 列表）。
`flush_append` / `load_jsonl` 维护它；`get_branch_leaf` / `get_branch_leaf_node` 改为
**从 `node_order_` 尾部向前**找第一个 `branch_id` 匹配者（V17）。
`append_to_branch(message, parent_id)`：`parent_id` 非空 ⇒ 用它（显式 parent）；
否则用 `get_branch_leaf(current_branch_)`。旧的 `append_to_branch(message)` 委托新重载。

⚠ `compact()` 退役后 `node_order_` 不再需要重建逻辑（文件不再被重写）。

## D9 — 旧 `compact()` 的退役

`[[deprecated("ADR-0079 v1.3 D15: use append_compaction_entry()")]] void compact();`
实现体改为 `throw std::runtime_error(...)`，错误信息指向 `append_compaction_entry()`。
`/compact` 命令改为：取 `ChatSession` 的压缩入口（demo 侧注入的 `g_session_manager` +
宿主 provider 不可用 ⇒ 返回可读提示，而不是静默重写文件）。

## 风险与缓解

| 风险 | 缓解 |
|------|------|
| 投影实现与本 ADR 不一致 | `build_context_entries`（原始链）与 `project_context`（投影）**对照测试**；V5-V12 逐条对应用例 |
| 摘要质量不足 ⇒ 长任务跑偏 | 固定模板 + 验收脚本（Phase 2 出口「压缩后仍完成」） |
| 压缩后 `messages` 与文件不同源 | INV-7 ④：压缩后一律由 `project_context()` 重算，禁止手工 push |
| 溢出恢复无限重试 | 只重试一次（`attempted` 局部标志），第二次 `length` ⇒ 直接返回失败并写 `error_message` |
| 老读取器读到 `content: null` 崩 | `restore_from_jsonl` / `hydrate_from_resume` 已按 `content.is_object()` 过滤；新增用例覆盖 |

## 回滚

- 停用触发点：`AgentConfig::compaction_enabled = false`（新增，默认 true）⇒ 不再自动压缩；
- 移除 `type` / `meta` 写出 ⇒ 回到今天的 `content`-only 形状（历史文件无需迁移）；
- `project_context()` 是纯增量 API，回滚不影响 `build_context_entries()` 的既有语义。
