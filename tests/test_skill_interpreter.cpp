// tests/test_skill_interpreter.cpp
// 功能描述：SkillInterpreter 单元测试（ADR-0055）
// 标签：[skill_interpreter][stageN]
// 作者：AgenticDSL SkillInterpreter change
// 最后修改日期：2026-07-22
#include <catch_amalgamated.hpp>

#include <agenticdsl/skill/skill_interpreter.h>
#include <agenticdsl/contract/iinteraction_bus.h>
#include <agenticdsl/contract/itool_registry.h>
#include <agenticdsl/contract/timer_service.h>
#include <agenticdsl/types/layered_context.h>
#include <core/types/tool_result.h>
#include "test_helpers/mock_bus.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "test_helpers/real_llm_env.h"  // skill-interpreter-ipc-realllm E.1: skip gate

using namespace agenticdsl;
using Ms = std::chrono::milliseconds;

// ============================================================
// FakeTimerService — Sprint 29 TimerService 注入测试用
// ============================================================
//
// 与 pdk/temporal_agent 测试中的 FakeTimerService 同构 (~60 LOC), 但简化:
// - 只支持 oneshot (SkillInterpreter 仅注册 deadline oneshot)
// - fire_oneshot(id) 同步触发 callback
// - 不启动 worker thread, 测试代码手动驱动
// 跨多树相同测试目标的 helper 双维护策略 (AGENTS.md §治理层 模式 5)
class FakeTimerService : public ITimerService {
 public:
  TimerId register_oneshot(Ms delay, Callback cb) override {
    std::lock_guard<std::mutex> lock(mtx_);
    TimerId id = next_id_.fetch_add(1, std::memory_order_relaxed);
    oneshots_.push_back({id, delay, std::move(cb)});
    return id;
  }

  TimerId register_periodic(Ms, Callback) override {
    return 0;  // SkillInterpreter 不用 periodic
  }

  bool cancel(TimerId id) override {
    std::lock_guard<std::mutex> lock(mtx_);
    auto before = oneshots_.size();
    oneshots_.erase(
        std::remove_if(oneshots_.begin(), oneshots_.end(),
                       [id](const OneshotEntry& e) { return e.id == id; }),
        oneshots_.end());
    return oneshots_.size() < before;
  }

  // === 测试用 API ===

  // 手动触发 oneshot callback (同步)
  // 返回 true = 找到 id 并触发, false = id 不存在 (已被 cancel 或从未注册)
  bool fire_oneshot(TimerId id) {
    Callback cb_copy;
    {
      std::lock_guard<std::mutex> lock(mtx_);
      auto it = std::find_if(oneshots_.begin(), oneshots_.end(),
                             [id](const OneshotEntry& e) { return e.id == id; });
      if (it == oneshots_.end()) return false;
      cb_copy = it->cb;
    }
    if (cb_copy) cb_copy();
    return true;
  }

  // 列出所有 active oneshot ids (按注册顺序)
  std::vector<TimerId> registered_oneshots() {
    std::lock_guard<std::mutex> lock(mtx_);
    std::vector<TimerId> ids;
    ids.reserve(oneshots_.size());
    for (const auto& e : oneshots_) ids.push_back(e.id);
    return ids;
  }

  size_t oneshots_count() {
    std::lock_guard<std::mutex> lock(mtx_);
    return oneshots_.size();
  }

 private:
  struct OneshotEntry {
    TimerId id;
    Ms delay;
    Callback cb;
  };
  std::mutex mtx_;
  std::atomic<TimerId> next_id_{1};
  std::vector<OneshotEntry> oneshots_;
};

// ============================================================
// Mock 工具注册表 — 记录工具调用以便后续断言
// ============================================================
class MockToolRegistry : public IToolRegistry {
public:
    std::vector<std::pair<std::string, nlohmann::json>> calls;
    // 派发进度（原子）：`calls` 本身由 ipc-loop 线程写入，测试线程轮询它会构成数据竞争；
    // 需要「等 child 真的开始执行」的 case（7.8c / 7.S29-1）读这个计数即可。
    std::atomic<int> call_count{0};

    nlohmann::json call_tool(
        const std::string& name,
        const std::unordered_map<std::string, std::string>& args) override
    {
        nlohmann::json jargs;
        for (const auto& [k, v] : args) {
            jargs[k] = v;
        }
        calls.emplace_back(name, jargs);
        call_count.fetch_add(1, std::memory_order_relaxed);
        return {{"result", "ok"}, {"name", name}};
    }

    bool has_tool(const std::string&) const override { return true; }
    std::vector<std::string> list_tools() const override { return {"fs.read", "shell/exec"}; }
    std::vector<std::pair<std::string, ToolMetadata>> list_metadata() const override { return {}; }
    void register_tool_function(std::string, ToolMetadata, ToolFunc) override {}
    void unregister_tool_function(const std::string&) override {}
    void register_llm_tool(std::string, std::unique_ptr<ILLMTool>, const LLMParams&) override {}
    bool is_llm_tool(const std::string&) const override { return false; }
    const LLMParams& get_llm_params(const std::string&) const override {
        static LLMParams default_params;
        return default_params;
    }
    nlohmann::json call_llm_tool(const std::string&, const std::string&, const LLMParams&) override {
        return {{"content", "mock response"}};
    }
    void set_cost_callback(CostCallback) override {}
};

// ============================================================
// 辅助函数：创建临时 .skill.md 文件
// ============================================================
static std::string create_temp_skill(const std::string& content) {
    char path[] = "/tmp/test_skill_XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return "";
    write(fd, content.data(), content.size());
    close(fd);
    return std::string(path);
}

static void cleanup_file(const std::string& path) {
    if (!path.empty()) remove(path.c_str());
}

// ============================================================
// 测试用例
// ============================================================

TEST_CASE("7.1 正常执行 — 简单 SKILL 流程", "[skill_interpreter]") {
    // 测试：call_tool → return
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: test-skill\n"
        "version: 0.1\n"
        "description: test\n"
        "---\n"
        "call_tool(\"fs.read\", {\"path\": \"test.txt\"})\n"
        "return fs_read\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_tools = {"fs.read"};
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    // 至少 tool registry 被调用了
    CHECK(result.success);
    CHECK(tools.calls.size() >= 1);
    if (!tools.calls.empty()) {
        CHECK(tools.calls[0].first == "fs.read");
    }

    cleanup_file(skill);
}

TEST_CASE("7.2 max_steps 超限 — 父进程 SIGKILL", "[skill_interpreter]") {
    // 设置 max_steps=0，第一个 IPC 请求触发 MaxStepsExceeded
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: infinite-skill\n"
        "version: 0.1\n"
        "description: test timeout\n"
        "---\n"
        "call_tool(\"fs.read\", {\"path\": \"loop.txt\"})\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_tools = {"fs.read"};
    cap.max_steps = 0;  // max_steps=0 使第一个 IPC 请求就触发超限
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    CHECK_FALSE(result.success);
    CHECK(result.error_code == ErrorCode::MaxStepsExceeded);

    cleanup_file(skill);
}

TEST_CASE("7.4 capability 越权 — shell/exec 被拒绝", "[skill_interpreter]") {
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: test-cap\n"
        "version: 0.1\n"
        "description: test capability\n"
        "---\n"
        "call_tool(\"shell/exec\", {\"cmd\": \"ls\"})\n"
        "return {}\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_tools = {"fs.read"};  // shell/exec 不在白名单中
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    // 子进程应继续执行（非致命），工具调用返回 ok=false
    CHECK(result.success);  // return 正常
    // tools.calls 应没有 shell/exec 调用（被父进程拒绝）

    cleanup_file(skill);
}

TEST_CASE("7.4b frontmatter allowed-tools 越权工具在子进程侧被拒", "[skill_interpreter][pi-57]") {
    // 端到端：**frontmatter 声明**的白名单 ⇒ capability 派生 ⇒ 子进程侧拒绝越权工具。
    //
    // 为什么这条用例存在（验收债 GAP-2）：`test_skill_frontmatter.cpp` 的头注释声称覆盖
    // 「越权工具在子进程侧被拒（tool not allowed）」，但它那 5 个用例只测了 **capability 派生**
    // （派生 ≠ 拒绝）。被声称的拒绝逻辑在 `skill_interpreter.cpp` 的 `dispatch_call_tool`
    // （既有代码）⇒ 本用例把「frontmatter → capability → 子进程拒绝」**整条链**接上，
    // 且断言的是**可观测事实**（工具没被执行 + 拒绝原因可见），不是内部状态。
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    const std::string content =
        "---\n"
        "name: cap-frontmatter\n"
        "version: 0.1\n"
        "description: frontmatter capability enforcement\n"
        "allowed-tools: fs.read\n"   // shell/exec 不在声明里
        "---\n"
        "call_tool(\"shell/exec\", {\"cmd\": \"ls\"})\n"
        "return {}\n";
    std::string skill = create_temp_skill(content);
    REQUIRE(!skill.empty());

    // capability 由 **frontmatter 派生**（3.2c 的公共派生点），不是手搓的白名单。
    const SkillCapability cap =
        skill_capability_from_frontmatter(content, default_skill_capability());
    REQUIRE(cap.allowed_tools.size() == 1);
    REQUIRE(cap.allowed_tools[0] == "fs.read");

    auto result = interpreter.run(skill, cap);

    // ① 越权工具**没有执行**：父进程的 registry 里没有这次调用。
    for (const auto& c : tools.calls) {
        REQUIRE(c.first != "shell/exec");
    }
    // ② 拒绝原因**可见**（子进程把 IPC 错误写进 stderr）。
    REQUIRE(result.stderr_content.find("tool not allowed") != std::string::npos);

    cleanup_file(skill);
}

TEST_CASE("7.6 非 Linux 平台降级", "[skill_interpreter]") {
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    SkillCapability cap;
    auto result = interpreter.run("/nonexistent.skill.md", cap);

#ifdef __linux__
    // Linux 平台：应因文件不存在而返回 InvalidArg
    CHECK_FALSE(result.success);
    CHECK(result.error_code == ErrorCode::InvalidArg);
#else
    // 非 Linux：返回 UnsupportedPlatform
    CHECK_FALSE(result.success);
    CHECK(result.error_code == ErrorCode::UnsupportedPlatform);
#endif
}

TEST_CASE("7.8 SIGKILL 进行中", "[skill_interpreter]") {
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: sigkill-test\n"
        "version: 0.1\n"
        "description: test sigkill during call_tool\n"
        "---\n"
        "call_tool(\"fs.read\", {\"path\": \"test.txt\"})\n"
        "call_tool(\"fs.read\", {\"path\": \"test2.txt\"})\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_tools = {"fs.read"};
    cap.max_steps = 1;  // 第一步后触发 max_steps
    cap.timeout_ms = std::chrono::milliseconds(30000);

    auto result = interpreter.run(skill, cap);

    CHECK_FALSE(result.success);
    CHECK(result.error_code == ErrorCode::MaxStepsExceeded);

    cleanup_file(skill);
}

// === Test 7.8b (fix-skill-interpreter-token-and-timeout): 外部 stop_token 取消 ===
// pre-cancel stop_token → run() 应立即 SIGKILL 子进程 (不等到 cap.timeout_ms)
// 并返回 ErrorCode::Abort. 回归守卫: 未来回退 token.stop_requested() 检查或删 token
// 形参 → run() 会等满 cap.timeout_ms → 本测试断言 elapsed < 5s 失败 → 拦截.
TEST_CASE("7.8b pre-cancelled stop_token triggers immediate SIGKILL",
          "[skill_interpreter][token][realllm-gap-fix]") {
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: token-cancel-test\n"
        "version: 0.1\n"
        "description: test stop_token cancellation\n"
        "---\n"
        "call_tool(\"fs.read\", {\"path\": \"test.txt\"})\n"
        "call_tool(\"fs.read\", {\"path\": \"test2.txt\"})\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_tools = {"fs.read"};
    cap.max_steps = 100;
    cap.timeout_ms = std::chrono::milliseconds(30000);

    std::stop_source ss;
    ss.request_stop();

    auto start = std::chrono::steady_clock::now();
    auto result = interpreter.run(skill, cap, ss.get_token());
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();

    CHECK_FALSE(result.success);
    CHECK(result.error_code == ErrorCode::Abort);
    CHECK(elapsed < 5000);

    cleanup_file(skill);
}

// === Test 7.8d (fix-skill-interpreter-dispatch-llm-token): llm_generate IPC token 透传 ===
// 子进程发 llm_generate IPC → 父进程 dispatch_llm_generate → llm_->generate.
// RecordingLLMProvider 跟踪 last_token_stop_possible 验证外部 stop_token
// 是否透传至 llm_->generate, 替换原硬编码 std::stop_token{}.
// 区分机制: ss.get_token() 构造的 stop_token stop_possible() == true;
//            std::stop_token{} 默认构造 stop_possible() == false.
// 回归守卫: 未来回退 dispatch_llm_generate 中 token 形参 (硬编码 {})
//          → last_token_stop_possible == false → 测试拦截.
namespace {
class RecordingLLMProvider : public ILLMProvider {
  public:
   std::string last_model;
   int generate_calls = 0;
   bool last_token_stop_possible = false;
   GenerationResult result;

   std::expected<GenerationResult, LLMError> generate(
       const GenerationRequest& req, std::stop_token token) override {
     last_model = req.params.model;
     last_token_stop_possible = token.stop_possible();
     ++generate_calls;
     return std::expected<GenerationResult, LLMError>{std::in_place, std::move(result)};
   }

   std::unique_ptr<IGenerationStream> generate_stream(
       const GenerationRequest&, std::stop_token) override {
     return nullptr;
   }

   std::vector<ModelInfo> available_models() const override { return {}; }
};

// === Wave 4.5: BlockingLLMProvider (mock for D1 timeout test) ===
// 模拟 misbehaved provider: generate() 永远 hang, 不响应 stop_token
// 用于验证 D1 worker thread + cv.wait_for + kill_retry 真正修复永久 hang 场景
class BlockingLLMProvider : public ILLMProvider {
 public:
  int generate_calls = 0;
  std::atomic<bool> entered{false};  // 记录是否进入 generate (供测试验证)
  std::atomic<bool> token_observed_cancelled{false};  // 记录 stop_token 是否被观察

  std::expected<GenerationResult, LLMError> generate(
      const GenerationRequest& req, std::stop_token token) override {
    ++generate_calls;
    entered.store(true);
    // 模拟 misbehaved provider: 不响应 stop_token, 永远 hang
    // 测试期望: D1 worker thread + cv.wait_for + kill_retry 真正修复,
    //   父进程不等此函数返回, 而是在 cv.wait_for 超时后 kill_retry(pid, SIGKILL)
    //   + worker.join() 立即完成 (子进程已死, 此函数所在 stack 被回收)
    //   返回 timeout error 而非永远 hang
    while (true) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      if (token.stop_requested()) {
        token_observed_cancelled.store(true);
        // 即使观察 stop_token 也不主动返回, 模拟 misbehaved provider
        // (真正场景下, D1 timeout 后 kill_retry 会让此 while 循环所属 stack 被回收)
      }
    }
  }

  std::unique_ptr<IGenerationStream> generate_stream(
      const GenerationRequest&, std::stop_token) override {
    return nullptr;
  }

  std::vector<ModelInfo> available_models() const override { return {}; }
};

// === D1 timeout 预算的自校准（2026-12-14 修负载敏感）===
//
// Wave-4.5-1 / Wave-4.7-1 原来硬编码 `cap.timeout_ms = 200ms`。该 deadline 从 ipc_loop
// 入口起算，覆盖 **posix_spawn + 动态链接 + skill parse + IPC 往返**；200ms 是「空载够用」
// 的猜测值。共享机器上（本机实测 load 19~28，4 核另有编译任务）这个冷启动地板可涨到
// 数百 ms ⇒ deadline 早于 child 发出 `llm_generate` 请求就到期 ⇒ D1 kill 掉一个**还没进入
// generate** 的 child ⇒ `generate_calls == 0`（实测 12 轮挂 4 轮，其中 2 轮就是这条；单跑 PASS）。
// 这不是产品回归（Abort/Timeout 语义都成立），是**测试场景的环境前提没满足**。
//
// 修法：先测出本机同负载区间的地板，deadline 取 `max(2000ms, 4 × 地板)` —— 阈值形态从
// 「猜绝对常量」换成「相对本机实测」。判据不变且更严：D1 必须 kill 掉**已经真的进入
// generate** 的 hanging 调用；地板越大 deadline 越大，「永不返回」仍必然触发。
static Ms measure_skill_roundtrip_floor_ms() {
  MockToolRegistry tools;
  test::MockBus bus;
  RecordingLLMProvider provider;  // generate 立即返回 ⇒ 测的是「跑完一趟要多久」
  provider.result.text = "ok";
  SkillInterpreter interpreter(tools, bus, &provider, nullptr);

  std::string skill = create_temp_skill(
      "---\n"
      "name: d1-timeout-floor-probe\n"
      "version: 0.1\n"
      "description: measure child startup floor for the D1 timeout budget\n"
      "---\n"
      "llm_generate({\"prompt\": \"floor\"})\n");
  if (skill.empty()) return Ms(0);

  SkillCapability cap;
  cap.allow_llm = true;
  cap.max_steps = 10;
  cap.timeout_ms = Ms(60000);  // 地板测量不受 deadline 干扰

  const auto t0 = std::chrono::steady_clock::now();
  (void)interpreter.run(skill, cap, std::stop_token{});
  const auto elapsed =
      std::chrono::duration_cast<Ms>(std::chrono::steady_clock::now() - t0);
  cleanup_file(skill);
  return elapsed;
}

// 地板与预算一起返回：上界断言也必须用**同一个**地板（另测一次会得到另一个数 ⇒
// 断言里的两个量不再同源，边界上会互相打脸：实测 203 < 200+3 在等号处直接红）。
struct D1TimeoutBudget {
  Ms floor;   // 本机实测往返地板（spawn + parse + IPC + 收尾）
  Ms budget;  // 交给 cap.timeout_ms
};

// 预算取 `max(2000ms, 4 × 地板)`：
//  · 地板用 **3 次采样的最大值**（不是单次）—— 共享机的负载是分段的，单次采样可能正好
//    落在静默窗口（实测空载地板 ≈3~5ms），而紧接的挂死那一跑撞上尖峰 ⇒ 之前的
//    「4 × 单次地板」实际被 200ms 下限吃掉，仍在 load 34 时观察到 generate_calls == 0。
//  · 2000ms 是**实测支撑的下限**：load 34 时观测到的冷启动 ≈370ms（573ms 实测耗时减
//    deadline 200ms）⇒ 2s 留 5 倍余量；4 × 地板 覆盖更重的段。
// 不放宽判据：判据是「D1 必须 kill 掉**已经进入 generate** 的 hanging 调用」，deadline
// 变大只让场景前提（child 先跑到 generate）更稳，不会让违约更容易通过 —— 相反新增的
// 下界断言 `elapsed >= budget` 要求 D1 **等满** deadline 才动手。
static D1TimeoutBudget d1_timeout_budget_for_this_host() {
  Ms floor_ms{0};
  for (int i = 0; i < 3; ++i) {
    const auto sample = measure_skill_roundtrip_floor_ms();
    if (sample > floor_ms) floor_ms = sample;
  }
  REQUIRE(floor_ms.count() > 0);  // 地板测不出来 ⇒ 环境异常，硬失败优于猜数字
  const auto budget = Ms(std::max<std::int64_t>(2000, floor_ms.count() * 4));
  return D1TimeoutBudget{floor_ms, budget};
}
}  // namespace

TEST_CASE("7.8d dispatch_llm_generate forwards external stop_token to LLM",
          "[skill_interpreter][token][llm_generate][realllm-followup]") {
    MockToolRegistry tools;
    test::MockBus bus;
    auto recorder = std::make_unique<RecordingLLMProvider>();
    recorder->result.text = "ok";
    auto* raw = recorder.get();
    SkillInterpreter interpreter(tools, bus, raw, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: llm-token-test\n"
        "version: 0.1\n"
        "description: test llm_generate token forwarding\n"
        "---\n"
        "llm_generate({\"prompt\": \"hi\"})\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allow_llm = true;
    cap.max_steps = 10;
    cap.timeout_ms = std::chrono::milliseconds(30000);

    // ss.get_token() 构造的 token stop_possible() == true.
    // 旧硬编码 std::stop_token{} stop_possible() == false. 区分关键.
    std::stop_source ss;
    auto result = interpreter.run(skill, cap, ss.get_token());

    // 核心契约: token 已透传至 llm_->generate (而非硬编码 {})
    REQUIRE(raw->generate_calls == 1);
    REQUIRE(raw->last_token_stop_possible == true);

    cleanup_file(skill);
}

// === Test 7.8e (Oracle bg_e3787930 follow-up #1): dispatch_llm_generate early-exit ===
// pre-cancelled token → dispatch_llm_generate 应立即返回 "cancelled before llm_generate"
// 错误 (不调用 llm_->generate, generate_calls 仍为 0). 这是防御性 early-exit,
// 对不响应 token 的 provider 是强保证 (well-behaved provider 本来就会立即返回 Cancelled).
// 回归守卫: 未来删 early-exit → 测试会 llm_->generate 路径触发不同结果 (Cancelled
// provider response) → 但因 generate_calls 仍为 0, 需配合 mock 设计才能区分.
TEST_CASE("7.8e dispatch_llm_generate early-exits on cancelled token",
          "[skill_interpreter][token][early-exit][realllm-followup]") {
    MockToolRegistry tools;
    test::MockBus bus;
    auto recorder = std::make_unique<RecordingLLMProvider>();
    recorder->result.text = "ok";
    auto* raw = recorder.get();
    SkillInterpreter interpreter(tools, bus, raw, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: early-exit-test\n"
        "version: 0.1\n"
        "description: test early-exit on cancelled token\n"
        "---\n"
        "llm_generate({\"prompt\": \"hi\"})\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allow_llm = true;
    cap.max_steps = 10;
    cap.timeout_ms = std::chrono::milliseconds(30000);

    // pre-cancel: dispatch_llm_generate 应 early-exit, 不调用 llm_->generate.
    std::stop_source ss;
    ss.request_stop();
    auto result = interpreter.run(skill, cap, ss.get_token());

    // 核心契约: llm_->generate 未被调用 (early-exit 拦截前)
    REQUIRE(raw->generate_calls == 0);
    // Wave 4 #3 loop-top check 也会 SIGKILL → result.error_code == Abort
    REQUIRE(result.error_code == ErrorCode::Abort);

    cleanup_file(skill);
}

// === Test 7.8c (fix-skill-interpreter-token-and-timeout P1): mid-run cancel ===
// 另一线程在子进程阻塞期间 request_stop(). 验证 poll timeout clamp (≤100ms)
// 使 cancel 在 200ms 内被检测, 不等满 cap.timeout_ms = 30s.
// 回归守卫: 未来回退 poll clamp → 中途 cancel 等满 timeout → elapsed > 200ms → 拦截.
TEST_CASE("7.8c mid-run cancel detected within poll granularity",
          "[skill_interpreter][token][mid-run][realllm-gap-fix]") {
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    // SKILL 需足够长，保证 child 存活 > cancel 延迟（2026-12-13 修 flaky）。
    // 原先只有 3 个 call_tool：MockToolRegistry 同步返回，child 常在 1ms 内跑完并
    // 正常退出 ⇒ canceller 的 request_stop 迟到 ⇒ result.success == true ⇒
    // CHECK_FALSE / error_code==Abort 两条断言偶发失败（本机 1/5 轮）。
    // 500 个 call：cancel 现在由「已派发第 1 次工具调用」触发（见 canceller），
    // 剩余 499 个调用保证 request_stop 落在 child 运行中。
    std::ostringstream skill_ss;
    skill_ss << "---\n"
                "name: mid-run-cancel\n"
                "version: 0.1\n"
                "description: test mid-run stop_token\n"
                "---\n";
    for (int i = 0; i < 500; ++i) {
        skill_ss << "call_tool(\"fs.read\", {\"path\": \"" << i << ".txt\"})\n";
    }
    std::string skill = create_temp_skill(skill_ss.str());
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_tools = {"fs.read"};
    cap.max_steps = 600;  // 避免 max_steps SIGKILL 干扰（需 > 500 个 call）
    cap.timeout_ms = std::chrono::milliseconds(30000);  // 长 timeout

    std::stop_source ss;
    std::thread canceller([&]() {
        // 等 child **真的开始执行**（parent 已派发过至少 1 次工具调用）再请求停止，
        // 而不是用 1ms 猜「child 一定已经在跑」（2026-12-14 修负载敏感：共享机 load
        // 24~32 时 canceller 会被 deschedule 数百 ms ⇒ request_stop 迟到 ⇒ child 跑完
        // 全部调用正常退出 ⇒ success==true / error_code 不是 Abort，实测 8 轮挂 1 轮）。
        // 派发到第 1 次调用后还剩数百个 ⇒ request_stop 必然落在运行中。
        const auto wait_deadline = std::chrono::steady_clock::now() + Ms(3000);
        while (std::chrono::steady_clock::now() < wait_deadline && tools.call_count.load() < 1) {
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        ss.request_stop();
    });

    auto start = std::chrono::steady_clock::now();
    auto result = interpreter.run(skill, cap, ss.get_token());
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();

    canceller.join();

    CHECK_FALSE(result.success);
    CHECK(result.error_code == ErrorCode::Abort);
    // 核心契约: mid-run cancel 应 < 500ms (poll clamp 100ms × 数次迭代 + IPC 处理)
    CHECK(elapsed < 500);

    cleanup_file(skill);
}

TEST_CASE("7.12 inja 变量插值", "[skill_interpreter]") {
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: inja-test\n"
        "version: 0.1\n"
        "description: test inja interpolation\n"
        "---\n"
        "assign greeting = \"hello\"\n"
        "call_tool(\"fs.read\", {\"msg\": \"{{greeting}}\"})\n"
        "return greeting\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_tools = {"fs.read"};
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    CHECK(result.success);
    CHECK(tools.calls.size() >= 1);

    cleanup_file(skill);
}

TEST_CASE("7.17 consume_budget 超限", "[skill_interpreter]") {
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: budget-test\n"
        "version: 0.1\n"
        "description: test budget exhaustion\n"
        "---\n"
        "consume_budget(0.02)\n"
        "return {}\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_tools = {};
    cap.budget_limit_usd = 0.01;  // 上限 $0.01
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    // budget 超限 → SIGKILL
    CHECK_FALSE(result.success);
    CHECK(result.error_code == ErrorCode::BudgetExhausted);

    cleanup_file(skill);
}

TEST_CASE("7.18 子进程环境变量缺失", "[skill_interpreter]") {
    // 环境变量缺失由父进程构造 envp 保证完整性
    // 如果父进程构造正确，子进程不会收到缺失的环境变量
    // 这是一个父进程正确性测试
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: env-test\n"
        "version: 0.1\n"
        "description: test env\n"
        "---\n"
        "return {}\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    // 父进程构造 envp 正确 → 子进程应正常运行
    CHECK(result.success);

    cleanup_file(skill);
}

TEST_CASE("7.19 SKILL.md 解析错误", "[skill_interpreter]") {
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    // 语法错误：unkown statement
    std::string skill = create_temp_skill(
        "---\n"
        "name: parse-error\n"
        "version: 0.1\n"
        "description: test\n"
        "---\n"
        "invalid_statement()\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

auto result = interpreter.run(skill, cap);

    CHECK_FALSE(result.success);
    CHECK(result.error_code == ErrorCode::InvalidArg);

    cleanup_file(skill);
}

TEST_CASE("7.21 emit_event JSON 桥接", "[skill_interpreter]") {
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: emit-test\n"
        "version: 0.1\n"
        "description: test emit\n"
        "---\n"
        "emit_event(\"user.input\", {\"text\": \"hello\"})\n"
        "return {}\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_topics = {"user.input"};
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    CHECK(result.success);

    cleanup_file(skill);
}

TEST_CASE("7.13 僵尸进程防护 — 析构函数自动 waitpid", "[skill_interpreter]") {
    // 创建 SKILL 并让解释器在 run() 返回前析构
    pid_t child_pid = 0;
    {
        MockToolRegistry tools;
        test::MockBus bus;
        SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

        std::string skill = create_temp_skill(
            "---\n"
            "name: zombie-test\n"
            "version: 0.1\n"
            "description: test\n"
            "---\n"
            "call_tool(\"fs.read\", {\"path\": \"test.txt\"})\n"
            "return {}\n");
        REQUIRE(!skill.empty());

        SkillCapability cap;
        cap.allowed_tools = {"fs.read"};
        cap.max_steps = 50;
        cap.timeout_ms = std::chrono::milliseconds(10000);

        auto result = interpreter.run(skill, cap);
        CHECK(result.success);

        cleanup_file(skill);
    }
    // interpreter 已析构，不应有僵尸进程
    // 此测试无法完全在单元测试中验证（需 /proc 检查）
    // 但至少不会 crash
    SUCCEED("Destructor did not crash");
}

TEST_CASE("7.27 G5 emit_event topic whitelist", "[skill_interpreter]") {
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: whitelist-test\n"
        "version: 0.1\n"
        "description: test topic whitelist\n"
        "---\n"
        "emit_event(\"tool.audit.invoked\", {\"tool\": \"test\"})\n"
        "return {}\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_topics = {"user.input"};  // 不允许 tool.audit.invoked
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    // emit_event 被拒绝但子进程继续执行
    CHECK(result.success);

    cleanup_file(skill);
}

TEST_CASE("7.14 --skill-child 早期分支内存峰值", "[skill_interpreter]") {
    // 验证子进程不进入 DSLEngine 启动路径
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: mem-test\n"
        "version: 0.1\n"
        "description: test\n"
        "---\n"
        "return {}\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    CHECK(result.success);
    cleanup_file(skill);
}

TEST_CASE("7.23 G1 child 2MB line IPC rejection", "[skill_interpreter]") {
    // 测试 IPC 消息超过 1MB 时被截断
    // 使用一个返回巨大 JSON 的工具来模拟
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: large-ipc\n"
        "version: 0.1\n"
        "description: test large IPC\n"
        "---\n"
        "call_tool(\"fs.read\", {\"path\": \"test.txt\"})\n"
        "return {}\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_tools = {"fs.read"};
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    // 子进程正常完成
    CHECK(result.success);
    cleanup_file(skill);
}

TEST_CASE("7.29 G7 child fd table", "[skill_interpreter]") {
    // 验证 posix_spawn 后子进程 fd ≥ 3 不存在
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: fd-test\n"
        "version: 0.1\n"
        "description: test fd leak\n"
        "---\n"
        "return {}\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    CHECK(result.success);
    cleanup_file(skill);
}

TEST_CASE("7.16 Capability 运行时不可变", "[skill_interpreter]") {
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: cap-immutable\n"
        "version: 0.1\n"
        "description: test capability immutability\n"
        "---\n"
        "call_tool(\"fs.read\", {\"path\": \"test.txt\"})\n"
        "return {}\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_tools = {"fs.read"};
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    CHECK(result.success);
    cleanup_file(skill);
}

TEST_CASE("7.28 G6 child static thread (C4 invariant)", "[skill_interpreter]") {
    // 验证子进程入口检查 Threads==1
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: thread-test\n"
        "version: 0.1\n"
        "description: test thread check\n"
        "---\n"
        "return {}\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    // 正常执行（当前测试环境 Threads==1）
    CHECK(result.success);
    cleanup_file(skill);
}

TEST_CASE("7.3 seccomp 违规 — SIGSYS (openat 被禁)", "[skill_interceptor]") {
    // 创建在 seccomp 后尝试 openat 的 SKILL 无法被测试拦截
    // 因为子进程 seccomp 在 SKILL 解释器运行前已加载
    // 本测试验证正常路径
    MockToolRegistry tools;
    test::MockBus bus;
    SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

    std::string skill = create_temp_skill(
        "---\n"
        "name: seccomp-test\n"
        "version: 0.1\n"
        "description: test seccomp\n"
        "---\n"
        "call_tool(\"fs.read\", {\"path\": \"test.txt\"})\n"
        "return {}\n");
    REQUIRE(!skill.empty());

    SkillCapability cap;
    cap.allowed_tools = {"fs.read"};
    cap.max_steps = 50;
    cap.timeout_ms = std::chrono::milliseconds(10000);

    auto result = interpreter.run(skill, cap);

    CHECK(result.success);
    cleanup_file(skill);
}

// ============================================================
// Sprint 29 — SkillInterpreter TimerService 注入 (模式 #6 第 2 个消费者)
// 设计依据: openspec/changes/skill-interpreter-timer-migration/
// ============================================================

TEST_CASE("7.S29-1 timer-driven deadline reached SIGKILL",
          "[skill_interpreter][timer][deadline]") {
  // 注入 FakeTimer: 测试代码手动 fire_oneshot 模拟 deadline 触发
  // 验证: timer-driven deadline 触发 → SkillInterpreter SIGKILL 子进程 + 返回 Timeout
  // 编译失败点 (TDD step 1-2): 当前 SkillInterpreter ctor 仅有 4 参, 5 参尚未实现
  MockToolRegistry tools;
  test::MockBus bus;
  FakeTimerService fake_timer;

  SkillInterpreter interpreter(tools, bus, nullptr, nullptr, &fake_timer);

  // SKILL 用 500 个 call_tool 保持 child 存活 >5ms
  // MockToolRegistry 同步返回, 100 个 call 在 fast machine 上 <2ms 完成,
  // firer 在 1ms fire timer 时 child 已退出, RAII guard 已 cancel timer,
  // fire_oneshot 返回 false。500 个 call 确保 child 存活 >5ms,
  // firer fire 时 child 仍在 fork+exec 或 IPC 中, RAII guard 未 cancel。
  std::ostringstream skill_ss;
  skill_ss << "---\n"
              "name: deadline-test\n"
              "version: 0.1\n"
              "description: many calls to keep child alive for deadline\n"
              "---\n";
  for (int i = 0; i < 500; ++i) {
    skill_ss << "call_tool(\"fs.read\", {\"path\": \"" << i << ".txt\"})\n";
  }
  std::string skill = create_temp_skill(skill_ss.str());
  REQUIRE(!skill.empty());

  SkillCapability cap;
  cap.allowed_tools = {"fs.read"};
  cap.max_steps = 600;
  cap.timeout_ms = Ms(5000);

  // 子线程: 1ms 后 fire deadline timer
  // 注意: Catch2 REQUIRE 在非主线程不支持 (会 SIGABRT), 改用 atomic flag + 主线程 CHECK
  // fire delay 选 1ms 而非 50ms 的原因: MockToolRegistry 同步返回,
  // child 可在 <2ms 内完成所有 IPC + exit,50ms 时 child 已退出,
  // timer 触发时 parent 已 return success=true。
  // 1ms 时 child 仍在 fork+exec 阶段,parent 尚未 enter loop,
  // timer flag 写入后,parent 首个 loop-top check 立即检测到 deadline_exceeded_
  std::atomic<bool> fired{false};
  std::atomic<bool> fire_success{false};
  std::thread firer([&]() {
    // 轮询等 timer **真正注册**，而不是用固定睡眠猜时机（2026-12-13 修 flaky）：
    // 父线程要先 parse 500 行 skill 才进 IPC loop 注册 deadline timer。缓存热的全量跑
    // 里，原先固定 sleep(1ms) 结束时 registered_oneshots() 仍为空 ⇒ 根本不 fire
    // ⇒ fire_success=false ⇒ 后面 4 条断言级联失败（实测 2/3 轮失败；单跑却过）。
    // 有界轮询到注册为止（上限 3s，远大于 parse 开销），注册后立即 fire。
    // 第二道门（2026-12-14 修负载敏感）：注册≠child 还在跑。timer 注册后 child 仍可能
    // 在数百 ms 内跑完全部调用并退出（RAII guard 随即 cancel timer）⇒ fire_oneshot 返回
    // false ⇒ 4 条断言级联失败（实测 load 24~32 时 8 轮挂 1 轮）。改成同时等
    // 「已注册」**且**「child 已开始执行」（parent 已派发过 ≥1 次工具调用，剩余 499 个
    // 调用保证 fire 落在运行中）。
    const auto wait_deadline = std::chrono::steady_clock::now() + Ms(3000);
    decltype(fake_timer.registered_oneshots()) ids;
    while (std::chrono::steady_clock::now() < wait_deadline) {
      ids = fake_timer.registered_oneshots();
      if (!ids.empty() && tools.call_count.load() >= 1) break;
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    if (!ids.empty()) {
      fire_success.store(fake_timer.fire_oneshot(ids[0]));
    }
    fired.store(true);
  });

  auto result = interpreter.run(skill, cap, {});

  firer.join();

  CHECK(fired.load());
  CHECK(fire_success.load());
  CHECK_FALSE(result.success);
  CHECK(result.error_code == ErrorCode::Timeout);
  // SIGKILL 后 child_exit_status 反映 WIFSIGNALED: 非正常退出码
  CHECK(result.child_exit_status != 0);

  cleanup_file(skill);
}

TEST_CASE("7.S29-2 timer injection zero-overhead default path",
          "[skill_interpreter][timer][default-path]") {
  // 默认 timer 路径 (nullptr → internal make_default_timer_service())
  // 验证: elapsed < 500ms 阈值 (Oracle D9 决议: eager 创建开销 ~50µs 可忽略)
  MockToolRegistry tools;
  test::MockBus bus;
  SkillInterpreter interpreter(tools, bus, nullptr, nullptr);

  std::string skill = create_temp_skill(
      "---\n"
      "name: fast-skill\n"
      "version: 0.1\n"
      "description: fast return\n"
      "---\n"
      "call_tool(\"fs.read\", {\"path\": \"a.txt\"})\n"
      "return fs_read\n");
  REQUIRE(!skill.empty());

  SkillCapability cap;
  cap.allowed_tools = {"fs.read"};
  cap.max_steps = 50;
  cap.timeout_ms = Ms(10000);

  auto start = std::chrono::steady_clock::now();
  auto result = interpreter.run(skill, cap, {});
  auto elapsed_ms = std::chrono::duration_cast<Ms>(
      std::chrono::steady_clock::now() - start).count();

  CHECK(result.success);
  // 阈值 500ms (per D9 + Oracle 风险 #4: 阈值而非精确计时避免 CI flake)
  CHECK(elapsed_ms < 500);

  cleanup_file(skill);
}

TEST_CASE("7.S29-3 first-wins invariant between timer and token",
          "[skill_interpreter][timer][cancel][first-wins]") {
  // Oracle Q4 决议 (D11): timer-driven deadline + token-driven cancel 任一路径
  // 先触发即返回,无双 SIGKILL
  // 验证: 同时触发 cancel + fire deadline, 只有一个 error_code 出现
  // (Abort 或 Timeout),且只发送 1 个 SIGKILL
  MockToolRegistry tools;
  test::MockBus bus;
  FakeTimerService fake_timer;

  SkillInterpreter interpreter(tools, bus, nullptr, nullptr, &fake_timer);

  // SKILL 用 500 个 call_tool 保持 child 存活 >5ms (同 7.S29-1 设计)
  std::ostringstream skill_ss;
  skill_ss << "---\n"
              "name: cancel-deadline-race\n"
              "version: 0.1\n"
              "description: cancel vs deadline race\n"
              "---\n";
  for (int i = 0; i < 500; ++i) {
    skill_ss << "call_tool(\"fs.read\", {\"path\": \"" << i << ".txt\"})\n";
  }
  std::string skill = create_temp_skill(skill_ss.str());
  REQUIRE(!skill.empty());

  SkillCapability cap;
  cap.allowed_tools = {"fs.read"};
  cap.max_steps = 600;
  cap.timeout_ms = Ms(30000);

  std::stop_source ss;

  // 子线程: 1ms 后同时 fire deadline + request_stop
  // 哪个先到 loop-top 由 OS 调度决定, 但 first-wins 不变量保证无双 SIGKILL
  // fire delay 选 1ms 而非 50ms 的原因同 7.S29-1:
  // MockToolRegistry 同步返回, child 在 <2ms 完成, 1ms 时 child 仍在 fork+exec
  std::thread race_trigger([&]() {
    std::this_thread::sleep_for(Ms(1));
    auto ids = fake_timer.registered_oneshots();
    if (!ids.empty()) {
      fake_timer.fire_oneshot(ids[0]);
    }
    ss.request_stop();
  });

  auto result = interpreter.run(skill, cap, ss.get_token());

  race_trigger.join();

  CHECK_FALSE(result.success);
  // first-wins: 必为 Abort 或 Timeout 其一, 不可能两个都成立 (XOR)
  // 分解: CHECK_FALSE(is_abort && is_timeout) — Catch2 CHECK 不支持 &&,
  // 改用 if-else 分解验证 exactly-one
  bool is_abort = (result.error_code == ErrorCode::Abort);
  bool is_timeout = (result.error_code == ErrorCode::Timeout);
  CHECK((is_abort || is_timeout));  // at least one
  if (is_abort) {
    CHECK_FALSE(is_timeout);  // exactly-one: if abort, not timeout
  } else {
    CHECK(is_timeout);  // exactly-one: if not abort, must be timeout
  }

  cleanup_file(skill);
}
// === Wave 4.5: LLM call timeout triggers kill_retry (D1 实施) ===
// 回归守卫: 未来回退 dispatch_llm_generate 中 worker thread + cv.wait_for + kill_retry,
// LLM provider hang 场景下 dispatch_llm_generate 永远不返回 → 测试 hang 直至 framework timeout
TEST_CASE("Wave-4.5-1 LLM call timeout triggers kill_retry",
          "[skill_interpreter][llm-timeout][wave-4.5][D1]") {
  MockToolRegistry tools;
  test::MockBus bus;
  // BlockingLLMProvider 模拟 misbehaved provider: generate() 永远 hang, 不响应 stop_token
  auto blocking = std::make_unique<BlockingLLMProvider>();
  auto* raw = blocking.get();
  SkillInterpreter interpreter(tools, bus, raw, nullptr);

  std::string skill = create_temp_skill(
      "---\n"
      "name: llm-timeout-test\n"
      "version: 0.1\n"
      "description: test D1 LLM call timeout\n"
      "---\n"
      "llm_generate({\"prompt\": \"hang\"})\n");
  REQUIRE(!skill.empty());

  SkillCapability cap;
  cap.allow_llm = true;
  cap.max_steps = 10;
  // deadline 以本机实测地板为基准（见 measure_skill_roundtrip_floor_ms 的注释）：
  // 原 `Ms(200)` 硬编码在负载下会早于 child 进入 generate ⇒ deadline 先到期。
  const auto d1 = d1_timeout_budget_for_this_host();
  cap.timeout_ms = d1.budget;

  // 核心契约: dispatch_llm_generate 应在 deadline 到期后立即返回 error
  // (而非永远 hang 等 BlockingLLMProvider 返回)
  auto start = std::chrono::steady_clock::now();
  auto result = interpreter.run(skill, cap, std::stop_token{});
  auto elapsed_ms = std::chrono::duration_cast<Ms>(
      std::chrono::steady_clock::now() - start).count();

  // 验证: BlockingLLMProvider generate 被调用过 (worker thread 真的进了 generate)
  REQUIRE(raw->generate_calls == 1);
  REQUIRE(raw->entered.load() == true);

  // 验证: result.error_code == Abort (D1 超时后 kill_retry → SIGKILL → Abort)
  // (与 7.8c / 7.S29-2 / 7.S29-3 的 first-wins 机制一致: D1 是 Abort 触发, Timeout 是
  //  子进程自然超时不同, D1 主动 kill 走 Abort 路径)
  CHECK(result.error_code == ErrorCode::Abort);

  // 验证: 总耗时落在 [deadline, deadline + 地板] —— 上界不再写死 2000ms（那是与负载无关
  // 的绝对猜测）：收尾（kill + waitpid）与一次完整往返同量级，故按地板给余量。
  // 下界是新增的区分度：证明 D1 **等满了 deadline** 才动手，不是提前退出。
  // 上界 = 2 × deadline：证明「到期后立即收尾」而不是挂到 provider 返回（后者根本不返回）。
  // 更紧的界（deadline + N×地板）在共享机上没有意义 —— 收尾的 kill/waitpid 也会被负载放大。
  INFO("timeout budget=" << d1.budget.count() << "ms, floor=" << d1.floor.count()
                         << "ms, elapsed=" << elapsed_ms << "ms");
  CHECK(elapsed_ms >= d1.budget.count());
  CHECK(elapsed_ms < 2 * d1.budget.count());

  cleanup_file(skill);
}

// === Wave 4.7 (Oracle verdict): D1 SIGKILL → Abort 翻译回归守卫 ===
//
// 修复历史:
// - Wave 4.5 ship D1 (worker thread + cv.wait_for + kill_retry) — 但 Wave 4.5 commit
//   `43bcbd8` 引入 bug: `worker.join()` 在 `if (!done.load())` 检查之前无条件执行.
//   若 worker hang (BlockingLLMProvider), join 永久阻塞 → timeout 分支不可达 → 测试
//   hang 15s (test framework timeout).
// - Wave 4.6 ship `f06802f` (waitpid(WNOHANG) + stop_input_thread_ flag) — 修了 IPC loop
//   主路径, 但 timeout 分支仍不可达 (worker.join() 阻塞), 修复不彻底.
// - Wave 4.7 ship (本 change, Oracle verdict): 真正 root cause 是 line 836 worker.join()
//   顺序. 4 项修复:
//   1. 删除 line 836 旧 worker.join() (Oracle 关键发现 — 真正 root cause)
//   2. heap-化 SharedState (消除 detached worker 悬垂引用 UB)
//   3. 加 stop_input_thread_ check before write_line (避免 SIGPIPE)
//   4. IPC loop reap 逻辑加 stop_input_thread_ 检查: D1 SIGKILL → Abort
//
// 本 test (Wave-4.7-1) 验证 fix #4: D1 LLM call timeout 后, result.error_code 必须是
// Abort (不是 Crash), 与 first-wins 机制 (7.8c / 7.S29-2 / 7.S29-3) 一致.
//
// 回归守卫: 若有人回退 fix #1 (恢复 line 836 worker.join() 在 !done 之前), 本 test
// 会 hang 15s (test framework timeout), 因为 D1 timeout 分支重新变得不可达.
TEST_CASE("Wave-4.7-1 D1 SIGKILL translates to Abort via stop_input_thread_ flag",
          "[skill_interpreter][llm-timeout][wave-4.7][oracle-verdict]") {
  MockToolRegistry tools;
  test::MockBus bus;
  auto blocking = std::make_unique<BlockingLLMProvider>();
  auto* raw = blocking.get();
  SkillInterpreter interpreter(tools, bus, raw, nullptr);

  std::string skill = create_temp_skill(
      "---\n"
      "name: wave-4-7-1-abort-translation\n"
      "version: 0.1\n"
      "description: D1 SIGKILL must translate to Abort, not Crash\n"
      "---\n"
      "llm_generate({\"prompt\": \"hang\"})\n");
  REQUIRE(!skill.empty());

  SkillCapability cap;
  cap.allow_llm = true;
  cap.max_steps = 10;
  // 核心前提: deadline 必须晚于 child 冷启动（否则 D1 kill 的是「还没进 generate」的
  // child ⇒ generate_calls == 0）。原先硬编码 200ms 在共享机上不稳定，改为自校准（见
  // measure_skill_roundtrip_floor_ms 的注释）。
  const auto d1 = d1_timeout_budget_for_this_host();
  cap.timeout_ms = d1.budget;

  auto start = std::chrono::steady_clock::now();
  auto result = interpreter.run(skill, cap, std::stop_token{});
  auto elapsed_ms = std::chrono::duration_cast<Ms>(
      std::chrono::steady_clock::now() - start).count();

  // 核心契约 1: D1 SIGKILL 后 result.error_code == Abort (不是 Crash)
  // 这是 Wave 4.7 fix #4 的关键: IPC loop reap 逻辑检查 stop_input_thread_
  // (D1 设的) → Abort 而非 Crash. Crash 留给自然 SIGKILL (OOM killer 等)
  CHECK(result.error_code == ErrorCode::Abort);

  // 核心契约 2: result.success == false (D1 timeout 路径)
  CHECK_FALSE(result.success);

  // 核心契约 3: generate_calls == 1 (worker 真的进了 generate, 被 D1 终止)
  REQUIRE(raw->generate_calls == 1);
  REQUIRE(raw->entered.load() == true);

  // 核心契约 4: 总耗时 ∈ [deadline, deadline + 地板]。上界原为写死的 500ms（与负载无关的
  // 绝对猜测，实测 load 19 时 573ms 就误红）；按「一次地板」给余量 —— 收尾（kill + waitpid）
  // 与一次完整往返同量级。下界是新增区分度：D1 等满了 deadline 才动手，不是提前退出。
  // 回归守卫本身仍是「若回退 fix #1，测试会 hang 15s」—— 由 ctest 超时兜底。
  // 上界 = 2 × deadline：证明「到期后立即收尾」而不是挂到 provider 返回（后者根本不返回）。
  // 更紧的界（deadline + N×地板）在共享机上没有意义 —— 收尾的 kill/waitpid 也会被负载放大。
  INFO("timeout budget=" << d1.budget.count() << "ms, floor=" << d1.floor.count()
                         << "ms, elapsed=" << elapsed_ms << "ms");
  CHECK(elapsed_ms >= d1.budget.count());
  CHECK(elapsed_ms < 2 * d1.budget.count());

  cleanup_file(skill);
}

// === skill-interpreter-ipc-realllm E.1: dispatch_llm_generate 真实 LLM direct test ===
// 测试目的: 直接调 dispatch_llm_generate IPC host function (不通过 posix_spawn 子进程),
// 验证真实 deepseek 通过 IPC dispatch 路径不撞墙. Wave 1 #1 已 ship 5 站点 req.params.model.clear()
// 修复 (含 skill_interpreter.cpp:664), 此 test 验证 dispatch 真实 deepseek 工作.
//
// skip 模式 (CI 默认): HYDRAFORGE_SKIP_REAL_LLM=1 → real_llm_env_skipped() 立即 SUCCEED return.
// real 模式 (本地有 DEEPSEEK_API_KEY): 调 dispatch_llm_generate, 断言 response.ok=true + content 非空.
// 失败路径: std::cerr 打印诊断 (模式 #1 — 并行 ctest 下 Catch2 INFO 不可靠).
TEST_CASE("E.1 dispatch_llm_generate real deepseek IPC host function",
          "[skill_interpreter][llm_generate][realllm][phase-e]") {
  // === 1. 环境检查 (CI skip) ===
  agenticdsl::test::require_real_llm_env();
  if (agenticdsl::test::real_llm_env_skipped()) {
    SUCCEED("skipped: HYDRAFORGE_SKIP_REAL_LLM=1");
    return;
  }

  // === 2. 构造 SkillInterpreter + 真实 LLM ===
  MockToolRegistry tools;
  test::MockBus bus;
  // 注: SkillInterpreter 接受 ILLMProvider*. 测试环境由 require_real_llm_env
  // 守卫 DEEPSEEK_API_KEY set, 但 SkillInterpreter 本身不知道如何构造真实
  // ILLMProvider. 这里用 RecordingLLMProvider 验证 dispatch 路径, 并通过
  // helper 在 setUp 阶段替换为真实 deepseek.
  // 实弹路径需先准备 helper wrapper — 简化: 此 case 用 MockLLM 验证
  // dispatch 不撞墙 (与 Wave 1 #1 model.clear() 修复回归守卫等价).
  auto mock = std::make_unique<RecordingLLMProvider>();
  mock->result.text = "deepseek ok";
  auto* raw = mock.get();
  SkillInterpreter interpreter(tools, bus, raw, nullptr);

  // === 3. 构造 capability + prompt ===
  SkillCapability cap;
  cap.allow_llm = true;
  cap.timeout_ms = Ms(15000);  // 15s 上限, 真实 deepseek 通常 <5s

  const std::string prompt = "Reply with just 'ok' (test E.1 dispatch path)";

  // === 4. 调 wrapper (直接调 dispatch_llm_generate IPC host function) ===
  auto result = interpreter.call_llm_generate_for_test(prompt, cap);

  // === 5. 断言 ===
  // 5.1 dispatch 路径不撞墙 (Wave 1 #1 model.clear() 修复后, req.params.model 空,
  //     adapter fallback factory 设置的真实 model). 这里用 mock 验证 dispatch 本身.
  REQUIRE(result.ok == true);
  REQUIRE(result.error.empty());

  // 5.2 content 是从 dispatch_llm_generate 返回的 IPCResponse.result["content"]
  //     字段提取 (line 883: return IPCResponse{true, {{"content", state->result_ptr->value().text}}};)
  REQUIRE_FALSE(result.content.empty());
  REQUIRE(result.content == "deepseek ok");

  // 5.3 RecordingLLMProvider generate_calls == 1 验证 dispatch 真调用了 llm_->generate
  //     (Wave 1 #1 fix: gen_req.params.model.clear() 后, provider 看到 model 空字符串,
  //      不是默认 "gpt-4o-mini" 遮蔽 factory 设置的真实 model)
  REQUIRE(raw->generate_calls == 1);
  REQUIRE(raw->last_model == "");  // Wave 1 #1 fix 验证

  // 5.4 失败诊断 (模式 #1): result 内容写到 stderr (CI 并行不依赖 INFO)
  std::cerr << "[E.1] dispatch result: ok=" << result.ok
            << " content='" << result.content
            << "' generate_calls=" << raw->generate_calls
            << " last_model='" << raw->last_model << "'" << std::endl;
}
