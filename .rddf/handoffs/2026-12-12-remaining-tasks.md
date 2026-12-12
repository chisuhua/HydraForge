# 新会话启动提示词 — HydraForge 剩余任务（2026-12-12）

> 用法：新开会话，把下面「提示词正文」整段粘给 build agent（或先让它读本文件）。

---

## 提示词正文

```
【任务】推进 HydraForge 的剩余任务。先做只读盘点，再按 P1→P3 逐项处理；每项完成后跑门禁并 commit。

【项目】/workspace/main/HydraForge（C++20/23，CMake；角色 builder）。

【起点状态（2026-12-12，已验证）】
- 工作树干净、无未推提交、0 active OpenSpec changes。
- ADR-0072 已收口：补充 ADR `docs/adr/adr-0072-d1-post-hook-stream-contract.md`（✅ Approved）；
  实现 change `2026-12-12-adr0072-post-hook-stream-impl` 已归档（commits `41c13108` / `1447ab51`）；
  主 spec `openspec/specs/stream-redaction-gate/spec.md` 已提升（`on_stream_end` 四调用点义务）。
- 文本层守卫 `scripts/check-stream-end-call-sites.sh`（ctest `housekeeping_stream_end_call_sites`）。
- 提案：110 份，✅ 66 / 🟡 17 / 🔴 OPEN 1 / 其余 GATED·SUPERSEDED·CANCELLED。
- ADR：92 份，✅ 67 / 🟡 11 / 🔍 11。

【任务清单（按优先级）】

P1 — ADR-0072 状态翻牌（需用户签批，不得自行翻）
  1) 先向用户确认：`adr-0072-dsl-node-extensions.md` 是否 `🟡 Partial` → `✅ Approved`。
     依据：其状态行末尾的「维持 Partial 的原因」已由 2026-12-12 订正为「已消除」。
  2) 用户批准后：改 Status 行（保留历史翻牌记录，追加新时点），
     同步 `docs/active-status.md` 计数（Approved 67→68 / Partial 11→10，以 `tools/doc_metrics.py` 实测为准），
     跑 `adr_lint` / `docs_drift_audit` / `check_adr_status_parity`。
  3) 若用户不批准，把理由写进该 ADR 的订正段（不要静默不改）。

P2 — `add-improve-format-conflict`（唯一 🔴 OPEN，P2 工具链）
  - 读 `.rddf/improvements/add-improve-format-conflict.md`（内含方案 A/B/C 与量化缺口）。
  - 方案 A（推荐）：让 `add-improve` 门禁适配本仓（frontmatter 可选、段落别名、
    主题候选集为空时 WARN 跳过、纳入 `## Status:`）。
  - 注意：该 skill 在全局配置 `~/.config/opencode/skills/...` ⇒ 改它属**治理面**，
    需 oracle → critic 双审；本仓内只能用**项目级副本**验证。

P2 — Evidence Gate `task_success` 口径裁决
  - 现状：`docs/audits/2026-12-11-execution-baseline-real-v2.md` 的 PASS 建立在**子串代理判据**上
    （判据值全部来自 input，模型照抄即中）。ADR-0074 §D4.1 已写明这一点。
  - 需用户裁决：接受代理口径（记录到 ADR）／不接受（新 change 做「执行期判定」：
    用 DSL 引擎跑模型输出 + 检查 `output_keys` 结果）。
  - 不接受时的工作量 ≈ 1-2 天；`parse_valid_probe` 可复用。

P3 — 真第三方 provider 端到端
  - 缺口：`CloudLLMAdapter` 不发 `x-opencode-session`（opencode 网关要求）⇒ 只能用本地 SSE 验证。
  - 方案：给 `LLMConfig` 加 additive 的 `custom_headers`（`std::vector<std::pair<string,string>>`），
    在 `build_headers()` 里合并；或用有 key 的 OpenAI 兼容端点。
  - ⚠️ `LLMConfig` 属 `PDK_CONTRACT_DEPS`（`execution_policy.h` 之外的 `llm_config.h` 不在 17 头内，
    但 `llm_protocol.h` 在）⇒ 改前先确认清单（`scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS`）。

P3 — 两个 pre-existing 并行问题（可修，不阻塞）
  - `test_skill_interpreter`：并行下 `Wave-4.7-1` 时序 flaky（单跑 PASS）。
  - `test_temporal_agent_signal_callback`：并行下 hang（本次实测 32 分钟无 CPU），单跑 5/5 PASS。
  - 线索：均与 `TimerService` 的「timer 注册/取消 vs child 完成」时序相关（见 AGENTS.md 模式 #6）。

【约束（必须遵守）】
- 文档改动一律「追加订正」不改历史；ADR 状态翻牌需作者签批。
- 同一 change 最多 2 轮 critic；只有 BLOCKER 触发返工。
- commit message 必含 `[Reverse Indicator]` 五字段；`git add` 与 `git commit` 分两次调用、commit 单独成段；
  `git push` 先向用户确认。
- PDK 契约头（`PDK_CONTRACT_DEPS` 17 头）改动后必须 `bash scripts/sync-pdk.sh`（会 push 独立仓）。

【门禁（每项完成都要跑）】
  ctest --test-dir build-test -LE must_realllm -j4 \
        -E "test_skill_interpreter|test_temporal_agent_signal_callback"
  python3 tools/adr_lint.py
  python3 tools/docs_drift_audit.py
  python3 tools/check_adr_status_parity.py
  python3 tools/gen-improvement-index.py --check
  python3 tools/check_rddf_status.py
  openspec validate --specs

【起步动作】
  1) git status --short && git log --oneline origin/main..HEAD   # 确认无在飞
  2) 读本文件与 `docs/adr/adr-0072-d1-post-hook-stream-contract.md`（了解已收口的契约）
  3) 向用户确认 P1 的翻牌决定 + P2 的口径裁决，再动手
```

---

## 附：本次会话的关键交接点（供答疑）

| 主题 | 结论 |
|---|---|
| `ToolResult` 能否承载流 | **不能**（ADR-0072 D3；`PostHookResult` 按值跨 DSO ⇒ ABI 破坏） |
| post-hook 能否消费流 | **不能**（D1）；只能读 `ToolCallContext::stream_counters`（D2 五态 + 禁止逃逸） |
| `on_stream_end` 调用点 | R1（registry）/ R2·R3·R5（node_executor，经 `flush_redactor_carry`）；R4 不调 |
| 入口取消错误码 | `Cancelled`（不再是 `PermissionDenied`），且 `start`/`end` 成对 |
| ADR-0072 状态 | 实质已全部落地；翻 ✅ 待作者裁决 |
