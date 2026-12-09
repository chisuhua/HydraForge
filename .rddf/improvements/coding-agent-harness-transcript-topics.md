# coding-agent-harness-transcript-topics

**优先级**: 🟠 P1 | **来源**: ADR-0090 §二.6 的「`harness.*` 是否落盘 transcript」待裁决项（2026-11-30 T1 正式登记为 backlog）
**阶段**: pi-alignment Phase 1 收尾（治理面 → 行为变更） | **分类**: agent-runtime | **类型**: feature
**主题**: `harness.turn.*` / `harness.run.*` 是否进入 **transcript**（`<id>.v1.jsonl`，`SessionWriter`）；若进，哪些主题、用什么判别字段、与折叠模式如何共存
**Baseline items**: 无（Pi 70 条之外；由 ADR-0090 事件面搬迁引出）

## Status: ⛔ CANCELLED（closed: 2026-11-30，裁决 **C：不落盘**；D 条拆出为 `coding-agent-transcript-enablement`）

> **收尾记录**：作者裁决 **C**（`harness.*` 不进入 transcript 白名单），已写入 ADR-0090 §二.6 并新增「修订记录 2026-11-30」
> （commit `f662225`；oracle 审稿见 `.rddf/reviews/adr-0090.md` §七）。白名单保持 13 项、零代码。
> 原**D 条**（chat 路径启用 `SessionWriter`）已拆独立提案 `coding-agent-transcript-enablement`（🟠 P1, OPEN）——
> 它与本裁决正交（启用 ≠ 加主题），且 C 裁决明确「启用后无需复审」。

> **来源链路**：ADR-0090 §二.6 定「**不要动** `session_writer` 白名单，`harness.*` 是否落盘 **另行裁决**（本 ADR 不要求）」；
> §七.2 原写作「同步新 topic」与之物理互斥。2026-11-30 T1 已把 §七.2 对齐为「延后裁决」，
> 并把本项登记为承接载体（`backlog: coding-agent-harness-transcript-topics`，见 `adr-0090` §七.2 与 §五 V8 行）。
> **本提案首先是一次决策**（要不要改一条持久化格式），其次才是实现。

### metis 结论（2026-11-30，session `ses_dd3729b7fffeZg6gi1UmBqDbT5`）

| # | finding | 处置 |
|---|---------|------|
| P0-1 | 全文混称「`session.jsonl`」，而这是**两个不同文件**：会话树 `<id>.jsonl`（`SessionManager`，被 `build_context_entries` / `load_from_disk` / `compact` 读）vs transcript `<id>.v1.jsonl`（`SessionWriter`，唯一读者 `SessionWriter::read()`） | §Why 新增「两个文件」对照；全文改称 transcript |
| P0-2 | **`DSLEngine::enable_session_writer()` 全仓零调用方** ⇒ 今天 chat 路径根本不产出 transcript，「看不到 turn 决策」的成因不是白名单而是没人 opt-in | 新增「前置事实」段 + **D 方案（先启用）**；A/B 在 D 之前收益为 0 |
| P0-3 | 「补 `build_context` 读取路径」把两个事实源混为一谈，且估时系统性低估 | 改为**不变量 + 测试**：transcript 永不进入 `build_context` / 模型上下文；「可回放」改用非折叠模式的会话树承载 |
| P0-4 | 无判别字段：`serialize_record` **不写 topic/source** ⇒ `turn.end → step` 与 `llm.response → step` 在文件里不可区分 | AC 增「判别字段二选一」硬判据 |
| P0-5 | 漏了 13 常数的连带项：`kWhitelistedTopicCount` + 两个含「13」的测试用例 | AC 增连带更新项 |
| P0-6 | 漏 ADR-0079 v1.1 D6 表修订（提案自己说它是契约） | AC 增 D6 amendment |
| P1 | 「3 处 emit」事实错误（实为 4 处，含 error 路径）；「能还原轨迹」过强；前向兼容被降级为「需确认」；折叠边界是软约束；漏「回填宿主提案」AC | 全部按建议改写 |
| 边界 | rotation 后 `read()` 只读主文件 ⇒ 静默丢前半段；error turn 落 2 条；transcript 体积归 **rotation**（100MB×3），不归 compaction | 写入 §边界与体积账本 |

## Why

**先分清两个文件（本提案只动后者）**

| 文件 | 生产者 | 行格式 | 读者 |
|------|--------|--------|------|
| `<dir>/<id>.jsonl` — **会话树** | `SessionManager`（单写者，1.5 统一） | `{id, parent_id, branch_id, content}` | `load_jsonl` / `build_context_entries` / `compact` / `ChatSession::load_from_disk` |
| `<writer_dir>/<id>.v1.jsonl` — **transcript** | `SessionWriter`（订阅 bus，按白名单过滤） | `{v, type, role?, payload, ts}` | 静态 `SessionWriter::read()`（生产零消费） |

**层 1：现状（可复核）**

1. `SessionWriter::whitelisted_topics()`（`src/core/session_writer.cpp:31-48`）是 transcript 的落盘闸门，13 个主题
   （`conversation.*` / `attempt.*` / `phase.completed` / `branch.created` / `llm.request|response` /
   `tool.execution.start|end` / `dsl.call.*` / `attempt.converged`），**不含任何 `harness.*`**（也不含已退役的 `loop.*`）。
2. 1.1 落地后 turn/run 事件由 harness 单点发射，共有 **4 处** `harness.turn.end`
   （`agent_harness.cpp:332` provider 失败 / `:359` respond+steering 继续 / `:371` settled / `:448` tool_call），
   payload 契约 = `turn` + `decision∈{error,respond,tool_call}` + `text` + `tool_results[{tool,ok,tool_call_id}]`。
3. **前置事实（决定了 A/B 今天有没有收益）**：`DSLEngine::enable_session_writer()`
   （`src/core/engine.cpp:228`）**全仓零调用方**，`examples/pdk_chat_demo/main.cpp` 也未构造 `SessionWriter`；
   `conversation.*` 主题同样**无生产发射方**（`src/` 内仅 `session_writer.cpp` 的白名单与映射字符串）
   ⇒ **当前 chat 路径不产出 transcript**。「transcript 里看不到中间决策」是「没人 opt-in」的结果，不是白名单的结果。

**层 2：为什么这是决策而不是纯实现**

- transcript 是**持久化格式**：加主题 = 改文件内容 ⇒ 旧二进制读新文件的语义必须**显式选择**（忽略未知 `type`，或复用 `type` 时加判别字段）。
- 一旦落盘即承诺：后续删主题需要迁移逻辑；ADR-0079 v1.1 D6 的 13 主题表是对外契约的一部分。
- 「落哪些」有真实取舍：`turn.end` 每轮一条（error turn 会同时产生 `turn.end` + `run.error` **2 条**），
  长 run 下文件体积显著放大；而 `turn.start` / `turn.decision` 与 `turn.end` 高度冗余。

**层 3：不做的后果**

ADR-0090 §二.6 的「另行裁决」会永久悬空 —— 读者看到「另行裁决」却找不到入口（模式 #10 的孤儿待办形态）。
T1 的 `backlog:` 指针必须指向一个**真实存在**的提案（即本文件）。

## What Changes

（本节是**候选方案**，供作者裁决；不是既定实施计划）

- **D（前置，可选但决定 A/B 是否有意义）**：单独立项「chat 路径启用 `SessionWriter`」——
  含 `conversation.*` 在 harness 直连 provider 下**无发射方**的事实（需补发射点或接受 transcript 无对话行）。
  **D 未落地前，选 A/B 的收益为 0**（没有文件可写）。
- **A**：只落 `harness.turn.end` + `harness.run.done` + `harness.run.error`，**不落** `turn.start` / `turn.decision`
  （体积最小、与中间决策审计最相关）。
- **B**：全族落盘（含 `turn.start` / `turn.decision`）—— 观测最全，体积与噪声最大。
- **C**：**不落盘**，把 ADR-0090 §二.6 的「另行裁决」改写为「裁决为否 + 理由（由 `llm.request/response` 间接可见）」，
  零代码 0.2 天 —— 与「只想消孤儿待办」的动机匹配。
- 若选 A/B，还需三件事（各自可判定）：
  1. **判别字段**：新增独立 `type` 值（如 `harness_step`）**或**在 `serialize_record` 增加 `topic` / `source` 字段
     —— 当前记录里没有 topic，复用 `step` 会与 `llm.response → step` 不可区分；
  2. **连带更新**：`SessionWriterConfig::kWhitelistedTopicCount`（`session_writer_config.h:25`）、
     `tests/test_session_writer.cpp:92`（用例名含「13 topic」）与 `:207-210`（`REQUIRE(topics.size() == 13)`）、
     ADR-0079 v1.1 D6 表；
  3. **不变量**：transcript **永不**进入 `build_context` / 模型上下文（由测试守住，避免双份注入）。

## Acceptance Criteria

- [x] 作者对 **D（先做/不做）× A / B / C** 做出书面裁决；结论写入 ADR-0090 §二.6（含理由与生效日期），
      并去掉「另行裁决」字样。按决策章惯例走 architect + 作者批准 + 24h cooling-off（或显式 override 留痕）。
- [ ] N/A（未选 A/B）。若选 A/B：**消费路径已存在**（D 已落地，或明确「由 `SessionWriter::read()` 的调用方消费」并给出该调用方）；
      否则必须先回答「谁在什么命令/测试里能观测到新落盘条目」，答不出即改判 C。
- [ ] 若选 A/B：新增条目**可判别** —— `type` 新值 **或** 记录新增 `topic`/`source` 字段，并有一条 `read()` 后的断言测试。
- [ ] 若选 A/B：同批更新 `kWhitelistedTopicCount` + 两个含「13」的测试用例 + ADR-0079 v1.1 D6 表（amendment 留痕）。
- [ ] 若选 A/B：**不变量 + 测试** —— transcript 记录永不进入 `build_context` / 模型上下文；
      `fold_turns=true` 时树内 assistant 节点 = 1 且 transcript 中 `turn.end` 条数 = `run.done.turns`；`fold_turns=false` 时不重复注入。
- [ ] 若选 A/B：**前向兼容已选定并测试** —— (a) 独立 `type` 值 ⇒ 旧消费方按 type 过滤即忽略；或 (b) 复用 `type` + 判别字段 ⇒ 更新既有按 `step` 计数的消费方/测试。不得留「需确认」。
- [ ] 若选 A/B：**体积基准可复现** —— 固定 fixture（`fold_turns∈{on,off}` × turns∈{5,20,100} × 含 1 次 provider error）×
      一条可复制命令 × 输出 `行数 / 字节数 / 是否触发 rotation`；并明确「**不承诺跨 rotation 回放**」
      （`rotate_if_needed()` 会 rename 主文件，而 `SessionWriter::read()` 只打开主文件 ⇒ 长 run 溢出后回放会丢前半段），
      或把该缺口列为前置缺陷另行立项。
- [x] 若选 C（**已选**）：ADR-0090 §二.6 不再有「另行裁决」，且 §七.2 / §五 V8 两处指针同步。
- [x] 裁决落地后**回填宿主提案**：`coding-agent-adr-0090-0091-text-sync.md` 的 `## Status`（PARTIAL → 结论）+ 两处 ADR 指针。
- [x] `python3 tools/gen-improvement-index.py --check` 一致；`adr_lint` 通过；`docs_drift_audit` 0 DRIFT。

## Capabilities

- 消除 ADR-0090 §二.6 的唯一悬空裁决点（模式 #10 孤儿待办），并给出可判定的几个选项。
- 若选 A/B：transcript 对「agent 每一轮决定了什么」有据可查（**文本层**决策序列）；
  若选 C：明确承认「transcript 不含 agent 轨迹」的限制与其替代观测面（`llm.*` + EventLog）。

## Impact

- **改动面**：选 A/B ⇒ `src/core/session_writer.cpp`（白名单 + `serialize_record` 判别字段 + 映射）、
  `src/core/types/session_writer_config.h`、`tests/test_session_writer.cpp`、`docs/adr/adr-0079`（D6 表）、
  `docs/adr/adr-0090`（§二.6 / §七.2 / §五 V8）；选择 D 另需 `src/core/engine.cpp` 的启用点与 `examples/pdk_chat_demo/main.cpp`。
  选 C ⇒ 仅 `docs/adr/adr-0090`。
- **兼容性**：选 A/B 属**行为变更**（transcript 文件内容增加）。前向兼容按 AC 的 (a)/(b) 二选一，不留「需确认」。
- **体积账本（两套机制，勿混）**：transcript → `SessionWriter::rotate_if_needed()` 的 `max_file_size × max_rotation_files`（默认 100MB × 3）；
  **会话树 → `SessionManager::compact()` 的 compaction 阈值（Phase 2.2）—— 本提案不改变树的任何内容**，故**不触 compaction**。
  若将来想让 harness 轨迹参与压缩，那是另一件事，须单独立项。
- **估时**：C ≈ 0.2 天（纯文档）；A/B 在 **D 未做**时 ≈ 0.5 天（白名单 + 常数 + 测试 + ADR）但**收益为 0**；
  A/B **含 D** ≈ 1 天。三个数字并列，请按「收益/成本」选边。
- **依赖**：无（可独立于任何 Phase 推进）。

## 非目标

- 不改变**会话树**内容，不触 compaction 阈值。
- 不新增 transcript 回放 API（`read()` 仍返回 raw 行；跨 rotation 回放未承诺）。
- 不与 ADR-0080 EventLog 的全量订阅重复建设（机器消费者已满足）。
