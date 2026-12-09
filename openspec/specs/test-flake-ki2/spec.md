# test-flake-ki2 Specification

## Purpose
TBD - created by archiving change 2026-09-12-tr-test-flake-ki2. Update Purpose after archive.
## Requirements
### Requirement: KI-2 R1 — 跟踪载体存在

本 spec SHALL 作为 `test_llm_provider_propagation` 并行 ctest flake 的跟踪载体, 防止 active-status.md 隐式提及.

#### Scenario: OpenSpec change 2026-09-12-tr-test-flake-ki2 创建并 archive

- GIVEN TimerService change (`2026-09-10-kernel-timer-service`) ship
- AND Oracle session `ses_f6f8ab1dbffeBh5kdvNi1SEE3k` Minor 3 SHIP-with-fixes 决议要求 KI-2 建跟踪载体
- WHEN 本 OpenSpec change `2026-09-12-tr-test-flake-ki2` 创建并 archive
- THEN `openspec/changes/archive/2026-09-11-2026-09-12-tr-test-flake-ki2/` 存在
- AND `openspec/specs/test-flake-ki2/spec.md` 含本 spec 内容
- AND `docs/active-status.md` 不再隐式提及 `test_llm_provider_propagation` flake, 改为引用本 change tracking ID

### Requirement: KI-2 R2 — 现象文档化

跟踪 SHALL 文档化:
- 现象: `ctest -j$(nproc)` 偶发 `test_llm_provider_propagation (Subprocess aborted)`, exit code 0 但 catch2 标记为 failed
- 串行 `ctest -j1 -R test_llm_provider_propagation` exit 0 PASS (25 assertions, 12 test cases)
- 触发条件: parallel ctest + ≥N 核 CPU + 系统负载

#### Scenario: 单测 isolation 下 PASS

- GIVEN `test_llm_provider_propagation` 单 binary
- WHEN `./build/tests/test_llm_provider_propagation`
- THEN exit 0, 12 test cases 全部 PASS, ≥25 assertions

#### Scenario: 并行 ctest 下偶发 Subprocess aborted

- GIVEN 全量 ctest 配置
- WHEN `ctest --test-dir build -j$(nproc)`
- THEN 偶发 `test_llm_provider_propagation (Subprocess aborted)` 标记
- AND 其他测试不受影响
- AND 重跑单 binary 仍 exit 0 PASS

### Requirement: KI-2 R3 — 根因假设

跟踪 SHALL 列出可能根因 (供 Sprint 29+ debug 起点):
1. catch2 v3.7.0 reporter race (与 KI-1 TimerService catch2 bug 同源)
2. `test_llm_provider_propagation` 内部 RAII 资源竞争 (provider + decorator chain)
3. parallel ctest 进程调度延迟导致 timeout
4. 测试内部 `std::this_thread::sleep_for` timing race

#### Scenario: 假设 catch2 reporter race (与 KI-1 同源)

- GIVEN catch2 v3.7.0 amalgamated
- WHEN 多 TEST_CASE 间 reporter cleanup
- THEN 可能触发 SIGTERM 信号捕获路径
- AND test binary exit 0 但 reporter 输出 FAILED

#### Scenario: 假设测试 RAII 资源竞争

- GIVEN test_llm_provider_propagation 测试 LLM provider + decorator chain
- WHEN 多 worker 并行运行
- THEN provider + decorator 的 mutex/atomic 可能竞争
- AND single-test 模式不触发

### Requirement: KI-2 R4 — 排期建议

跟踪 SHALL 建议修复路径 (按优先级):
1. catch2 v3.8+ 升级 (quick change, 可能自动修 reporter race)
2. test_llm_provider_propagation 单独 debug (gdb + 单进程 reproduce)
3. 如根因为 catch2: 统一升级 v3.8+ (合并到 catch2 upgrade change)
4. 如根因为测试本身: 拆分 catch2 SKIP (per tests/AGENTS.md §3 模式) 或 retry-once 包装

#### Scenario: catch2 v3.8+ 升级 quick change

- GIVEN 单独 OpenSpec change `catch2-upgrade-v38` (待 Sprint 29+ 排期)
- WHEN catch2 amalgamated 替换为 v3.8+ 单文件
- AND 全量 ctest -j1 + -j$(nproc) 跑过
- THEN test_timer_service 不再受 KI-1 reporter bug 影响
- AND test_llm_provider_propagation 在 parallel 模式下不再 abort

#### Scenario: 单独 debug

- GIVEN test_llm_provider_propagation 重复 reproduce (≥100 次)
- WHEN `gdb --batch -ex run -ex bt` attach
- THEN 定位 abort 根因 (reporter race / RAII / scheduling)

### Requirement: KI-2 R5 — 与 TimerService 解耦

本 spec SHALL 明确:
- KI-2 与 TimerService change 零因果关系
- KI-2 排期独立, 不阻塞 TimerService archive
- KI-2 修复并入 Sprint 29+ real-llm-coverage backlog 或 catch2 upgrade 合并 change

#### Scenario: TimerService archive 不阻塞 KI-2

- GIVEN KI-2 跟踪 change 创建
- AND TimerService change 已 ship (commits 188bd8c + bc8d751 + 3307b67)
- WHEN `openspec archive 2026-09-10-kernel-timer-service --yes`
- THEN TimerService change archive 成功
- AND KI-2 跟踪 change 独立排期, 不影响 TimerService archive 时间线

