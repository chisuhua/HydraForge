# static-logger Specification

## Purpose

ChatSession 的 4 处 `std::cerr`（`ensure_dir_0700` ×2 + `cleanup_stale` ×2 静态上下文）绕过项目 `ILogger` facade（ADR-0068 §3.1 精神）。本 spec 定义进程级 default logger API + detail 路由 helper，使静态上下文日志统一走 ILogger，未 set 时 fallback `std::cerr`（向后兼容）。

## Requirements

### Requirement: ChatSession 进程级 default logger API

`ChatSession` 类提供静态方法管理一个**进程级**的 `ILogger` 共享实例。该实例被静态上下文（`ensure_dir_0700`, `cleanup_stale` 等无 `Impl` 实例的方法）使用。

#### API

```cpp
namespace hydraforge::pdk {

class ChatSession {
 public:
  // 设置进程级 default logger。重复调用会替换前一个 logger
  // (unique_ptr 所有权转移)。nullptr 表示清空 (fallback 到 std::cerr)。
  // 调用方负责生命周期: 通常在 main 启动期 set 一次, 进程结束前不必 clear。
  static void set_default_logger(std::unique_ptr<agenticdsl::ILogger> logger);

  // 获取当前 default logger。返回 nullptr 表示未 set。
  static agenticdsl::ILogger* get_default_logger();

  // 显式清空 default logger (主要用于测试 teardown)。
  static void clear_default_logger();

 private:
  static std::unique_ptr<agenticdsl::ILogger>& default_logger_slot();
};

}  // namespace hydraforge::pdk
```

**实现约束**:
- 使用 Meyers singleton (`static` 局部变量在函数内), C++11 magic statics 保证线程安全初始化
- 静态成员为 `std::unique_ptr<agenticdsl::ILogger>`, 不裸指针
- 无锁访问 (假设 set 与 get 不并发; main 启动期 set, 之后只读)

**NOTE (指针生命周期)**: `get_default_logger()` 返回的裸指针**仅在**当前没有并发的 `set_default_logger()` / `clear_default_logger()` 调用期间有效。调用方必须保证: (a) 持有指针期间不调 set/clear; (b) 在持有指针前完成一次 `get_default_logger()` 调用取快照; (c) 多线程场景下使用原子读写或外部同步。

**NOTE (singleton per binary)**: Meyers singleton 存在于每个 link 单元独立。`pdk_chat_session` 是 STATIC+PIC，host binary + `libLoopAgent.so` 各自持有副本。当前 host binary 是唯一调用方; 若未来 `.so` 内调 `cleanup_stale`，需在 `.so` 内独立 set。

#### Scenario: 设置非 nullptr logger (R1.1)
- **WHEN** `ChatSession::set_default_logger(make_unique<CapturingLogger>(...))` 后调用 `get_default_logger()`
- **THEN** 返回 CapturingLogger 指针 (非 nullptr)
- **AND THEN** 该指针与 set 时构造的 CapturingLogger 是同一对象

#### Scenario: 设置 nullptr 等价于 clear (R1.2)
- **GIVEN** 已 set 一个 logger
- **WHEN** `set_default_logger(nullptr)`
- **THEN** `get_default_logger()` 返回 nullptr

#### Scenario: 替换前一个 logger (R1.3)
- **GIVEN** 已 set logger A
- **WHEN** `set_default_logger(logger_B)` (logger_B 与 logger_A 不同)
- **THEN** `get_default_logger()` 返回 logger_B
- **AND THEN** logger_A 被析构 (无泄漏)

#### Scenario: 线程安全一次性初始化 (R1.4)
- **GIVEN** 多个线程 (N=8) 同时首次调用 `get_default_logger()`
- **WHEN** 每个线程观察到结果
- **THEN** 均返回同一指针 (Meyers singleton 语义)
- **AND THEN** 由 `tests/test_pdk_chat_session_static_logger.cpp` `TEST_CASE "concurrent first call returns same pointer"` 验证 (8 jthread 并发 + TSan gate)

### Requirement: 4 处 std::cerr 静态上下文走 default logger

`ensure_dir_0700` 与 `cleanup_stale` 内的 4 处诊断输出经 `detail::log_static_diag(level, msg)` 路由 helper 统一管理: 已 set logger 时走 ILogger, 未 set 时 fallback `std::cerr`。

#### Scenario: 路由 helper — set 路径走 ILogger (R2.1)
- **WHEN** 已 set CapturingLogger 作为 default logger, 调用 `detail::log_static_diag(kError, "[session] create_directories failed: /x")`
- **THEN** CapturingLogger 收到 1 条 `LogLevel::kError` 级日志 + 消息精确等于输入
- **AND THEN** 由 `TEST_CASE "log_static_diag routes to ILogger when set"` 单测验证 (确定性强, 不依赖失败注入)

#### Scenario: cleanup_stale stat failed → log path (R2.2)
- **GIVEN** 已 set default logger
- **AND THEN** 临时 dir 含损坏的 `.json` 文件 (stat 失败)
- **WHEN** `ChatSession::cleanup_stale(dir)`
- **THEN** CapturingLogger 收到 ≥ 1 条 `kWarn` 级日志
- **AND THEN** 消息含 `[session/cleanup] stat failed:`

#### Scenario: fallback std::cerr (向后兼容) (R2.3)
- **GIVEN** 未 set default logger
- **WHEN** 触发 ensure_dir_0700 失败 / cleanup_stale 失败
- **THEN** 行为**不变**: 仍输出到 `std::cerr`
- **AND THEN** `get_default_logger()` 返回 nullptr

#### Scenario: set 后立即生效 (R2.4)
- **GIVEN** 未 set
- **WHEN** `set_default_logger(logger)` 后立即 `cleanup_stale(dir)` 触发
- **THEN** logger 收到日志 (无需任何额外同步)

### Requirement: main.cpp 启动期 set default logger

**新增** `main.cpp` 启动早期（约 `EventHandler handler(bus);` 之前）:
```cpp
// chat-session-static-logger-injection: 启动期 set 进程级 default logger,
// 覆盖 ensure_dir_0700 与 cleanup_stale 的 4 处 std::cerr (lift 残余)
hydraforge::pdk::ChatSession::set_default_logger(
    std::make_unique<agenticdsl::StderrLogger>());
```

#### Scenario: `--mock` 运行验证 (M1.1)
- **GIVEN** 已 set default logger (main.cpp)
- **WHEN** 启动 pdk_chat_demo 与无效 `--session <bad-id>` (触发 ensure_dir_0700 失败或 cleanup_stale)
- **THEN** 诊断经 `agenticdsl::log::emit` 输出 `[WARN]/[ERROR]` tag (与项目其它日志格式一致)
- **AND THEN** 进程级 stderr 仍可见 (StderrLogger 桥接回 log facade)

## Unchanged Requirements

- `ChatSession` 构造 / `chat()` / `request_stop()` / 队列 / 持久化 API **不变**
- 现有所有 ctest 不修改; 默认 nullptr 时所有行为字节级一致
- examples `chat_session.h` shim / `cancellation_registry.h` shim **不变**

## 风险验收

| 风险 | 验收 |
|---|---|
| 静态成员初始化顺序问题 | 测试 R1.4 多线程并发首次访问均得同一指针 ✅ |
| set 与 get 在不同线程并发 | 当前使用模式 (main 启动期 set, 之后只读) 无此场景; 文档化约束 (NOTE 指针生命周期) |
| 旧调用方依赖 std::cerr 文本 | R2.3 fallback 路径保留 ✅ |
| singleton per binary (STATIC+PIC 多 link 单元) | NOTE 文档化约束; 当前 host binary 唯一调用方 ✅ |
