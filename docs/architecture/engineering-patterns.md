# 工程模式库（engineering patterns）

**定位**: `docs/GOVERNANCE.md` §1.5 分析层。根 `AGENTS.md` 的 `## ENGINEERING PATTERNS`
（608 行）将在后续期次逐步迁入本文件；本文件是**增量迁移起点**。

**规则**:
- **新模式进本文件**，存量模式暂留 `AGENTS.md`（存量不追溯）。
- 根 `AGENTS.md` 只保留**模式目录表 + 指向本文件的指针**，不保留正文。
- 每条模式必须含：**触发条件** / **症状** / **根因** / **正确形态 vs 错误形态** /
  **如何发现** / **判别力边界**（哪些证据是充分的、哪些不是）/ **反模式** / **何时不适用**。

**已迁入（本文件）**:

| # | 模式 | 域 | 迁入日期 |
|---|---|---|---|
| 1 | RAII 计数 + `condition_variable` barrier：decrement 必须持锁 | 并发 / 生命周期 | 2026-12-13 |

---

## 索引：`AGENTS.md` 中待迁移的模式（存量，暂不追溯）

> 仅列出标题便于检索；正文仍在 `AGENTS.md`，待后续期次迁入。

- 决策层：1 测试驱动发现生产 bug 的标准闭环 / 2 系统性问题的「触发升级」/ 3 真实 LLM 测试断言强度分层 /
  4 SHIP-with-fixes 流程（Oracle 介入）/ 5 默认值 fail-safe（stdin 阻塞死锁）/ 6 contract 层工具抽象 /
  7 并发 ctest race 检测 / 8 OpenSpec change 双 agent 预审 / 9 contract drain API /
  10 post-acceptance hygiene fix 打乱资源创建顺序 / 11 Async Worker + Dual Oracle 循环 /
  12 Loop phase 单源薄壳化 / 15 COW 不可变快照
- 治理层：/ 工程层（LLM 适配器模式见 `src/common/llm/AGENTS.md`）

---

## 1. RAII 计数 + `condition_variable` barrier：decrement 必须持锁

### 触发条件

任何「后台线程持 `[this]` 回调 + 宿主用 barrier 等它归零」的模式：

```cpp
std::atomic<int> in_flight_{0};
std::mutex in_flight_mutex_;
std::condition_variable in_flight_cv_;
```

典型宿主：`stop()` / `~Impl()` / 析构前的「等 in-flight 结束」。

### 症状

- **单跑 100% PASS，`ctest -j4` / 高负载下偶发 hang**（不是失败，是挂死到超时）。
- 挂死点永远在 `in_flight_cv_.wait(lock, pred)`。
- 改成串行（`-j1`）就再也不会出现。

### 根因

`cv_.wait(lock, pred)` 的标准展开是：

```cpp
while (!pred()) wait(lock);   // ① 检查 → ② 释放锁并阻塞
```

①与②之间存在**几条指令的窗口**。若减计数与通知**不持同一把锁**，后台线程可以在该窗口内
完成 `fetch_sub + notify_all()` —— 通知**丢失**（此时 waiter 还没挂到 cv 上），随后
waiter 阻塞且 `pred()` 再也不会被求值 ⇒ **永久阻塞**。

### 正确形态 vs 错误形态

```cpp
// ❌ 错：减计数不持锁 ⇒ 与 wait 的 pred() 检查之间无 happens-before
struct CallbackGuard {
  std::atomic<int>* ctr;
  std::condition_variable* cv;
  ~CallbackGuard() {
    ctr->fetch_sub(1, std::memory_order_acq_rel);
    cv->notify_all();
  }
};

// ✅ 对：减计数在锁内（建立互斥），notify 在锁外（避免唤醒后抢锁）
struct CallbackGuard {
  std::atomic<int>* ctr;
  std::condition_variable* cv;
  std::mutex* mtx;
  ~CallbackGuard() {
    {
      std::lock_guard<std::mutex> lk(*mtx);
      ctr->fetch_sub(1, std::memory_order_acq_rel);
    }
    cv->notify_all();
  }
};
```

**本仓的正确参考实现**：`src/common/contract/inmemory_bus.cpp::dispatch_loop()` ——
`{ lock; in_flight_callbacks_--; cv_.notify_all(); }`。

### 如何发现

1. **记录一条 flaky**：测试在 `-j4` 下 hang、`-j1` 下必过。
2. **grep 同族实现逐个核对**：`grep -rn "in_flight" src/ pdk/`，把每个 barrier 与每个
   decrement 摆在一起看「它们是否共享同一把锁」。
3. **不要只看被报的那个**：本仓 2026-12-13 实例中，同一个 RAII 模式复制了**三次**，
   只有一处是对的（`InMemoryBus`），另两处（`WorkflowCallbackChannel` / `ChatSession`）
   都漏了锁 —— flaky 只报了其中一个。

### 判别力边界（**必读，避免过度声称**）

- **压力测试不是充分证据**。2026-12-13 实例：临时回退修复后，新增的 120 轮
  create/start/stop 压力用例 **120/120 未命中**窗口 —— 因为回调在
  `InMemoryTemporalBackend` 上仅停留 ~1µs，而 timer 周期 50ms ⇒ 命中率 ≈ 0.002%。
- **TSan 也抓不到**：`atomic` + `condition_variable` 是合法用法，不是数据竞争。
- ⇒ 充分的证据只有两条：① 与仓内**已证明正确**的参考实现（`InMemoryBus`）对齐；
  ② 「持锁后 `pred()` 检查与 `fetch_sub` 互斥 ⇒ 窗口消失」的代码级论证。
  压力/功能用例只能**提高暴露概率**，不得当成「已证明修复」。

### 反模式

- 「减计数用 `atomic` 就够了，锁是多余的」—— `atomic` 保证单次读写的原子性，**不**建立
  与 `cv_.wait` 的 happens-before。丢失唤醒正是由此而来。
- 「把 `notify_all()` 挪到锁内」—— 能工作，但唤醒的线程会立刻阻塞在锁上，多一次上下文切换。
  标准写法是「锁内改状态、锁外通知」。
- 「只修被 flaky 报到的那一处」—— 见「如何发现」第 3 步。
- 「用 `sleep` 让它不那么容易命中」—— 掩盖问题，且会让 CI 变慢。

### 何时不适用

- 若没有 barrier（宿主不等回调归零），则减计数不需要锁 —— 但此时**必须有别的**生命周期
  保证（如回调不捕获 `this`）。
- 若用 `std::latch` / `std::barrier`（C++20）替代手写 cv barrier，则把「减计数 + 到达」
  交给标准库，本模式不适用（**优先选标准库**）。

### 关联

- 同族修复（历史）：2026-11-29 `~TimerService()` 的「先 `request_stop()` 再 `notify_all()`」
  —— 同一个「通知时序错位导致永久阻塞」的根因族，但形态不同（那是 dtor 顺序，不是锁一致性）。
- 残留（**未修，如实记录**）：`TimerService::worker_loop()` 在锁内把回调复制到 `to_fire`
  再解锁执行 ⇒ `cancel()` 返回后回调仍可能启动。严格关闭需要 cancel 语义变更
  （等已取出的回调结束），属独立范围。
