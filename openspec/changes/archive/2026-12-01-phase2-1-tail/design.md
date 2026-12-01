# Design — Phase 2.1 尾巴

## D1 — 技能：目录即技能，只注入元数据

- **发现**：`<work_dir>/.hydraforge/skills/<name>/SKILL.md` 与 `~/.hydraforge/skills/<name>/SKILL.md`；
  每个含 `SKILL.md` 的**子目录**是一个技能（Pi 的 skill root 约定）。
- **覆盖**：同名技能项目级胜出（后扫到的覆盖先扫到的）。
- **注入格式**（照 Pi）：

```
<available_skills>
  <skill>
    <name>deploy</name>
    <description>deploy the app</description>
    <location>/abs/path/SKILL.md</location>
  </skill>
</available_skills>
```

- **frontmatter**：只解析 `---` 块内的 `name:` / `description:`（不做 YAML 依赖）；
  缺 `name` ⇒ 目录名。
- **开关**：与上下文文件**同受** `AgentConfig::load_context_files` 控制 ——
  两者都是「读用户/项目目录下的文件」，拆成两个开关只会让嵌入方漏关一个。

## D2 — prompt 模板：在 chat 入口展开

- **发现**：`<work_dir>/.hydraforge/prompts/*.md` + `~/.hydraforge/prompts/*.md`，文件名即命令名。
- **展开**：`/name rest` ⇒ 模板正文；`$ARGUMENTS` 替换为 `rest`；模板无占位符且 `rest` 非空 ⇒
  追加到末尾（保证参数不被静默丢弃）。
- **时机**：`ChatSession::chat()` 的**最开头**（user message 构造之前）⇒ 事件、持久化、harness
  请求看到的都是展开后的文本。
- **与内建命令的关系**：`/compact` / `/model` … 在 `CommandRegistry` 层被消费，到不了 `chat()`；
  demo 的「未知命令」分支改为先试模板，命中则放行到 `chat()`。
- **失败语义**：模板没命中 ⇒ `nullopt` ⇒ 原文透传（**不报错、不改写**）——
  `/tmp/foo` 这类以 `/` 开头的普通输入不该被当成命令错误。

## D3 — `context_edit` 的定位方式

投影里的**合成消息**（摘要 / system 快照）没有 entry id ⇒ `ProjectedEntry::id` 为空；
只有真实 message / branch_summary entry 才有 id。`ChatSession::history_entry_ids()` 返回
**已落盘前缀**的 id（与 `history()` 按下标对齐，未落盘的尾巴不在其中）。

`edit_context(entry_id, replacement)`：
- `replacement` 有值 ⇒ `meta.replacement = {"content": <值>}`（投影替换 `content` 字段）；
- `replacement` 为 `nullopt` ⇒ `meta.replacement = null`（投影**丢弃**该消息）；
- 未知 `entry_id` ⇒ `false`（不写 entry）；
- 写入后推进 `last_node_id_` 并用投影重建 `messages`（INV-7 ③④）。

## D4 — `model_change` 的语义边界

`set_model(model)` 改的是**实际生效的模型名**（`agent_cfg.model` + `HarnessConfig.model`），
并追加 `model_change` entry（`meta = {provider?, model}`）。**不**做 provider 运行时切换 ——
那需要重建 provider 链，属独立 change。`request_model_switch()` 保持原语义（只记偏好）。

## 风险

| 风险 | 缓解 |
|------|------|
| 技能扫描在每次组装 system 时都读目录 | 只在 `load_context_files` 开启时扫；目录通常为空 ⇒ 开销是一次 `directory_iterator` |
| 模板名与内建命令重名 | 内建命令先消费（`CommandRegistry` 优先），模板不会覆盖内建命令 |
| `history_entry_ids()` 与 `history()` 错位 | id 在 `persist_messages` 追加、在投影重建时整体刷新；两者都按同一序列推进 |

## 回滚

三项都是**增量**：技能/模板由开关控制（`load_context_files`），`set_model` / `edit_context`
是新增 API ⇒ 回滚即不调用；已写入的 `model_change` / `context_edit` entry 按 2.2 的投影规则
本来就不进上下文（`model_change`）或只改投影（`context_edit`）⇒ 无需数据迁移。
