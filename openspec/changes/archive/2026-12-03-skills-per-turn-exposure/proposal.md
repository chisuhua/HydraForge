# 提案 — 技能作用域（Pi #57 残余：`allowed-tools` ⇒ 未列工具对模型不可见）

## Why

baseline **#57**「技能只注入 name/description/path，全文按需加载」的状态是 🟡，其缺口正是
本 change 的一半：

> 「`disable-model-invocation` 与 `allowed-tools` 的**执行期语义**未接（frontmatter 解析在了
>  `skill_frontmatter.h`，但 `allowed-tools` 只影响子进程 `SkillCapability`，**不影响模型
> 看到的工具集**）。」

3.2c 已落 **`disable-model-invocation`**（该技能不注入 `<available_skills>`）。剩下的那一半是
**`allowed-tools`**：技能**被模型读入后**，未列出的工具应当**对模型不可见**（不是「调用被拒」
——「拒绝」发生在模型已经看到、已经决策之后；「不可见」才是缩小搜索空间）。

## What Changes

- **harness 获得「技能作用域」seam**：`HarnessConfig::skill_scope_resolver`
  （上一轮最后一次工具调用 ⇒ 当前作用域；`nullopt` = 无作用域 ⇒ 既有行为逐字不变）。
  每轮按作用域把**作用域外**的已注册工具放进 `ToolExposurePolicy::excludes`
  ⇒ 复用 **1.4 的暴露度机制**（`kHidden` = 不下发、不进索引、按名调用被拒），
  不另造一套可见性开关。
- **技能条目携带 `allowed-tools`**：`SkillEntry` 增 `allowed_tools` / `has_allowed_tools`，
  从 frontmatter 填充（`parse_skill_frontmatter` 已有解析，本 change 只接线）。
- **会话侧解析作用域**：本仓的技能调用路径 = **模型读入技能的 `SKILL.md`**
  （`<available_skills>` 段只给 name/description/location，全文按需读）⇒ 会话在
  「工具调用是文件读 + 路径命中某技能的 `SKILL.md`」时把该技能的 `allowed-tools`
  设为作用域（**粘性**：直到读到另一个技能；技能未声明 ⇒ 解除）。

## Non-goals

- **不做**「技能一被读入就改变工具白名单」之外的东西：不改 `SkillCapability` 的子进程校验
  （那条路径已存在，与模型可见性是**两件事**：前者防越权执行，后者缩小模型的可见集）。
- **不做** `session.before_fork` / `_switch` 一类门控点（本轮前序 change 的遗留，与 #57 无关）。
- **不改** `disable-model-invocation` 的既有语义（3.2c 已落）。

## Acceptance

- 作用域生效时，模型收到的声明集**只含**作用域内的工具；
- 作用域为空列表（技能显式声明 `allowed-tools:` 且为空）⇒ 模型**看不到任何工具**；
- 无作用域 ⇒ 声明集与既有行为一致（零回归）；
- 真实会话路径：读入 `SKILL.md` 的那一轮**之后**，声明集收窄（端到端）。

## Capabilities

- `skills-per-turn-exposure`（新增 spec，3 个 Requirement）

## Impact

- `pdk/chat_session/src/agent_harness.{h,cpp}`：`SkillScopeResolver` + 每轮作用域应用 +
  记录最后一次工具调用。
- `pdk/chat_session/src/request_assembly.{h,cpp}`：`SkillEntry.allowed_tools`。
- `pdk/chat_session/src/chat_session.cpp`：`resolve_skill_scope()` + `hcfg` 接线。
- `tests/test_pdk_chat_session_skill_scope.cpp`（新增）：harness 3 例 + 会话 E2E 1 例。
- **无公开 API 破坏**：`HarnessConfig` 新增字段 + `SkillEntry` 新增字段（都是 additive）。
