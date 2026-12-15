# sdk-consume-guard-coverage

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: test
**主题**: SDK 消费面守卫偏薄：--consume 未覆盖插件加载 / dispose / 审批门 / SessionManager
**Baseline items**: （无）

<!-- ledger-required -->

## Status: 🔴 OPEN

## Why

**SDK 包守卫只验「最小 consumer 能不能编链跑」**，不覆盖 AgentForge 真正要用的消费面：

- `scripts/verify_sdk_package.sh --consume` 的 consumer 只做：`#include <httplib.h>` + ODR 宏 `#error`
  + `LLMProviderFactory::create(cfg)` + `ToolResult::success(...)`（`scripts/verify_sdk_package.sh:155-205`）。
- **未覆盖**（都是 AgentForge 的真实使用面）：
  - `ChatSession`（构造 / `chat()` / `dispose()`）—— `pdk_chat_session` 归档漏装曾是其首次暴露（见 SDK 块注释）；
  - `PluginLoader`（load/unload 插件 .so）；
  - `set_approval_gate` / `ToolApprovalGate`（审批流 = AgentForge 决策 5）；
  - `SessionManager`（持久化 / 恢复）；
  - `IInteractionBus` 订阅 + 事件派发。
- ⇒ 这 5 个面任何一处「归档清单漏库 / 头缺失 / 链接顺序断」都要等到**下一个真消费者**才被发现，
  而上一轮的教训正是「real consumer 一次性暴露三处」。

## What Changes

扩 `verify_sdk_package.sh --consume`（或增一个 consumer 档，保持快档独立）：

- 在 consumer 里走一遍 AgentForge 的消费路径（离线、无网络、无真实 LLM）：
  构造 `InMemoryBus` / `ToolRegistry` / `SessionManager` / `ChatSession` → 注册一个工具 →
  订阅一个主题 → stub provider 驱动一次 `chat()` → `set_approval_gate(...)` 调到 →
  `PluginLoader` 加载一个已装插件 `.so` → `dispose()` 后再 `chat()` 被拒。
- 守卫仍要快（目标 ≤ 60s）且**缺 SDK 时显式 SKIP**（非静默通过）。

**明确不做**：
- 不做性能/并发压测（那是专门测试的活）；
- 不依赖插件发现路径的改造（若 `sdk-plugin-discovery` 未落地，plugin 加载用显式路径）。

## Acceptance Criteria

- [ ] **AC-1** consumer 覆盖 `ChatSession`：成功 `chat()`（stub provider）+ `dispose()` 后
      `chat()` 被拒（error_message == "session disposed"）。
- [ ] **AC-2** consumer 覆盖 `set_approval_gate`（符号可链接 + 可调用；不触发真实审批交互）。
- [ ] **AC-3** consumer 覆盖 `PluginLoader`：加载一个已装插件 `.so` 成功（显式路径即可），
      并能看到其注册的工具。
- [ ] **AC-4** `SessionManager` / `IInteractionBus` 在 consumer 里真实构造 + 使用（打开会话、
      订阅事件）。
- [ ] **AC-5** 守卫保持快（≤60s）且环境缺失时显式 SKIP；**有判别力**（去掉任一归档或有
      消费者路径的负向对照 ⇒ 必须红）。

## Capabilities

- 「SDK 装出来的东西 = 下游真的用得起来」这条契约有可重跑守卫；改根 `CMakeLists.txt` /
  Config 归档清单时会当场暴露回归。

## Impact

- **改动面**：`scripts/verify_sdk_package.sh`（+ 可能新增 `scripts/sdk_consumer_*.cpp`）。
- **风险**：consumer 变大后变慢；需控制不引入真实网络/真实 LLM。
- **估时**：~1 天。
- **依赖**：`sdk-plugin-discovery`（AC-3 若不显式传 path 则依赖它；显式 path 则无依赖）。
