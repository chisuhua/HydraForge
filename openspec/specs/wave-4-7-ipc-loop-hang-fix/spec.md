# wave-4-7-ipc-loop-hang-fix Specification

## Purpose
TBD - created by archiving change wave-4-7-ipc-loop-hang-fix. Update Purpose after archive.
## Requirements
### Requirement: SkillInterpreter SHALL close pipe fds after D1 kill_retry (NEW Wave 4.7)

`SkillInterpreter::Impl::dispatch_llm_generate` SHALL 在 `kill_retry(this->child_pid_, SIGKILL)` 后**立即 close** 所有 parent pipe fds (`pipe_out_r_`, `pipe_in_w_`, `pipe_err_r_`) 并设 `-1`, 强制 kernel 立即释放 pipe inode. 配合 Wave 4.6 `waitpid(WNOHANG)` + `stop_input_thread_` flag, 形成 3 重防护防止 IPC loop hang.

#### Scenario: pipe close after D1 kill_retry fixes read_line hang

- **GIVEN** `SkillInterpreter::Impl::dispatch_llm_generate` D1 worker thread 调 `llm_->generate` (BlockingLLMProvider 模拟 hang, 永远不返回)
- **AND** D1 main thread `cv.wait_for(cap.timeout_ms)` 超时
- **WHEN** main thread 调 `kill_retry(this->child_pid_, SIGKILL)` + **close pipe fds** (Wave 4.7 NEW)
- **THEN** `pipe_out_r_` 立即 `close()` + 设 `-1` (kernel 释放 pipe inode 立即清理)
- **AND** IPC loop 下次迭代检测 `pipe_out_r_ == -1` → break IPC loop (Wave 4.7 fix 真正修复 hang)
- **AND** `run()` 返回 timeout error → Wave-4.5-1 test elapsed < 500ms (vs baseline hang 15s)

#### Scenario: pipe close does not affect parent write (write fd independent)

- **GIVEN** `SkillInterpreter::Impl::dispatch_llm_generate` 正常路径 (LLM provider 快速返回, 无 timeout)
- **WHEN** D1 函数返回 IPC response (无 close, pipe 仍 open)
- **THEN** parent write 到 child pipe 正常 (无 D1 kill_retry, 无 close pipe, write fd 仍 valid)
- **AND** 无 false negative (正常路径不受 Wave 4.7 close 影响)

#### Scenario: pipe close + stop_input_thread_ flag 双重保险 (3 重防护)

- **GIVEN** D1 kill_retry 后 + close pipe + `stop_input_thread_ = true`
- **WHEN** IPC loop 下次迭代
- **THEN** **防护 1**: `waitpid(WNOHANG)` 检测 zombie → break
- **OR** **防护 2**: `stop_input_thread_ == true` → while 条件 break
- **OR** **防护 3** (NEW Wave 4.7): `pipe_out_r_ == -1` → read_line 检测 fd 失效 → break
- **AND** 任何 1 个防护触发即 break IPC loop, 不再 hang

#### Scenario: double-close prevention via -1 marker

- **GIVEN** `SkillInterpreter::Impl::~Impl()` 析构时 close pipe fds
- **AND** D1 kill_retry 后 pipe_out_r_ 已设 -1
- **WHEN** `close_fd` helper 检测 `fd >= 0` 才调 close
- **THEN** `pipe_out_r_ == -1` → skip close (避免 double-close UB)
- **AND** no fd leak (ASan 检测)

### Requirement: SkillInterpreter SHALL use close pipe before input_cv_.notify_all (NEW Wave 4.7)

`SkillInterpreter::Impl::dispatch_llm_generate` SHALL 在 D1 timeout 分支按以下顺序操作 (避免 race):
1. `kill_retry(this->child_pid_, SIGKILL)` 杀 child
2. `stop_input_thread_.store(true, release)` 设 flag (IPC loop 下次 break)
3. **close pipe fds** (NEW Wave 4.7: 立即释放 pipe inode)
4. `input_cv_.notify_all()` 通知其他 wait 线程
5. `worker.detach()` 防 std::terminate

**关键顺序**: close 在 notify 之前, 避免 IPC loop 被 notify 唤醒后 read 仍 block (close 在 read 之前 → read 立即返回 0).

#### Scenario: close before notify ordering prevents read race

- **GIVEN** D1 kill_retry 已执行, child zombie
- **WHEN** D1 设 stop flag + close pipe + notify (按此顺序)
- **THEN** IPC loop 被 notify 唤醒 (或下轮 iteration 检测 stop flag)
- **AND** IPC loop 检查 pipe_out_r_ == -1 → break (close 已执行, read 不会 block)
- **AND** IPC loop 不会 read 一个已 close 的 fd (避免 EBADF 或 block)

### Requirement: SkillInterpreter SHALL maintain public API unchanged

`SkillInterpreter` 公开类 API SHALL 保持不变. Wave 4.7 close pipe fix 完全封装在 `Impl` 内部, 不暴露任何新方法/字段/参数给公开 API.

#### Scenario: Public header unchanged

- **WHEN** 检查 `src/modules/skill_interpreter/skill_interpreter.h`
- **THEN** 文件 SHALL NOT 包含任何新公开方法或成员
- **AND** 7-参数 `dispatch_llm_generate` 函数签名不变 (Wave 4.5 + Wave 4.6 已 ship)

