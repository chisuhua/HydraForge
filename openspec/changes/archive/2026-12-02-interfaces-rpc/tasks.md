# Tasks — Phase 3.1 后半（interfaces-rpc）

> TDD；门禁 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`
> + examples 树 `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm`。
> **新增测试文件后必须重跑 `cmake -S . -B build-test`**（tests/CMakeLists.txt 用 GLOB 之外，
> examples 树是显式 `add_executable` —— 两处都要注册）。

## Task 0 — 前置确认（开工门）

- [x] 0.1 D5（先 JSON 后 RPC）已签批 —— 见 `archive/2026-12-01-interfaces-json/`，无需新 ADR
- [x] 0.2 确认 `ChatSession` 不可重入 ⇒ 决定 D2 的带外/排队分轨（证据：`Impl::messages` 无整体锁）
- [x] 0.3 确认 `request_stop()` / 两个队列 push 的线程安全性（`cancellation_mutex_` /
      `steering_mutex_` / `follow_up_mutex_`）

## Task 1 — 会话层公开 API（D4）

- [x] 1.1 `include/agenticdsl/pdk/chat_session.h`：新增 `push_steering` / `push_follow_up`（additive）
- [x] 1.2 `pdk/chat_session/src/chat_session.cpp`：实现搬入新方法；`try_push_*_for_test` 改一行转发
- [x] 1.3 既有 `_for_test` 调用方零改动（转发保签名）
- [ ] 1.4 **standalone PDK 仓库双仓同步**（ADR-0021 §7）—— 需 `git push`，**等用户确认**

## Task 2 — RPC 协议层（#67 / #68）

- [x] 2.1 `examples/pdk_chat_demo/rpc_handler.{h,cpp}`：协议形状（D1）+ 三种行（响应/事件/ready）
- [x] 2.2 `id` 原样回显；`ok:false` + `error{code,message}`；非法 JSON / 缺参 ⇒ 不抛
- [x] 2.3 带外/排队分轨（D2）：单 worker + 队列 + cv；`out_mutex_` 保证整行原子（D5）
- [x] 2.4 `get_state` 只读自带锁字段（D3）
- [x] 2.5 12 个命令全部接线（`prompt`/`steer`/`follow_up`/`abort`/`get_state`/`get_messages`/
      `compact`/`set_model`/`get_tree`/`fork`/`clone`/`shutdown`）
- [x] 2.6 有序关闭（D6）：`reason` 三态可判别

## Task 3 — CLI 接线

- [x] 3.1 `cli_args_parser.cpp`：`is_known_mode` 加 `rpc`；错误文案 → `interactive|print|json|rpc`
- [x] 3.2 `cli_options.h`：mode 注释加 rpc
- [x] 3.3 `main.cpp`：`run_non_interactive` 加 rpc 分支（**纯新增**，print/json 路径逐字不变）
- [x] 3.4 CMake：`SOURCES` / `HEADERS` 加 rpc_handler

## Task 4 — 测试

- [x] 4.1 `test_pdk_chat_demo_rpc_mode.cpp`（8 例 / 43 assertions）：
      id 回显 / 未知 method 仍回显 id / 非法输入不抛 / prompt 走 mock /
      **并发不串话（顺序判据）** / abort 带外 / steering 入队 / shutdown 收尾 + reason
- [x] 4.2 测试侧**线程安全行收集器**（`LineCollector : std::streambuf`）——
      三方并发写 stdout，直接用 `ostringstream` 就是 data race
- [x] 4.3 `test_cli_args_parser.cpp`：「未知值」样本由 `rpc` 换成 `bogus`（rpc 已合法），
      新增 `--mode rpc is accepted`
- [x] 4.4 examples 树 CMake 注册（显式 `add_executable` + `add_test`）
- [x] 4.5 **死锁回归**：修掉 D7 的两处（worker 退出条件漏 `stop_` / drain 缺 notify）后
      重跑 —— 修前 `ctest` 直接超时（exit 124，gdb attach 见两线程都卡在 `pthread_cond_wait`）
- [x] 4.6 TSan：`build-tsan` 树跑 `test_pdk_chat_demo_rpc_mode` ⇒ **0 warning**

## Task 5 — 端到端冒烟

- [x] 5.1 `echo '<4 条命令>' | pdk_chat_demo --mock --mode rpc`（cwd = `examples/pdk_chat_demo`）：
      ready → `r1` get_state → `r3` get_state（`pending_commands:1` 证明 prompt 在途）→
      `r4` shutdown → 事件行 → `r2` prompt 结果 → 收尾行
- [x] 5.2 与 `--mode json` 对照：两者的 `Tool not found: loop/run`（mock 模式）**完全一致**
      ⇒ 既有 demo 缺口，不是 RPC 引入

## Task 6 — 门禁与文档同步

- [x] 6.1 core 树 `ctest -LE must_realllm -j2 -E test_skill_interpreter` = **294/294 PASS**
- [x] 6.2 examples 树 `ctest -LE must_realllm` = **38/38 PASS**
- [x] 6.3 5 守卫全绿（known-defects / improvement-index --check / adr_lint / docs_drift_audit / httplib-macro）
- [x] 6.4 as-built §二.8（条目映射）+ §三 覆盖率复算（68.6% / O1 44，#67 记 🟡）
- [x] 6.5 as-built §六 登记既有 TSan UAF（`~Impl` 成员析构）+ **归因实验**证明非本会话引入
- [x] 6.6 improvement `coding-agent-interfaces` Status + AC 勾选；roadmap §五 3.1 / §十 Phase 3 行
- [x] 6.7 `tools/gen-improvement-index.py` 重生成；`tools/adr_relationships.py` 重生成
- [x] 6.8 归档（完成于本批归档时）：`git mv` 到 `openspec/changes/archive/`（**archive 在 .gitignore 内 ⇒ `git add -f`**）
      + `docs/active-status.md` 登记

## 升级触发（量化）

- 补齐 Pi 的 33 个命令（当前 12）⇒ 另立 change（#67 从 🟡 转 ✅ 的前置）
- 真·增量 `message_update` 穿透到 harness ⇒ 前置是「`CloudStreamingGenerationStream` 有生产调用方」
