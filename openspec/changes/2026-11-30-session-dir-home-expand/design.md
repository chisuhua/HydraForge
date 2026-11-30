# Design — `~` 展开单源化

## D1 修在库层（`SessionManager`），不修在 demo

只在 demo 的 `main.cpp` 展开也能止血，但：

- 不可单测（demo 是交互式二进制）；
- 任何库使用者把 config 里的 `persist_dir` 直接传给 `SessionManager` 都会踩同一个坑。

`ChatSession` 已经在库层展开 ⇒ 把 `SessionManager` 对齐到同一契约，属于「修契约」而非「修调用方」。

## D2 展开规则放 `src/common/utils/path_expansion.h`

header-only（与 `tests/test_helpers/*.h` 同风格：无新 .cpp ⇒ 无新 CMake 条目），
两个消费方（core 的 `session_manager.cpp`、PDK 的 `chat_session.cpp`）都可达
（`agenticdsl_core` / `pdk_chat_session` 都经 `agenticdsl_includes` 拿到 `${PROJECT_SOURCE_DIR}/src`）。

规则（刻意保守）：

| 输入 | 输出 |
|---|---|
| `"~"` | `$HOME` |
| `"~/x"` | `$HOME/x` |
| `"~user/x"` | **原样**（指定用户 home 与 `$HOME` 不同语义，不猜） |
| `$HOME` 未设置 / 空 | **原样**（不静默改写到意外位置） |
| 非 `~` 开头 | 原样 |

⚠ `~user` 的行为相对旧实现**变了**：旧 `chat_session.cpp` 会把 `~user/x` 展开成
`$HOME` + `"user/x"`（错误拼接）。新实现不展开 ⇒ 到达 `create_directories` 时是字面路径，
会建出 `~user` 目录（与今天一致，因为今天 `SessionManager` 什么都不做）。全仓无 `~user` 用法，
风险为 0；记在此处以免被当成「新引入的行为」。

## D3 `dir()` 返回展开后的路径

`SessionManager::dir()` 是公开 getter（`pdk_chat_demo_dedup` 引入，用于消除对内部成员的直接访问）。
展开放在**构造**里 ⇒ `dir_` 从始至终是真实路径 ⇒ `dir()`、`open()`、`flush_append()` 用的是同一个路径。
若改成「每次使用时展开」，`dir()` 与落盘路径会不一致（审计陷阱）。

## D4 测试必须独占 cwd

断言「cwd 下没有 `~` 目录」天然依赖环境：上一次跑（尤其**缺陷版本**）留下的 `~/` 会让本用例假失败
（实测：RED 验证时就踩了）。故用例内 `fs::current_path(<tmp>)` 并在 RAII guard 里还原，
HOME 同样用 RAII 改/还原（env 是进程级全局）。

## 回滚

`git revert` 本 change 即回到「`SessionManager` 不展开」；`path_expansion.h` 无其他依赖方，
回滚时 `chat_session.cpp` 需同时恢复本地实现（同一 commit 内，天然成对）。
