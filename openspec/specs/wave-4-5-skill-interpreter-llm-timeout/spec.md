# wave-4-5-skill-interpreter-llm-timeout Specification

## Purpose
TBD - created by archiving change wave-4-5-skill-interpreter-llm-timeout. Update Purpose after archive.
## Requirements
### Requirement: SkillInterpreter SHALL timeout LLM call after cap.timeout_ms (NEW D1)

`SkillInterpreter::Impl::dispatch_llm_generate` SHALL 在 `llm_->generate()` 调用超过 `cap.timeout_ms` 时强制返回 error, 独立 `std::thread worker` 调 LLM, 主线程 `std::condition_variable::wait_for(cap.timeout_ms)` 等结果. 超时后 `kill_retry(pid, SIGKILL)` 清理子进程 + worker thread join.

#### Scenario: Default LLM call returns before timeout (正常路径)

- **GIVEN** `SkillCapability` with `timeout_ms = 5000` (5 秒)
- **AND** LLM provider 正常 1 秒返回
- **WHEN** `dispatch_llm_generate` 被调用
- **THEN** worker thread 调 `llm_->generate(gen_req, token)` 1 秒后完成
- **AND** 主线程 `cv.wait_for(5000ms)` 立即唤醒 (worker done.store(true) + cv.notify_all())
- **AND** worker thread join 成功
- **AND** 返回 `IPCResponse{true, {{"content", result.text}}}`

#### Scenario: LLM call exceeds cap.timeout_ms triggers kill_retry (D1 核心防护)

- **GIVEN** `SkillCapability` with `timeout_ms = 5000` (5 秒)
- **AND** LLM provider 故意 hang (mock provider 模拟, 10 秒不返回, 不响应 stop_token)
- **WHEN** `dispatch_llm_generate` 被调用
- **THEN** worker thread 调 `llm_->generate(gen_req, token)` 不返回
- **AND** 主线程 `cv.wait_for(5000ms)` 超时返回
- **AND** `done.load() == false` 触发超时路径
- **AND** `kill_retry(pid, SIGKILL)` 清理子进程 (line 347-352 已 ship)
- **AND** worker thread join 立即完成 (子进程已死, LLM provider 释放 fd)
- **AND** 返回 `IPCResponse{false, nullptr, "llm_generate timeout"}`

#### Scenario: Misbehaved provider ignores stop_token (D1 真正修复场景)

- **GIVEN** `SkillCapability` with `timeout_ms = 5000`
- **AND** LLM provider 不响应 `std::stop_token` (永远 hang, 第三方 provider bug)
- **WHEN** 外部调用 `request_stop()` 设 token cancel
- **AND** `dispatch_llm_generate` 被调用
- **THEN** worker thread 调 `llm_->generate(gen_req, token)` 不响应 token
- **AND** 5 秒后主线程 cv 超时
- **AND** `kill_retry(pid, SIGKILL)` 清理子进程
- **AND** worker thread join 立即完成
- **AND** 返回 `IPCResponse{false, nullptr, "llm_generate timeout"}`
- **AND** 父进程不永久 block (D1 核心价值: 真正修复 misbehaved provider 永久 hang)

#### Scenario: LLM call throws exception (异常路径)

- **GIVEN** LLM provider 抛 `std::runtime_error` (网络错误, 解析错误等)
- **WHEN** `dispatch_llm_generate` 被调用
- **THEN** worker thread catch exception, set `eptr = std::current_exception()`
- **AND** 主线程 `eptr` 非空, `std::rethrow_exception(eptr)` 抛到外层 try-catch
- **AND** 外层 catch 返回 `IPCResponse{false, e.what()}`
- **AND** worker thread join 成功 (异常路径不 leak)

### Requirement: SkillInterpreter SHALL use cap.timeout_ms as default timeout

`SkillInterpreter::Impl::dispatch_llm_generate` SHALL 使用 `SkillCapability::timeout_ms` (Sprint 30 已 ship) 作为 LLM call 默认超时阈值, 无需新加字段.

#### Scenario: cap.timeout_ms determines LLM call timeout threshold

- **GIVEN** `SkillCapability` with `timeout_ms = 3000` (3 秒)
- **AND** LLM provider hang 5 秒
- **WHEN** `dispatch_llm_generate` 被调用
- **THEN** 主线程 `cv.wait_for(3000ms)` (3 秒) 超时返回
- **AND** worker thread 仍在 hang (LLM provider 未返回)
- **AND** `kill_retry(pid, SIGKILL)` 清理子进程
- **AND** 返回 `IPCResponse{false, nullptr, "llm_generate timeout"}`

### Requirement: SkillInterpreter SHALL clean up worker thread on destruction

`SkillInterpreter::Impl` 析构函数 SHALL 确保 worker thread 立即 join, 无 thread leak. D1 实施时 RAII guard 包裹 worker.join() 在所有 exit paths.

#### Scenario: Worker thread joins on Impl destruction

- **GIVEN** `SkillInterpreter::Impl` with active worker thread (timeout 测试中)
- **WHEN** `SkillInterpreter` 析构
- **THEN** worker thread 立即 join (无条件, 即使 worker throw 也 join)
- **AND** 无 thread leak (ASan 验证)
- **AND** `kill_retry(pid, SIGKILL)` 清理子进程 (如未完成)
- **AND** D8 五步析构顺序保留 (cancel timer + close pipe + etc.)

### Requirement: SkillInterpreter SHALL NOT change public API

`SkillInterpreter` 公开类 API SHALL 保持不变. D1 超时实现 SHALL 完全封装在 `Impl::dispatch_llm_generate` 内部, 不暴露任何新方法/字段/参数给公开 API.

#### Scenario: Public header unchanged

- **WHEN** 检查 `src/modules/skill_interpreter/skill_interpreter.h`
- **THEN** 文件 SHALL NOT 包含任何新公开方法或成员
- **AND** `dispatch_llm_generate` 仍是 private (Impl 内部)
- **AND** 公开 API 签名零变化 (Wave 4 已 ship token 透传后稳定)

