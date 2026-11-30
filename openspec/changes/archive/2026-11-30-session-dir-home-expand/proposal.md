# Proposal — 持久化路径的 `~` 展开单源化（修 cwd 出现字面 `~/` 目录）

## Why

`examples/pdk_chat_demo/config.json` 的 `session.persist_dir` 是用户路径
`"~/.hydraforge/sessions/"`。这个值有**两个**库内消费方：

- `ChatSession` —— 内部 `expand_home()` 展开（`pdk/chat_session/src/chat_session.cpp`）；
- `SessionManager` —— **不展开**，直接 `create_directories(dir_)`（`src/core/session_manager.cpp`）。

于是 demo 在任意工作目录启动时都会在 **cwd** 下写出字面 `~/.hydraforge/sessions/` 目录
（2026-11-30 实测复现，D 批次实施时发现并登记为「已知边界」，本次修）。

根因不是行为差异本身，而是**同一规则有两份实现** ⇒ 漏一处就静默分叉。

## What Changes

1. 新增 `src/common/utils/path_expansion.h`（header-only）：
   `agenticdsl::expand_home_path(path)` —— 唯一的 `~` 展开实现。
2. `SessionManager` 构造时展开 `dir`（`dir()` 返回展开后的真实路径）。
3. `chat_session.cpp` 的本地 `expand_home()` 改为**委托**同一实现（去重）。
4. 测试：`tests/test_session_manager.cpp` 新增 case（HOME 指向临时目录 + 独占 cwd）。
5. 文档：`SessionManager` 构造契约注释补一行「`~` 会展开」。

## Out of Scope

- 不改 `~user/...` 的语义支持（仍不展开 —— 与 `$HOME` 语义不同，不猜）。
- 不改 0700/0600 权限、rotation、JSONL 格式。
- 不改 demo 的 `config.json`（`~` 写法保留：它是用户可读路径，展开由库负责）。

## Acceptance Criteria

- [x] 以 `HOME=<tmp>` 构造 `SessionManager("~/sessions")` ⇒ `dir() == <tmp>/sessions`，文件落在 `<tmp>/sessions/s1.jsonl`。
- [x] 同一用例断言 **cwd 下不出现字面 `~` 目录**（旧行为回归守卫；RED 实测：还原修复后该断言失败）。
- [x] `chat_session.cpp` 与 `SessionManager` 共用同一展开实现（无第二份实现）。
- [x] demo 端到端：`HOME=<tmp> pdk_chat_demo --mock --session demo-tx2` ⇒ 会话落 `<tmp>/.hydraforge/sessions/demo-tx2.jsonl`，cwd 无 `~/`。
- [x] 全量回归零退化。
