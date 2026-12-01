# Tasks — Phase 3.1 前半

> TDD；门禁 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`。

## Task 0 — D5 决策记录（开工前置）

- [x] 0.1 `docs/architecture/2026-11-27-coding-agent-objective.md` §五 D5 标注「已由作者批准（2026-12-01）」
- [x] 0.2 `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §五 开工前置标注 D5 已签批

## Task 1 — CLI 表面（#65）

- [x] 1.1 `CliOptions::mode` / `positional`；删除 `offline`
- [x] 1.2 flag 表：`--offline` → `--mode <NAME>`（表长仍 14）
- [x] 1.3 `resolve_cli_mode()`（`--mode` > `--print` > TTY）
- [x] 1.4 修 stub cxxopts「flag 吞掉下一个非 `-` 参数」缺陷（`-p "prompt"` 的 prompt 被静默丢弃）
- [x] 1.5 用例：位置参数存活 / `--mode` 非法值拒绝 / `--offline` 已消失 / 模式优先级

## Task 2 — `--print`（#65）

- [x] 2.1 一次性执行：位置参数或整段 stdin；stdout 只输出最终文本
- [x] 2.2 空 prompt ⇒ exit 2；运行失败 ⇒ exit 1
- [x] 2.3 stdout/stderr 分离（诊断全部走 stderr）
- [x] 2.4 E2E 用例：stdout 无 `[main]` / `[INFO]` / `User>`；stderr 有诊断

## Task 3 — `--mode json`（#66）

- [x] 3.1 `JsonEventHandler`：严格 JSONL（`seq` / `ts_ms` / `type`）+ 订阅 `conversation.*` / `tool.execution.*` / `harness.*`
- [x] 3.2 会话头（首行）+ `input` + `message_update`（delta-only）+ `result` + `shutdown`
- [x] 3.3 顺序保证：写 `result` / `shutdown` 前 `bus->wait_for_drain()`
- [x] 3.4 E2E 用例：逐行可解析 / `seq` 连续 / 首行 `session` / `message_update` 早于 `result` / 多行多轮 / stdout 无诊断

## Task 4 — 有序关闭（#69）

- [x] 4.1 第一次信号 ⇒ 优雅退出（既有 flag 路径）；第二次 ⇒ `std::_Exit(130)`
- [x] 4.2 EOF ⇒ `shutdown.reason = "eof"`；信号 ⇒ `"signal"`
- [x] 4.3 非交互模式不启用 stdin 读线程（避免与主线程抢行）

## Task 5 — SDK `dispose()`（#70）

- [x] 5.1 `ChatSession::dispose()`（幂等 / 取消 / 关读线程 / 释放 provider+harness / 发一次事件）
- [x] 5.2 `chat()` 在 disposed 后返回 `session disposed` 且不调 provider
- [x] 5.3 demo 在 `dlclose` 插件前显式 `dispose()`
- [x] 5.4 用例：幂等 / 阻断后续 chat / 置 shutdown 标志 / 事件只发一次 / 换 provider 不复活

## Task 6 — 收口

- [x] 6.1 `scripts/acceptance/*.sh` 与 stdin E2E 显式 `--mode interactive`（非 TTY 降级的连带修复）
- [x] 6.2 全量门禁（288 → 290）+ 5 守卫
- [x] 6.3 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二.7 + 覆盖率表
- [x] 6.4 improvement `## Status` + `gen-improvement-index.py`
- [x] 6.5 commit（`[Reverse Indicator]`）+ 归档（`git add -f`）+ `docs/active-status.md`
