# chat-session-timer-migration Specification

## Purpose
TBD - created by archiving change chat-session-timer-migration. Update Purpose after archive.
## Requirements
### Requirement: ChatSession SHALL accept optional ITimerService injection

`ChatSession`公开构造函数 SHALL 接受第 7 个可选参数 `ITimerService* timer = nullptr`,默认 nullptr。
- 当 `timer` 为 `nullptr` 时,实现 SHALL **不在构造函数** 创建 TimerService (D9 lazy,避免 jthread 影响 fork+exec timing),而是在 `input_thread_main` 入口处若 `timer_ == nullptr` 则 fallback `make_default_timer_service()` (per-thread 局部 `unique_ptr`,函数返回时自动析构)。
- 当 `timer` 非 `nullptr` 时,实现 SHALL 使用注入的 timer 实例 (测试可传 FakeTimerService),且 SHALL NOT 创建默认 TimerService。
- 生命周期契约 (D10,镜像 `workflow_callback_channel.h:47-51`):
  - 注入 timer 时,调用方必须保证: ChatSession 析构前,timer 的 callback 已无 in-flight 执行 (cancel 不等待已收集但未执行的 callback,`[this]` 捕获可能触发 UAF)。
  - 推荐顺序: 析构 ChatSession → 析构 timer。
  - nullptr fallback 路径安全 (per-thread `unique_ptr` RAII 自动 join)。

#### Scenario: Default timer path (backward compatible)

- **WHEN** `ChatSession` 构造时不传 `timer` 参数 (nullptr 默认)
- **THEN** 构造函数不创建 TimerService (D9 lazy,避免 jthread 干扰)
- **AND** `input_thread_main` 入口若 `timer_ == nullptr` 则 fallback `make_default_timer_service()`
- **AND** `input_thread_main` 返回时局部 `unique_ptr` 析构,jthread 自动 join

#### Scenario: Explicit timer injection (testing path)

- **WHEN** `ChatSession` 构造时传 `timer = &fake_timer`
- **THEN** 实现使用 `fake_timer` 注册 periodic timer
- **AND** 实现不创建默认 TimerService
- **AND** 测试代码保留 `fake_timer` 所有权,可在测试结束后自行析构

#### Scenario: Public ChatSession constructor signature backward compatible

- **WHEN** 调用方使用现有 6-参数 `ChatSession(...)` 构造 (无 timer 参数)
- **THEN** 编译通过,行为与 pre-migration 一致 (periodic wake-up 启用,但 shutdown 响应延迟 < 50ms,比 pre-migration "永久挂死" 更好)

### Requirement: ChatSession SHALL register periodic timer in input_thread for shutdown responsiveness

`ChatSession::Impl::input_thread_main` SHALL 在函数入口注册 periodic timer (周期 50ms),timer callback 设 `shutdown_check_pending_` atomic flag (release 序)。
主循环 loop-top SHALL 检查 `shutdown_check_pending_` (acquire 序),若 set 则跳出循环。

#### Scenario: Periodic wake-up triggers shutdown_check_pending

- **GIVEN** `ChatSession` with FakeTimerService
- **AND** `input_thread` 正在 `std::getline(std::cin, line)` 阻塞
- **WHEN** timer 周期性 fire (50ms 周期 × N 次)
- **THEN** 每次 fire 触发 callback 设置 `shutdown_check_pending_ = true`
- **AND** 主循环下次 wake-up 时检测到 flag,跳出循环,thread 退出

#### Scenario: EOF shutdown cancels timer (no leak)

- **GIVEN** `ChatSession` with FakeTimerService
- **AND** `input_thread` 注册 periodic timer
- **WHEN** `std::getline(std::cin, line)` 返回 false (EOF, stdin 关闭)
- **THEN** `input_thread_main` 设 `stop_input_thread_ = true` + `notify_all()` + `break`
- **AND** RAII guard 在 `input_thread_main` 函数返回时析构 → cancel periodic timer + reset TimerService
- **AND** timer 不 leak (FakeTimerService.oneshots_.size() == 0 after guard dtor)

#### Scenario: shutdown_check_pending causes early exit

- **GIVEN** `ChatSession` with FakeTimerService
- **AND** `input_thread` 注册 periodic timer,正处于 getline 阻塞
- **WHEN** 外部 `request_stop()` 设 `stop_input_thread_ = true`
- **AND** timer 周期性 fire 设置 `shutdown_check_pending_`
- **THEN** 主循环 loop-top 检查两个 flag (stop_input_thread_ + shutdown_check_pending_),任一 set 即 break
- **AND** thread 退出耗时 < 100ms (50ms 周期 + 调度延迟)

### Requirement: ChatSession SHALL preserve 100ms mid-run cancel responsiveness

外部调用 `request_stop()` 设置 `stop_input_thread_` 后,`input_thread` SHALL 在 100ms 内检测并退出 (50ms timer 周期 + 调度延迟 ≤ 100ms 总耗时)。

#### Scenario: External request_stop triggers shutdown within 100ms

- **GIVEN** `ChatSession` 运行中,input_thread 正在 getline 阻塞
- **AND** 外部调用 `request_stop()` 设 `stop_input_thread_ = true`
- **WHEN** 等待 100ms
- **THEN** input_thread 已退出 (timer 周期唤醒 + flag 检查 → break)
- **AND** 不会再有新消息入 steering/follow_up 队列

### Requirement: ChatSession SHALL clean up timer resources on destruction

`ChatSession::Impl` 析构函数 SHALL 遵循 D8 四步顺序:
1. ① cancel active periodic timer (防御性,idempotent)
2. ② `owned_timer_.reset()` (jthread join 排空 in-flight callback)
3. ③ kill child (N/A,no-op for ChatSession)
4. ④ close pipes (N/A,no-op for ChatSession)

#### Scenario: Active timer cancelled on Impl destruction

- **GIVEN** `ChatSession::Impl` with active periodic timer registered
- **WHEN** `ChatSession` 析构 (例如测试结束)
- **THEN** `~Impl()` 函数体第 ① 步 cancel timer (idempotent,即使 input_thread 已退出也安全)
- **AND** 第 ② 步 `owned_timer_.reset()` 触发 `~TimerService()` → jthread join 排空 in-flight callback
- **AND** 函数体执行先于成员析构,所有 Impl 成员仍存活,callback 内 `[this]` 访问合法

#### Scenario: Injected timer NOT destroyed by Impl

- **GIVEN** `ChatSession::Impl` constructed with `timer = &fake_timer`
- **WHEN** `ChatSession` 析构
- **THEN** `fake_timer` 不被 Impl 析构 (owned_timer_ 为 nullptr)
- **AND** 调用方保留 `fake_timer` 用于测试断言

### Requirement: ChatSession SHALL support FakeTimer-based unit testing

实现 SHALL 允许测试通过 `FakeTimerService` 注入 timer,验证 periodic shutdown_check_pending 路径确定性触发。

#### Scenario: Test fires periodic timer deterministically

- **GIVEN** `ChatSession` with FakeTimerService
- **AND** `input_thread` 正在 getline 阻塞 (stdin 通过 pipe 注入,不立即 EOF)
- **WHEN** 测试调用 `fake_timer.fire_periodic(periodic_id)`
- **THEN** timer callback 同步执行,设 `shutdown_check_pending_ = true`
- **AND** input_thread 主循环检测到 flag,跳出循环,thread 退出
- **AND** `request_stop()` + join 耗时 < 200ms

#### Scenario: FakeTimer does not require worker thread

- **GIVEN** FakeTimerService 注入到 ChatSession
- **WHEN** `register_periodic` 被调用
- **THEN** 无 worker thread 创建 (无 `std::jthread` 开销)
- **AND** callback 被 capture 但不自动执行
- **AND** 测试代码 MUST 调 `fire_periodic(id)` 触发 callback

### Requirement: ChatSession SHALL NOT change public API

`ChatSession` 公开类 API SHALL 保持不变。新增第 7 个可选参数 SHALL 是 Impl 构造函数内部细节,不暴露为公开 API 变更。

#### Scenario: Public header unchanged

- **WHEN** 检查 `examples/pdk_chat_demo/chat_session.h`
- **THEN** 文件 SHALL NOT 包含任何新公开方法或成员
- **AND** 7-参数构造函数签名 SHALL 匹配 (新参数末尾可选,默认 nullptr)
- **AND** `request_stop()` / `try_pop_input()` / `pop_next_input()` 等公开方法签名 SHALL 不变

#### Scenario: Existing call sites compile unchanged

- **WHEN** 构建所有现有 `test_chat_session*` test cases
- **THEN** 测试文件零修改 (新增 test case 除外)
- **AND** 所有现有 tests PASS 与 pre-migration 行为一致

