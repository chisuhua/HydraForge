# Tasks — 压缩 v2（ADR-0079 v1.3 实施）

> TDD 5 步；每步先写失败用例（RED）再实现（GREEN）。
> 门禁：`ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`
> + 5 守卫（known-defects / improvement-index / adr_lint / docs_drift / httplib）。
> 新增测试文件后必须重跑 `cmake -S . -B build-test`。

## Task A — 会话 entry 形状 + 投影 + 前置修复包

- [x] A1 `SessionNode` 末尾追加 `type` / `meta`；`to_json()` 按 D1 的写出规则
- [x] A2 `load_jsonl()` 回读 `type` / `meta`（默认值用 `std::string`）
- [x] A3 `project_context(leaf)`（D2 六步；含 content 级 `session_meta` 兼容）
- [x] A4 `append_typed_entry(type, meta, parent)` + `append_compaction_entry` +
      `append_usage_entry` / `append_model_change_entry` / `append_context_edit_entry` /
      `append_branch_summary_entry`
- [x] A5 P1：`seed_counters_from_file()`（`open()` + `load_jsonl()` 各调一次）
- [x] A6 P2：`node_order_` 维护 + `get_branch_leaf` / `get_branch_leaf_node` 改文件序 +
      `append_to_branch(message, parent_id)` 重载
- [x] A7 `compact()` → `[[deprecated]]` + 抛错
- [x] A8 `session.persisted` args 增 `type`；未知 type 发 `session.entry.unknown_type`
- [x] A9 用例：`tests/test_session_compaction_entries.cpp`（D11/D12/D13 + V5-V15）
- [x] A10 用例：`tests/test_session_manager_preconditions.cpp`（V16 / V17）
- [x] A11 改写 `tests/test_session_manager.cpp` 的 4 个 `compact()` 用例（ADR §七）

## Task B — 切点与摘要模板

- [x] B1 新增 `src/core/compaction.{h,cpp}`：前缀/后缀常量、`render_summary_message`、
      `render_branch_summary_message`、`build_summary_prompt`、`estimate_tokens`、
      `select_cut_point`
- [x] B2 用例：`tests/test_compaction_cut_point.cpp`（尾部累计 / tool 边界 / 无切点放弃 /
      迭代单调）

## Task C — chat 路径检查点 + 溢出恢复

- [x] C1 `TurnResponse::finish_reason`（additive）+ 适配器直传
- [x] C2 harness：`stop_reason == "length"` + `turn_boundary_hook_`
- [x] C3 `ChatSession::Impl::maybe_compact(reason)`（D5 九步）
- [x] C4 `chat()` 接「新 prompt 前」检查点 + 溢出恢复（只重试一次）
- [x] C5 `AgentConfig::compaction_enabled` / `compaction_reserve_tokens` /
      `compaction_keep_recent_tokens`
- [x] C6 公开 API：`set_compaction_gate` / `set_compaction_summarizer`（#30）
- [x] C7 用例：`tests/test_chat_session_compaction.cpp`

## Task D — 契约同步

- [x] D1 `/compact` 命令改走新路径（拒绝旧重写）
- [x] D2 ADR-0068 附录 A 登记 4 个事件（`context.compact.success` / `.failed` /
      `session.entry.unknown_type` + `session.persisted` 的 `type` 字段）
- [x] D3 ADR-0079 v1.3 §五 勾选已兑现判据

## Task E — 收口

- [x] E1 全量门禁 + 5 守卫
- [x] E2 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二/§三 覆盖率表更新
- [x] E3 `.rddf/improvements/coding-agent-compaction-v2.md` `## Status` → ✅
- [x] E4 `python3 tools/gen-improvement-index.py`
- [x] E5 commit（`[Reverse Indicator]` 5 字段）+ 归档（`git add -f`）
- [x] E6 `docs/active-status.md` 登记
