# fix-timer-service-destructor-hang Specification

## Purpose
TBD - created by archiving change fix-timer-service-destructor-hang. Update Purpose after archive.
## Requirements
### Requirement: TimerService SHALL use condition_variable_any (NEW)

`TimerService` SHALL use `std::condition_variable_any` (NOT `std::condition_variable`) for its internal `cv_` synchronization primitive, so that `cv_.wait(lock, predicate)` and `cv_.wait_until(lock, deadline, predicate)` automatically respond to the worker's `stop_token` when `~TimerService()` calls `std::jthread::request_stop()`.

#### Scenario: dtor unblocks worker via stop_token (idle case)

- **GIVEN** `TimerService` worker thread is blocked in `cv_.wait(lock, [&]{ return st.stop_requested() || !timers_.empty(); })` (timers_.empty() == true after all oneshot fired)
- **WHEN** `~TimerService()` runs, triggering `std::jthread` RAII → `request_stop()` + `join()`
- **THEN** `condition_variable_any` 自动注册 stop_callback → notify_all → worker wakes up
- **AND** worker predicate `[&]{ return st.stop_requested() || ... }` evaluates to true (st.stop_requested() now true)
- **AND** worker exits while loop, jthread::join() returns within < 100ms
- **AND** `~TimerService()` completes, no hang, no SIGTERM

#### Scenario: dtor unblocks worker via stop_token (periodic case)

- **GIVEN** `TimerService` worker thread has a periodic timer with 10ms period (worker is in cv_.wait_until between fires)
- **WHEN** `~TimerService()` runs, triggering stop_token
- **THEN** `condition_variable_any` notifies cv_ → worker wakes from wait_until
- **AND** predicate checks st.stop_requested() → true → wait_until returns
- **AND** worker exits while loop, dtor completes within < 100ms

### Requirement: TimerService destructor SHALL complete within 1 second (NEW)

`~TimerService()` SHALL complete (worker thread fully joined) within 1 second of invocation, regardless of:
- Timer queue state (empty / has pending oneshot / has periodic)
- Worker thread state (idle in cv_.wait / firing callback / about to fire)
- System load (CI sandbox / production)

This is a hard contract — violating it means the process must be SIGTERM'd, indicating the implementation has a synchronization bug.

#### Scenario: dtor returns within 1s when worker idle (test_timer_service regression guard)

- **GIVEN** `TimerService` instance `t` created, no timers registered, worker idle for 100ms in cv_.wait
- **WHEN** `t.reset()` is called (triggers ~TimerService)
- **THEN** `t.reset()` returns within < 1000ms (preferably < 100ms)
- **AND** no SIGTERM, no hang, no zombie threads

#### Scenario: dtor returns within 1s with active periodic timer (regression guard)

- **GIVEN** `TimerService` instance `t` created, periodic timer registered with 10ms period
- **WHEN** 50ms elapsed, `t.reset()` is called (dtor interrupts periodic firing)
- **THEN** `t.reset()` returns within < 1000ms (preferably < 100ms)
- **AND** no SIGTERM, no hang

### Requirement: TimerService SHALL preserve existing public API (UNCHANGED)

`TimerService` SHALL NOT modify the `ITimerService` contract interface or any public method signatures. The change is purely internal (cv_ type swap), invisible to all consumers (Sprint 29 SkillInterceptor, Sprint 30 ChatSession, WorkflowCallbackChannel).

#### Scenario: public API unchanged

- **WHEN** checking `include/agenticdsl/contract/timer_service.h`
- **THEN** all public methods (`register_oneshot` / `register_periodic` / `cancel`) have unchanged signatures
- **AND** `make_default_timer_service()` returns same `unique_ptr<ITimerService>` type

### Requirement: TimerService worker SHALL preserve exception isolation (UNCHANGED)

The worker's exception isolation pattern (`try { cb(); } catch (...) { /* worker 不死 */ }`) SHALL be preserved across the cv_ type change, ensuring misbehaving callbacks don't terminate the worker thread.

#### Scenario: misbehaving callback doesn't kill worker

- **GIVEN** `TimerService` with a periodic timer whose callback throws `std::runtime_error`
- **WHEN** the callback fires 5 times
- **THEN** worker continues running after each throw (exception caught at line 124)
- **AND** subsequent periodic fires succeed normally

