# skill-interpreter-timer-migration Specification

## Purpose
TBD - created by archiving change skill-interpreter-timer-migration. Update Purpose after archive.
## Requirements
### Requirement: SkillInterpreter SHALL accept optional ITimerService injection

`SkillInterpreter::Impl` constructor SHALL accept an optional `ITimerService* timer = nullptr`
parameter as the last positional argument. When `nullptr` is passed (the default), the
implementation SHALL internally create a default `TimerService` via
`agenticdsl::make_default_timer_service()`. When a non-null pointer is passed, the
implementation SHALL use that instance and NOT create a default timer.

#### Scenario: Default timer path (backward compatible)

- **WHEN** `SkillInterpreter` is constructed without an explicit timer argument
- **THEN** the implementation creates a default `TimerService` internally
- **AND** the `ITimerService*` observer points to the default instance
- **AND** no existing call sites need modification

#### Scenario: Explicit timer injection (testing path)

- **WHEN** `SkillInterpreter` is constructed with `timer = &fake_timer`
- **THEN** the implementation uses `fake_timer` for all timer registrations
- **AND** the implementation does NOT create a default `TimerService`
- **AND** the test code retains ownership of `fake_timer` for the duration of the test

#### Scenario: Public SkillInterpreter constructor signature unchanged

- **WHEN** a caller uses the existing 4-argument `SkillInterpreter(tools, bus, llm, ctx)`
  constructor
- **THEN** the implementation compiles and runs identically to pre-migration behavior
- **AND** no source-level changes are required at existing call sites

### Requirement: SkillInterpreter SHALL use ITimerService for hard deadline enforcement

The `ipc_loop_and_wait` function SHALL register a oneshot timer with
`cap.timeout_ms` duration at function entry, and cancel it at function exit (including
all early-return paths). When the timer fires, the implementation SHALL set an atomic
`deadline_exceeded_` flag and the main IPC loop SHALL detect it within the existing
100ms poll granularity and SIGKILL the child process with `ErrorCode::Timeout`.

#### Scenario: Deadline reached triggers SIGKILL

- **GIVEN** a SkillInterpreter with `cap.timeout_ms = 100ms` and a child process
  that does not return within 100ms
- **WHEN** the timer fires after 100ms
- **THEN** `deadline_exceeded_` becomes `true`
- **AND** the main poll loop detects it within the next iteration (≤100ms)
- **AND** the child process receives `SIGKILL`
- **AND** the returned `SkillResult` has `success = false` and `error_code = ErrorCode::Timeout`

#### Scenario: Normal completion cancels timer (no leak)

- **GIVEN** a SkillInterpreter with `cap.timeout_ms = 30000ms` and a child process
  that returns normally within 10ms
- **WHEN** the child exits normally
- **THEN** the oneshot timer is cancelled before the function returns
- **AND** the timer does not fire after the function returns (no spurious callback)

#### Scenario: Cancel path cancels timer (no leak)

- **GIVEN** a SkillInterpreter with `cap.timeout_ms = 30000ms` and an external
  `std::stop_source` that requests stop
- **WHEN** the IPC loop detects `token.stop_requested()` at loop-top
- **THEN** the child process receives `SIGKILL`
- **AND** the oneshot timer is cancelled before the function returns
- **AND** the timer does not fire after the function returns

#### Scenario: max_steps exceeded cancels timer (no leak)

- **GIVEN** a SkillInterpreter with `cap.max_steps = 5` and a child process
  attempting a 6th IPC request
- **WHEN** `steps_used > cap.max_steps` is detected
- **THEN** the child process receives `SIGKILL`
- **AND** the oneshot timer is cancelled before the function returns

#### Scenario: poll error cancels timer (no leak)

- **GIVEN** a SkillInterpreter where `poll()` returns negative with non-EINTR error
- **WHEN** the IPC loop detects the poll error
- **THEN** the child process receives `SIGKILL`
- **AND** the oneshot timer is cancelled before the function returns
- **AND** the returned `SkillResult` has `error_code = ErrorCode::ResourceExhausted`

### Requirement: SkillInterpreter SHALL preserve 100ms mid-run cancel responsiveness

The implementation SHALL preserve the existing 100ms `poll(fds, 2, ...)` clamp (Oracle
SHIP-with-fixes P1, 2026-09-10). External `std::stop_token` cancellation SHALL be
detected and acted upon within 500ms of `request_stop()`, matching the existing
`tests/test_skill_interpreter.cpp` test 7.8c contract.

#### Scenario: External cancel detected within poll granularity

- **GIVEN** a SkillInterpreter running a long-lived SKILL
- **AND** an external thread that calls `ss.request_stop()` 1ms after `run()` starts
- **WHEN** the IPC loop iterates
- **THEN** `token.stop_requested()` is detected at the next loop-top
- **AND** the child process receives `SIGKILL`
- **AND** the elapsed time from `run()` start to return is `< 500ms`

#### Scenario: Timer-driven deadline does not interfere with token cancel

- **GIVEN** a SkillInterpreter with `cap.timeout_ms = 30000ms`
- **AND** an external `std::stop_source` that requests stop after 1ms
- **WHEN** the IPC loop detects `token.stop_requested()`
- **THEN** the returned `SkillResult` has `error_code = ErrorCode::Abort` (not `Timeout`)
- **AND** the timer is cancelled (does not fire later)

#### Scenario: First-wins invariant between timer and token (Oracle Q4 决议)

- **GIVEN** a SkillInterpreter with `cap.timeout_ms = 100ms` and an external
  `std::stop_source` that requests stop after 50ms
- **WHEN** the IPC loop iterates
- **THEN** exactly ONE SIGKILL is sent (whichever path fires first wins: token at 50ms,
  deadline at 100ms — first to reach loop-top triggers kill+waitpid+return)
- **AND** the returned `SkillResult` has either `error_code = ErrorCode::Abort` (token won)
  or `ErrorCode::Timeout` (deadline won), determined by which fired first
- **AND** no double-SIGKILL within a single `run()` call (structurally impossible: each
  return path kills+reaps atomically, then returns)

### Requirement: SkillInterpreter SHALL clean up timer resources on destruction

The `Impl` destructor SHALL cancel any active timer and ensure no in-flight callback
references `Impl` members after the destructor completes. The implementation SHALL
use the same RAII ownership pattern as `WorkflowCallbackChannel`:
`unique_ptr<ITimerService> owned_timer_` (RAII auto-destruct) plus observer
`ITimerService* timer_`.

#### Scenario: Owned TimerService cleanup on Impl destruction

- **GIVEN** a SkillInterpreter constructed with default timer
- **WHEN** the SkillInterpreter is destroyed without calling `run()`
- **THEN** the internal `TimerService` is destroyed
- **AND** the worker `std::jthread` is joined (RAII)
- **AND** no timer callbacks fire after destruction (no UAF)

#### Scenario: Active timer cancelled on Impl destruction mid-run

- **GIVEN** a SkillInterpreter mid-`run()` with an active deadline timer
- **WHEN** the SkillInterpreter is destroyed (e.g. exception in caller)
- **THEN** the active timer is cancelled
- **AND** the `TimerService` worker thread is joined
- **AND** no callbacks access destroyed `Impl` members

#### Scenario: Injected timer NOT destroyed by Impl (caller ownership)

- **GIVEN** a SkillInterpreter constructed with `timer = &fake_timer`
- **WHEN** the SkillInterpreter is destroyed
- **THEN** `fake_timer` is NOT destroyed by Impl
- **AND** the caller retains `fake_timer` for its own use or destruction

### Requirement: SkillInterpreter SHALL support FakeTimer-based unit testing

The implementation SHALL allow tests to inject a `FakeTimerService` that captures
timer registrations and supports deterministic firing of timer callbacks. This
enables tests to verify timer-driven paths without relying on real-time delays.

#### Scenario: Test fires deadline timer deterministically

- **GIVEN** a SkillInterpreter constructed with `FakeTimerService`
- **AND** a SKILL that does not return within real time
- **WHEN** the test calls `fake_timer.fire_oneshot(deadline_id)`
- **THEN** the timer callback executes synchronously
- **AND** `deadline_exceeded_` becomes `true`
- **AND** the IPC loop detects it and SIGKILLs the child within the next iteration

#### Scenario: FakeTimer does not require worker thread

- **GIVEN** a `FakeTimerService` injected into SkillInterpreter
- **WHEN** `register_oneshot` is called
- **THEN** no worker thread is created (no `std::jthread` overhead)
- **AND** the callback is captured but not executed automatically
- **AND** the test code MUST call `fire_oneshot(id)` to trigger the callback

### Requirement: SkillInterpreter SHALL NOT change the public API

The public `SkillInterpreter` class API SHALL remain unchanged. The `Impl` constructor
parameter addition SHALL be internal-only and SHALL NOT be exposed through the public
constructor (which remains a 4-argument constructor). The `Impl` is a private PIMPL
implementation detail.

#### Scenario: Public header unchanged

- **WHEN** inspecting `include/agenticdsl/skill/skill_interpreter.h`
- **THEN** the file SHALL NOT contain any new public method or member
- **AND** the 4-argument constructor signature SHALL match the pre-migration signature
- **AND** the `run()` method signature SHALL be unchanged

#### Scenario: Existing call sites compile unchanged

- **WHEN** building all 10 existing `test_skill_interpreter.cpp` test cases
- **THEN** zero source modifications are required in the test file (for existing tests)
- **AND** all 10 existing tests PASS identically to pre-migration behavior

