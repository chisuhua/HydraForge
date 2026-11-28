# coding-agent-extension-surface

**优先级**: 🟠 P1 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §G (52-59)
**阶段**: pi-alignment P3（3.2） | **分类**: extensibility | **类型**: feature
**主题**: 扩展事件面（session/turn/tool/model/compact）+ 门控语义 + 命令模板 + Agent Skills 兼容
**Baseline items**: #36 #52 #53 #54 #55 #56 #57 #58（#59 packages 非目标）

## Status: 🔴 OPEN

## Why

已有设施不少，但不成面：
- `ToolCoordinator` 有 pre/post hook（ADR-0069），但 chat 主路径绕过它（`chat_session.cpp:502` 直连 registry）。
- `IInteractionBus` 有事件，但缺 session/model/compact 的**门控型**事件（可取消、可改写）。
- 无组合语义文档：多个插件订阅同一事件时，谁先、能否改、出错怎么办，都没定义。
- `.skill.md` 是命令式脚本，不兼容 Agent Skills 的 frontmatter 约定；prompt 模板无参数展开。

## What Changes

1. 统一事件目录（session / turn / message / tool / model / compact / input），标注五类语义：通知、就地变更、链式变换、门控、最后覆盖。
2. 门控事件：`tool_call`（block/改参）、`tool_result`（改结果）、`transform_context`（请求前修剪）、`session_before_compact` / `session_before_fork` / `session_before_switch`。
3. 错误策略：门控类 fail-closed；通知类只记录。
4. 命令注册 + prompt 模板展开（`$1` / `$@` / `${1:-default}` / shell 风格引号）。
5. Skills 兼容 Agent Skills frontmatter（`name` / `description` / `allowed-tools` / `disable-model-invocation`）；启动只注入 name/description/path。
6. 扩展可持久化自定义状态（append entry），恢复时读回。
7. 资源发现路径可扩展：`skills/` / `prompts/` / `themes/` 目录约定（全局 + 项目），与 `.so` 插件并列扫描。

## Acceptance Criteria

- [ ] 写一个 .so 插件订阅 5 类事件；阻断一次危险工具调用生效（返回 isError 且工具未执行）。
- [ ] `tool_result` 改写后，模型看到改写值。
- [ ] `transform_context` 能剔除指定消息（模型不可见）。
- [ ] 模板命令 `/review src/a.cpp` 正确展开 `$1`。
- [ ] 插件抛异常：通知类不中断 agent；门控类拒绝执行。
- [ ] 既有 12 个 .so 插件加载不回归（ABI 兼容）。
- [ ] 自定义资源目录被扫描：新增 `prompts/x.md` 后模板命令可用（不改代码）。
- [ ] 扩展自定义状态重启后读回（append entry 路径 + 恢复）。

## Capabilities

- 扩展可在不重启的情况下改变 agent 行为（权限门、审计、上下文修剪）。
- 技能与模板可被复用与分发（本地目录）。

## Impact

- **改动面**：`include/agenticdsl/contract/*`（事件契约）、`src/common/tools/tool_coordinator.*`、`pdk/chat_session`、`pdk/skill_interpreter`。
- **风险**：事件契约一旦发布即 ABI；需版本化（`event_schema_version`）。
- **估时**：7 天。
- **依赖**：`coding-agent-turn-loop`。
