# coding-agent-context-assembly

**优先级**: 🟠 P1 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §B (7-13)
**阶段**: pi-alignment P2（2.1） | **分类**: agent-runtime | **类型**: feature
**主题**: 请求组装：system prompt 分段 + AGENTS.md 发现 + 技能按需加载 + 上下文编辑
**Baseline items**: #7 #8 #9 #10 #11 #12 #16 #17 #62

## Status: ✅ SHIPPED (2026-12-01)

**Ship evidence**：

- ✅ **2.1 核心**（`openspec/changes/archive/2026-12-01-request-assembly/`）：#7 请求四要素 /
  **#8 分段 + 按名 patch** / **#9 AGENTS.md 发现**（工作目录 + 祖先链，`AGENTS.override.md` 同目录替换，
  祖先链止于 `.git`）/ **#10 `SYSTEM.md` 替换 + `APPEND_SYSTEM.md` 追加** / **#62 不受信任门控**
  （+ `docs/security.md`）。守卫 `tests/test_pdk_chat_session_request_assembly.cpp`。
- ✅ **2.1 尾巴**（`openspec/changes/archive/2026-12-01-phase2-1-tail/`）：
  **#11 技能注入** —— `discover_skills()` + `<available_skills>`（只注入 `name` / `description` / `location`，
  全文由模型按 `location` 按需读取；项目级覆盖用户级；与上下文文件同受 `load_context_files` 门控）；
  **#12 prompt 模板展开** —— `discover_prompt_templates()` + `expand_prompt_template()`，
  在 `ChatSession::chat()` 构造 user message **之前**展开（`$ARGUMENTS` 替换 / 无占位符追加 / 未命中透传），
  demo 的未知命令分支改为命中模板即交给 chat；
  **#16 `context_edit`** —— `history_entry_ids()` + `edit_context(entry_id, replacement)`（只改投影、
  原始 entry 与计费不变、`nullopt` ⇒ 目标消失、未知 id 拒绝）；
  **#17 model 变更 entry** —— `set_model()` 更新实际生效模型 + 追加 `model_change` entry（不进上下文）。
- ⚠️ **刻意未做**：`/skill:<name>` 强制加载全文语法 —— baseline #11 只要求「注入 name/description/path，
  全文按需加载」，Pi 也没有该命令；模型按 `location` 自行 `read` 即可。thinking level 归 Phase 4（#45/#46）。
- ⚠️ **仍未做**：第 6 条「把首个请求的 system prompt 持久化为 section 快照，后续按 patch 重放」——
  与 2.2 的 `compaction.meta.system_message` 快照部分重叠；完整 patch 重放属后续批次。

## Why

模型今天的「规则输入」只有一个字符串：
- 不读 `AGENTS.md` / `CLAUDE.md`（运行时零引用），项目规则永远进不了上下文。
- system prompt 不可分段、不可 patch，改一条规则要重建整串。
- Skill 不注入（模型不知道有哪些技能），也没有「按需读全文」的机制。
- 无 `context_edit`：想从未来上下文剔除某条历史，只能删会话。

## What Changes

1. system prompt 分段：`preamble / tools / rules / docs / project_context / skills / cwd`；支持按名 patch（`null` 删除）。
2. 上下文文件发现：工作目录 + 祖先链；顺序 `AGENTS.override.md → AGENTS.md → AGENTS.MD → CLAUDE.md`，每目录取首个；`--no-context-files` 关闭。
3. `SYSTEM.md` 替换 / `APPEND_SYSTEM.md` 追加（项目级优先，不合并）。
4. 技能注入：仅 `name / description / path`；`/skill:<name> <args>` 强制加载全文。
5. `context_edit` entry：append-only 改写某条历史对**未来上下文**的贡献；`replacement: null` = 剔除；不改原始历史/导出/计费。
6. 把「首个请求的 system prompt」持久化为 section 快照，后续按 patch 重放。
7. 上下文文件**不受项目信任门控**（与 Pi 一致）：未信任项目仍读 `AGENTS.md`，但项目内扩展/技能不加载。

## Acceptance Criteria

- [ ] 验收任务中，模型在改文件前读取项目规则（行为证据：首个请求 system 段含 AGENTS.md 内容，或先发起 `read AGENTS.md`）。
- [ ] `AGENTS.override.md` 只替换同目录的 `AGENTS.md`，不影响父目录。
- [ ] 技能全文不在首个请求中出现；`/skill:name` 后才出现。
- [ ] `context_edit` 后，模型看不到被剔除的消息，但 `/tree` 仍能看到原文。
- [ ] 分段 patch 重放后的 system prompt 与直接构造逐字节一致。
- [ ] 未信任项目下 `AGENTS.md` 仍注入（grep 首个请求），项目 `.hydraforge/` 资源不加载。

## Capabilities

- 项目规则生效（coding agent 的基本素养）。
- 技能可发现、可按需加载（省 token）。
- 上下文可修而不毁历史。

## Impact

- **改动面**：`pdk/chat_session`（请求组装）、`src/core/session_manager`（context_edit entry）、`pdk/skill_interpreter`（元数据读取）。
- **风险**：祖先链扫描可能读到用户 home 下的无关 AGENTS.md；需限制在仓库根或显式白名单。
- **估时**：5 天。
- **依赖**：`coding-agent-turn-loop`。
