# Tasks — `~` 展开单源化

- [x] **T1** 新增 `src/common/utils/path_expansion.h`：`expand_home_path()`（`~` / `~/x` 展开，`~user` 与无 HOME 时原样，见 design D2）。
- [x] **T2** `src/core/session_manager.cpp` 构造展开 `dir`；`session_manager.h` 契约注释补一行。
- [x] **T3** `pdk/chat_session/src/chat_session.cpp` 的本地 `expand_home()` 改为委托同一实现（去重）。
- [x] **T4** `tests/test_session_manager.cpp` 新增 case：HOME→tmp、独占 cwd、断言 `dir()` 展开 + 文件落点 + cwd 无 `~`（`HomeGuard` / `CwdGuard` RAII）。
- [x] **T5** RED 验证：还原 `SessionManager` 展开 ⇒ 新 case 失败（实测 `"~/sessions" != "<tmp>/sessions"`），恢复后通过。
- [x] **T6** demo 端到端：`HOME=<tmp> pdk_chat_demo --mock --session demo-tx2` ⇒ 落 `<tmp>/.hydraforge/sessions/demo-tx2.jsonl`，cwd 无 `~/`。
- [x] **T7** 回归：全量 `ctest -LE must_realllm`（排除已知 flaky）+ 5 个守卫脚本。
