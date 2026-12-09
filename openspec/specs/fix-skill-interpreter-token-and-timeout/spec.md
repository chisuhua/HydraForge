# fix-skill-interpreter-token-and-timeout Specification

## Purpose
TBD - created by archiving change fix-skill-interpreter-token-and-timeout. Update Purpose after archive.
## Requirements
### Requirement: SkillInterpreter 接受 stop_token 参数

`SkillInterpreter::run` SHALL 接受 `std::stop_token token = {}` 形参, 默认空 token 保持向后兼容. `SkillInterpreter::Impl::run` SHALL 接受同形参并转发至 `ipc_loop_and_wait`. `ipc_loop_and_wait` SHALL 接受 `std::stop_token token = {}` 形参.

#### Scenario: 默认参数零行为变更
- WHEN 调用方以 2 参数调用 `interpreter.run(skill, cap)`
- THEN 默认 `token={}` 被使用, 与原无限等待行为不同但正确
- AND 现有调用方 (CognitiveWorker + 9 个 tests) 零回归

### Requirement: 外部 cancel 立即 SIGKILL

`ipc_loop_and_wait` 的 while 循环 SHALL 在每次迭代顶部检查 `token.stop_requested()`. 若 cancelled, SHALL 立即 `kill_retry(pid, SIGKILL)` + `waitpid_reap(pid, &status)` 并返回 `ErrorCode::Abort`, 不等 `cap.timeout_ms`.

#### Scenario: pre-cancel 立即 SIGKILL
- WHEN `token.stop_requested() == true` (pre-cancel)
- THEN 子进程被 SIGKILL + waitpid_reap
- AND `SkillResult.error_code == ErrorCode::Abort`
- AND elapsed time < 5s (不等到 30s default timeout)

### Requirement: 回归守卫

`tests/test_skill_interpreter.cpp` SHALL 包含 1 个新 case "7.8b pre-cancelled stop_token triggers immediate SIGKILL", 验证 pre-cancel 后 run() 在 < 5s 内返回 `ErrorCode::Abort`.

#### Scenario: 测试拦截回归
- WHEN 未来回退 while 循环的 token 检查
- THEN pre-cancel 测试中 `elapsed` 会达到 timeout_ms (30s)
- AND `CHECK(elapsed < 5000)` 断言失败 → 测试拦截

### Requirement: SkillInterpreter SHALL forward stop_token through llm_generate (SHIPPED)

`SkillInterpreter::Impl::dispatch_llm_generate` SHALL 接受 `std::stop_token token` 参数并透传到 `llm_->generate(gen_req, token)`,调用方 SHALL 提供真实 token (而非 hard-coded `{}`)。✅ SHIPPED in commit `10176c5` (Wave 4 follow-up #1)。

#### Scenario: Token parameter accepted (SHIPPED)

- **GIVEN** SkillInterpreter::Impl with valid `agenticdsl::ITimerService*` timer
- **WHEN** `dispatch_llm_generate(req, cap, token)` 被调用 with 外部 `std::stop_token`
- **THEN** 函数接受 `const std::stop_token& token` 参数 (line 746)
- **AND** 透传到 `llm_->generate(gen_req, token)` (line 770, 替换原 hard-coded `{}`)
- **AND** 调用方代码 (line 685) 透传 `token` 而非 `{}`

#### Scenario: Early-exit on cancelled token (SHIPPED)

- **GIVEN** SkillInterpreter::Impl with `token.stop_requested() == true` (外部已 cancel)
- **WHEN** `dispatch_llm_generate(req, cap, token)` 被调用
- **THEN** line 754 检查 `token.stop_requested()` 立即 return error (避免调 llm_->generate)
- **AND** 返回 `IPCResponse{false, nullptr, "cancelled before llm_generate"}` (line 755)
- **AND** ✅ SHIPPED in commit `dd97bcb` (Oracle bg_e3787930 观察 #1)

### Requirement: SkillInterpreter SHALL timeout LLM call after cap.timeout_ms (待实施)

`SkillInterpreter::Impl::dispatch_llm_generate` SHALL 在 `llm_->generate()` 调用超过 `cap.timeout_ms` 时强制返回 error, 独立线程 + cv.wait_for + 必要时 `kill(pid, SIGKILL)` 清理子进程。⏳ 待实施 (Sprint 33+ 独立 wave, 详见 design.md D1)。

#### Scenario: LLM call exceeds cap.timeout_ms triggers timeout

- **GIVEN** SkillInterpreter::Impl with `cap.timeout_ms = 5000` (5 秒)
- **AND** LLM provider 故意 hang (mock provider 模拟, 10 秒不返回)
- **AND** `dispatch_llm_generate` 被调用
- **WHEN** worker thread 调 `llm_->generate()` 5 秒后仍未返回
- **THEN** 主线程 `cv.wait_for(5000ms)` 超时返回
- **AND** 主线程 `kill_retry(pid, SIGKILL)` 清理子进程
- **AND** 返回 `IPCResponse{false, nullptr, "llm_generate timeout"}`
- **AND** worker thread 立即 join (子进程已死, llm provider 释放 fd)

#### Scenario: LLM call returns before timeout (正常路径)

- **GIVEN** SkillInterpreter::Impl with `cap.timeout_ms = 5000`
- **AND** LLM provider 正常返回 (1 秒)
- **WHEN** `dispatch_llm_generate` 被调用
- **THEN** worker thread 1 秒后 `done.store(true)` + `cv.notify_all()`
- **AND** 主线程 `cv.wait_for` 立即唤醒 (不超时)
- **AND** worker thread join 完成
- **AND** 返回 `IPCResponse{true, {{"content", result.text}}}`

#### Scenario: Misbehaved provider ignores stop_token

- **GIVEN** SkillInterpreter::Impl with `cap.timeout_ms = 5000`
- **AND** LLM provider 不响应 `std::stop_token` (misbehaved, 永远 hang)
- **WHEN** 外部调用 `request_stop()` 设 token cancel
- **AND** `dispatch_llm_generate` 被调用
- **THEN** worker thread 调 `llm_->generate(gen_req, token)` 不响应 token
- **AND** 5 秒后主线程 cv 超时
- **AND** `kill_retry(pid, SIGKILL)` 清理子进程
- **AND** worker thread join 立即完成
- **AND** 返回 `IPCResponse{false, nullptr, "llm_generate timeout"}`
- **AND** 父进程不永久 block (核心问题修复)

### Requirement: SkillInterpreter SHALL clean up worker thread on destruction (待实施)

`SkillInterpreter::Impl` 析构函数 SHALL 确保 worker thread (timeout 实施时新增) 立即 join, 无 thread leak. ⏳ 待实施 (与 timeout 同步)。

#### Scenario: Worker thread joins on Impl destruction

- **GIVEN** SkillInterpreter::Impl with active worker thread (timeout 测试中)
- **WHEN** `SkillInterpreter` 析构
- **THEN** worker thread 立即 join (jthread RAII 或显式 join)
- **AND** 无 thread leak (ASan 验证)

### Requirement: SkillInterpreter SHALL use cap.timeout_ms as default timeout (待实施)

`SkillInterpreter::Impl::dispatch_llm_generate` SHALL 使用 `SkillCapability::timeout_ms` (Sprint 30 已 ship) 作为 LLM call 默认超时阈值. ⏳ 待实施 (与 timeout 同步)。

#### Scenario: cap.timeout_ms determines LLM call timeout

- **GIVEN** `SkillCapability` with `timeout_ms = 5000`
- **AND** `dispatch_llm_generate` 被调用
- **THEN** worker thread 调 `llm_->generate(gen_req, token)`
- **AND** 主线程 `cv.wait_for(cap.timeout_ms)` 超时阈值

#### Scenario: cap.timeout_ms = 0 means no timeout (current behavior)

- **GIVEN** `SkillCapability` with `timeout_ms = 0` (or default 30000)
- **AND** `dispatch_llm_generate` 被调用
- **THEN** 使用 `cap.timeout_ms` 作为超时 (若 = 0 则不超时, 保留 Sprint 30 behavior)

### Requirement: SkillInterpreter SHALL NOT change public API (待实施)

`SkillInterpreter` 公开类 API SHALL 保持不变. Timeout 实现 SHALL 封装在 Impl 内部, 不暴露任何新方法给公开 API. ⏳ 待实施 (与 timeout 同步)。

#### Scenario: Public header unchanged

- **WHEN** 检查 `src/modules/skill_interpreter/skill_interpreter.h`
- **THEN** 文件 SHALL NOT 包含任何新公开方法或成员
- **AND** `dispatch_llm_generate` 仍是 private (Impl 内部)
- **AND** 公开 API 签名零变化

