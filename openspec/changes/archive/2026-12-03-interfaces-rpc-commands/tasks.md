# 任务 — RPC 命令面补齐（#67）

## 1. 清单本体（第一交付物）

- [x] 1.1 `docs/research/2026-12-03-pi-rpc-command-inventory.md`：从 Pi 的
      `rpc-commands.md` 逐条抄出 **33 条**命令（10 组），给出本仓落点 / 状态 / 理由
- [x] 1.2 显式 **N/A 集 11 条** + 逐条理由（可核对到代码位置）
- [x] 1.3 与 Pi 的**形状**差异登记（线格式 / 参数名 / 返回字段）

## 2. ChatSession 的两处 additive API

- [x] 2.1 `drain_queue(QueueKind)` → 返回被清文本（计数不变量与 `try_clear_queue` 一致）
- [x] 2.2 `reset_session(session_id)` → 切到**空**会话（清内存上下文 + 切 transcript 落点）

## 3. RPC 命令面

- [x] 3.1 `RpcHandler` 增 `RpcModel` + 两个末尾带默认值的构造参数（模型目录 / 初始模型）
- [x] 3.2 带外：`clear_queue` / `get_available_models` / `get_commands`
- [x] 3.3 排队：`new_session` / `switch_session` / `cycle_model` / `set_session_name` /
      `get_session_stats` / `get_entries` / `get_fork_messages` / `get_last_assistant_text`
- [x] 3.4 `get_state` 补 Pi 同名键（`model` / `isStreaming` / `pendingMessageCount` /
      `sessionFile`）；`messageCount` **键缺席**（读 `history()` 是 data race）
- [x] 3.5 异常兜底：worker / 读线程的异常 ⇒ `ok:false` + `command_failed`（不再 terminate）
- [x] 3.6 装配期快照：`main.cpp` 从 `engine->get_llm_provider()->available_models()` 取目录

## 4. 测试

- [x] 4.1 新增 `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_commands.cpp`
      （**表驱动** + 8 个定向用例；10 例 / 91 断言）
- [x] 4.2 CMake 注册（`add_executable` + `add_test`）

## 5. 门禁

- [x] 5.1 `cmake --build build-test -j4` ⇒ exit 0 / 0 error
- [x] 5.2 core `ctest -LE must_realllm -j2 -E test_skill_interpreter` ⇒ **301/301 PASS**
- [x] 5.3 examples `ctest -LE must_realllm` ⇒ **40/40 PASS**
- [x] 5.4 `build-tsan` 定向 2 个二进制（rpc_commands / rpc_mode）⇒ 0 warning
- [x] 5.5 `openspec validate --strict` ⇒ valid
