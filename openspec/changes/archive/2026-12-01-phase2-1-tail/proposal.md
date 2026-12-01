# Proposal — Phase 2.1 尾巴（Pi #11 / #12 / #16 / #17）

## Why

Phase 2.1 的请求组装（#7/#8/#9/#10/#62）已 ship，但四条与「模型能看到什么 / 用户能改什么」直接相关的
能力仍然缺失：

| 缺口 | 现状 | 后果 |
|------|------|------|
| **技能注入**（#11） | `SystemPromptSections::skills` 是**空占位**（`request_assembly.h:33`） | 项目里的技能对模型**不可见** —— 模型不知道该「按需读」哪个文件 |
| **prompt 模板展开**（#12） | 仓库有三套模板（`src/common/prompts/`），chat 链路**未接** | 用户输入 `/fix 登录坏了` 只能得到「unknown command」；模板能力等于不存在 |
| **`context_edit`**（#16） | entry 类型刚在 2.2 落地（投影已支持），但**没有产生它的入口** | 用户看到一段跑偏的历史无法「只改上下文不改历史」 |
| **模型变更 entry**（#17） | `/model` 只写「记录偏好」，且 provider 切换未接线 | 会话里「什么时候换了模型」无审计痕迹 |

## What Changes

1. **技能发现 + 注入**（#11）：`discover_skills()` / `render_skills_section()` ——
   `<cwd>/.hydraforge/skills/*/SKILL.md` 与 `~/.hydraforge/skills/*/SKILL.md`
   （项目级覆盖用户级同名）；system 段只注入 `name` / `description` / `location`，
   **全文按需读取**（不把技能正文塞进上下文）。
2. **prompt 模板**（#12）：`discover_prompt_templates()` / `expand_prompt_template()` ——
   `<cwd>/.hydraforge/prompts/*.md` 与 `~/.hydraforge/prompts/*.md`；`/name args` 在
   **变成 user message 之前**展开（`$ARGUMENTS` 替换；无占位符则参数追加）；未命中 ⇒ 原文透传。
   demo 的「未知命令」分支改为：命中模板 ⇒ 交给 `chat()`（否则仍是 unknown command）。
3. **`context_edit` 入口**（#16）：`ChatSession::history_entry_ids()`（与 `history()` 按下标对齐的
   entry id）+ `ChatSession::edit_context(entry_id, replacement)`；`nullopt` ⇒ 该消息完全不进上下文。
   原始 entry 不变、计费不变（INV-3）。
4. **模型变更 entry**（#17）：`ChatSession::set_model(model)` —— 改实际生效的模型名
   （下一轮 harness 请求用它）并追加一条 `model_change` entry。

## Out of Scope

- **thinking level**（#17 的后半）：baseline 明示「无该概念」，归 Phase 4 的 #45/#46。
- **技能全文加载 / 技能执行**：本仓的 `.skill.md` 是**命令式脚本**（`SkillInterpreter`），
  与 Pi 的「技能 = 说明文档」是两套机制；本 change 只做 Pi 语义的注入，不合并两者。
- **provider 运行时切换**：`/model` 的 provider 切换仍未接线（`request_model_switch` 只记偏好），
  属独立 change。

## 验收标准

- [ ] 技能：发现两级目录、项目覆盖用户、system 段含 `<available_skills>` 且**不含技能正文**。
- [ ] 模板：`/name args` 展开 `$ARGUMENTS`；无占位符追加；未命中返回 `nullopt`；
      `ChatSession::chat("/name x")` 实际发出的 user 消息是**展开后**的文本。
- [ ] `context_edit`：改投影不改原始 entry；`nullopt` ⇒ 目标消失；未知 id ⇒ 返回 false。
- [ ] `model_change`：`set_model()` 落 entry 且**下一轮请求**用新模型；该 entry 不进上下文。
- [ ] 全量门禁不降（288 → 288+）；5 守卫全绿。

## Impact

- **改动面**：`pdk/chat_session/src/request_assembly.{h,cpp}`、`pdk/chat_session/src/chat_session.cpp`、
  `pdk/chat_session/src/agent_harness.{h,cpp}`、`include/agenticdsl/pdk/chat_session.h`、
  `src/core/session_manager.{h,cpp}`（`project_context_entries`）、`examples/pdk_chat_demo/main.cpp`。
- **数据迁移**：无（新 entry 类型已在 2.2 落地）。
- **估时**：2 天。
