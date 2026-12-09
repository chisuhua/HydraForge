# chat-session-read-timeout Specification

## Purpose
TBD - created by archiving change chat-session-read-timeout. Update Purpose after archive.
## Requirements
### Requirement: ChatSession SHALL use self-pipe + poll for timer-driven read interrupt

`ChatSession::Impl::input_thread_main` SHALL 在构造函数创建内部 self-pipe (`pipe2(O_CLOEXEC | O_NONBLOCK)`),将 `std::getline(std::cin, line)` 替换为 `poll([STDIN_FILENO, pipe_read_fd_], ...)` + `read(STDIN_FILENO, buf, N)`,Periodic timer (Sprint 30 已 ship 50ms) callback SHALL 写 self-pipe wake-up byte 让 poll 立即返回。

#### Scenario: Default path backward compatible (zero behavior change)

- **WHEN** `ChatSession` 构造时不传 `timer_handle` (nullptr 默认, Sprint 30 D9 lazy)
- **THEN** Impl 构造 self-pipe (pipe2 成功), pipe_read_fd_ + pipe_write_fd_ 有效 fd
- **AND** input_thread 注册 fallback TimerService (Sprint 30 D9 lazy 路径)
- **AND** periodic timer 50ms 写 self-pipe wake-up byte
- **AND** 主循环 poll 监听 2 fd, 任一就绪即处理

#### Scenario: Self-pipe creation failure fallback

- **GIVEN** `ChatSession::Impl` 构造时 `pipe2()` 失败 (例如 fd 耗尽)
- **WHEN** Impl 构造返回
- **THEN** `pipe_read_fd_ = pipe_write_fd_ = -1` (防御性 default)
- **AND** input_thread 注册 timer 但 callback 检查 `pipe_write_fd_ >= 0` 后才 write (避免写 invalid fd)
- **AND** 主循环 `poll` 调用检查 `pipe_read_fd_ >= 0` 后才加入 pollfd 数组 (避免 poll 监听过期 fd)

#### Scenario: Timer periodic fire wakes up poll

- **GIVEN** `ChatSession` with timer (注入或默认) + self-pipe 创建成功
- **AND** `input_thread` 正在 `poll([STDIN_FILENO, pipe_read_fd_], ...)` 阻塞
- **WHEN** timer 周期性 fire (50ms 周期)
- **THEN** timer callback 写 1 byte 到 `pipe_write_fd_`
- **AND** `pipe_read_fd_` 在 poll 数组中立即就绪 (POLLIN)
- **AND** `poll` 立即返回 (不再阻塞至 100ms timeout)
- **AND** 主循环检查 `shutdown_check_pending_` flag (Sprint 30 atomic flag) → 设置即 break

### Requirement: ChatSession SHALL maintain 100ms mid-run cancel responsiveness

外部调用 `request_stop()` 设置 `stop_input_thread_` 后,`input_thread` SHALL 在 100ms 内检测并退出 (50ms timer 周期 + poll 内核调度延迟 ≤ 100ms 总耗时)。Sprint 30 已 ship 周期性 flag 检查,Sprint 31 通过 self-pipe 让 timer 真正中断 read 而非等待 read 返回后才检查 flag。

#### Scenario: External request_stop triggers shutdown within 100ms

- **GIVEN** `ChatSession` 运行中,input_thread 正在 poll 阻塞
- **AND** 外部调用 `request_stop()` 设 `stop_input_thread_ = true`
- **WHEN** 等待 100ms
- **THEN** input_thread 已退出 (timer 周期唤醒 poll + flag 检查 → break)
- **AND** 不会再有新消息入 steering/follow_up 队列
- **AND** elapsed time `< 100ms` (50ms timer + poll 内核调度)

#### Scenario: Timer-driven wake-up precedes request_stop

- **GIVEN** `ChatSession` 运行中,input_thread 正在 poll 阻塞
- **AND** timer 周期性 fire 触发 wake-up (timer 在 request_stop 之前)
- **WHEN** poll 返回 (因 wake-up byte)
- **THEN** 主循环先检查 `shutdown_check_pending_` (Sprint 30 atomic flag, release/acquire)
- **AND** 设 set → break (exit thread)
- **AND** `request_stop()` 后续调用是 no-op (thread 已退出)

### Requirement: ChatSession SHALL clean up self-pipe resources on destruction

`ChatSession::Impl` 析构函数 SHALL 遵循 D4 五步顺序 (Sprint 30 D8 扩展):
1. ①cancel periodic timer (idempotent)
2. ②timer_=nullptr
3. ③close pipe_write_fd_ (Sprint 31 新增)
4. ④close pipe_read_fd_ (Sprint 31 新增)
5. ⑤no-op child/pipes (Sprint 30 保留)

#### Scenario: Active timer + pipe cancelled on Impl destruction

- **GIVEN** `ChatSession::Impl` with active periodic timer + active self-pipe
- **WHEN** `ChatSession` 析构
- **THEN** `~Impl()` 第 ① 步 cancel timer (Sprint 30)
- **AND** 第 ② 步 timer_=nullptr
- **AND** 第 ③ 步 `::close(pipe_write_fd_)` (若 `>= 0`)
- **AND** 第 ④ 步 `::close(pipe_read_fd_)` (若 `>= 0`, 设 `-1` 防止 double-close)
- **AND** 函数体执行先于成员析构,所有 Impl 成员仍存活,无 UAF

#### Scenario: Self-pipe fd leak check (ASan)

- **GIVEN** `ChatSession` 正常生命周期 (构造 → run → 析构)
- **WHEN** ASan preset 跑 `test_chat_session`
- **THEN** 0 fd leak (pipe_read_fd_ + pipe_write_fd_ 都在 ~Impl 关闭)
- **AND** 0 memory leak (Impl members 全在 unique_ptr 自动析构)

### Requirement: ChatSession SHALL support FakeTimer-based unit testing of read interrupt

实现 SHALL 允许测试通过 FakeTimerService 注入 timer (Sprint 30 已 ship PIMPL void* pattern),验证 timer-driven wake-up 真正中断 poll。

#### Scenario: Test fires periodic timer and verifies read interruption

- **GIVEN** `ChatSession` with FakeTimerService (PIMPL void* 注入)
- **AND** input_thread 正在 poll 阻塞
- **WHEN** 测试调用 `fake_timer.fire_periodic(periodic_id)`
- **THEN** timer callback 同步执行 (Sprint 30 flag + Sprint 31 write self-pipe)
- **AND** pipe_read_fd_ 可读 (有 1 byte wake-up)
- **AND** 主线程 polling `poll` 立即返回
- **AND** input_thread 检测 `shutdown_check_pending_` 或 poll EINTR → break

#### Scenario: Test verifies 50ms wake-up responsiveness

- **GIVEN** `ChatSession` with FakeTimerService + self-pipe 创建成功
- **AND** input_thread 正在 poll 阻塞 (simulating TTY 永久挂死场景)
- **WHEN** 测试调用 `fire_periodic(periodic_id)` 1 次
- **THEN** input_thread 在 `< 100ms` 内响应 (timer fire + poll wake-up + flag check + break)
- **AND** `request_stop()` 后续调用是 no-op

### Requirement: ChatSession SHALL NOT change public API

`ChatSession` 公开类 API SHALL 保持不变。Sprint 30 已 ship `void* timer_handle` 第 7 可选参数,Sprint 31 仅扩展 Impl 内部 (self-pipe + poll + timer callback write wake-up byte),不暴露任何新类型给公开 API。

#### Scenario: Public header unchanged

- **WHEN** 检查 `examples/pdk_chat_demo/chat_session.h`
- **THEN** 文件 SHALL NOT 包含任何新公开方法或成员
- **AND** 7-参数构造函数签名 SHALL 不变 (Sprint 30 `void* timer_handle = nullptr`)
- **AND** `request_stop()` / `chat()` / `try_pop_input()` 等公开方法签名 SHALL 不变

#### Scenario: Existing 10 test cases compile unchanged

- **WHEN** 构建所有现有 10 个 `test_chat_session` test cases
- **THEN** 测试文件零修改 (新增 test case 除外)
- **AND** 所有 10 个现有 tests PASS 与 pre-migration 行为一致

