# Spec — Phase 2.1 尾巴（#11 / #12 / #16 / #17）

## ADDED Requirements

### Requirement: 技能发现与元数据注入

系统 MUST 从**两级目录**发现技能：`<work_dir>/.hydraforge/skills/<name>/SKILL.md`（项目级）与
`~/.hydraforge/skills/<name>/SKILL.md`（用户级）；含 `SKILL.md` 的子目录即一个技能。
同名技能 MUST 由**项目级覆盖**用户级。

system 段 MUST 只注入 `name` / `description` / `location` 三项，
MUST NOT 注入技能正文（全文由模型按需读取）。

技能注入 MUST 与上下文文件同受一个开关控制（`load_context_files`）；关闭时 MUST NOT 出现该段。

#### Scenario: 两级目录都发现并按名字排序

- GIVEN 用户级有 `review`、项目级有 `deploy`
- WHEN 发现技能
- THEN 结果 MUST 含两条
- AND MUST 按 `name` 排序

#### Scenario: 项目级覆盖同名技能

- GIVEN 两级都有 `dup`，描述不同
- WHEN 发现技能
- THEN 结果 MUST 只有一条
- AND 其描述 MUST 是项目级那份

#### Scenario: 只注入元数据

- GIVEN 某技能正文含 `# body`
- WHEN 组装 system prompt
- THEN 输出 MUST 含 `<available_skills>` 与该技能的 `<name>` / `<location>`
- AND MUST NOT 含 `# body`

#### Scenario: 开关关闭不注入

- GIVEN `load_context_files == false`
- WHEN 组装 system prompt
- THEN 输出 MUST NOT 含 `<available_skills>`

### Requirement: prompt 模板展开

系统 MUST 从 `<work_dir>/.hydraforge/prompts/*.md` 与 `~/.hydraforge/prompts/*.md` 发现模板，
文件名（去 `.md`）即命令名。

输入形如 `/name args` 且命中模板时，系统 MUST 在**构造 user message 之前**把输入替换为模板正文：
`$ARGUMENTS` MUST 被替换为 `args`；模板无占位符且 `args` 非空时 MUST 追加 `args`。
未命中 MUST 返回「未展开」（原文透传），MUST NOT 报错。

#### Scenario: 替换 $ARGUMENTS

- GIVEN 模板 `fix.md` 正文含 `$ARGUMENTS`
- WHEN 输入 `/fix login is broken`
- THEN 展开结果 MUST 含 `login is broken`
- AND MUST NOT 含 `$ARGUMENTS`

#### Scenario: 无占位符时追加参数

- GIVEN 模板 `plain.md` 无 `$ARGUMENTS`
- WHEN 输入 `/plain extra args`
- THEN 展开结果 MUST 含 `extra args`

#### Scenario: 未命中不报错

- GIVEN 不存在名为 `nope` 的模板
- WHEN 输入 `/nope x` 或 `plain text`
- THEN 展开 MUST 返回「未展开」
- AND 调用方 MUST 原样透传

### Requirement: 上下文编辑（context_edit）

系统 MUST 提供「按 entry id 编辑上下文」的入口：追加一条 `context_edit` entry，
**只改投影**，MUST NOT 改原始 entry、MUST NOT 改计费。
`replacement` 为空 ⇒ 目标消息 MUST NOT 出现在投影里。
未知 `entry_id` MUST 被拒绝（不写 entry）。

系统 MUST 能给出与 `history()` 按下标对齐的**已落盘** entry id 列表（供定位）。

#### Scenario: 改投影不改原始 entry

- GIVEN 一条 user 消息与一条指向它的 `context_edit`（replacement 非空）
- WHEN 读取 `history()`
- THEN 该条内容 MUST 为 replacement
- AND `load_jsonl()` 里该 entry 的原始内容 MUST 不变

#### Scenario: replacement 为空则消息消失

- GIVEN `replacement` 为「空」（`nullopt`）
- WHEN 读取 `history()`
- THEN 目标消息 MUST NOT 出现

#### Scenario: 未知 entry id 被拒绝

- GIVEN 不存在的 `entry_id`
- WHEN 调用编辑
- THEN MUST 返回失败
- AND MUST NOT 追加任何 entry

### Requirement: 模型变更落成 entry

系统 MUST 提供运行期改模型的入口：更新实际生效的模型名（下一轮请求使用），
并追加一条 `model_change` entry（含 `provider`（可选）/ `model`）。
该 entry MUST NOT 进入上下文。

#### Scenario: 落 entry 且下一轮生效

- GIVEN 当前模型 A
- WHEN 改为模型 B
- THEN 会话文件 MUST 多出一条 `type == "model_change"` 且 `meta.model == B`
- AND 下一轮 provider 请求 MUST 使用模型 B

#### Scenario: 不进上下文

- GIVEN 一条 `model_change` entry
- WHEN 投影
- THEN 投影 MUST NOT 含该 entry 的内容
