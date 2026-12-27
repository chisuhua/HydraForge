// tests/test_harness_token_streaming.cpp
// 功能描述：`coding-agent-harness-token-streaming` —— harness turn loop 的 token 级流式出口
//   AC-1 mock 流式 provider：首 delta 到达 < 整轮响应时间 30%
//   AC-2 非流式 provider（仅 generate）⇒ 不产生 `harness.token.delta` 事件（行为逐字不变）
//   AC-3 stop_token 取消：中断在途流式读取（不再跑完全部 chunk）
//   AC-4 delta 累加 == 全文；CJK 分片不乱码
//
// 设计依据：.rddf/improvements/coding-agent-harness-token-streaming.md
//          + docs/adr/adr-0068-event-emission-contract.md 附录 A（`harness.token.delta`）
// 最后修改日期：2026-12-16
#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/llm/mock_provider.h>
#include <common/llm/turn_provider_adapter.h>
#include <common/tools/registry.h>
#include <core/session_manager.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace hydraforge::pdk;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

class TempDir {
 public:
  TempDir() {
    static std::atomic<int> counter{0};
    path_ = fs::temp_directory_path() /
            ("hf_tokstream_" + std::to_string(counter.fetch_add(1)) + "_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(path_);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path_, ec);
  }
  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

/// 流式 provider：逐 chunk 回调 on_delta（可带 per-chunk 延迟），记录每次回调的时刻。
class StreamingTurnProvider : public agenticdsl::ITurnProvider {
 public:
  StreamingTurnProvider(std::vector<std::string> chunks,
                        std::chrono::milliseconds delay,
                        std::vector<Clock::time_point>* times = nullptr)
      : chunks_(std::move(chunks)), delay_(delay), times_(times) {}

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                    std::stop_token) override {
    generate_calls.fetch_add(1);
    agenticdsl::TurnResponse r;
    r.ok = true;
    r.text = "fallback-should-not-be-called";
    return r;
  }

  bool generate_stream(const agenticdsl::TurnRequest&, std::stop_token token,
                       const agenticdsl::TurnStreamCallback& on_delta,
                       agenticdsl::TurnResponse& out) override {
    stream_calls.fetch_add(1);
    std::string text;
    for (const auto& chunk : chunks_) {
      if (delay_.count() > 0) std::this_thread::sleep_for(delay_);
      if (token.stop_requested()) {
        cancelled.store(true);
        break;
      }
      text += chunk;
      if (times_ != nullptr) times_->push_back(Clock::now());
      on_delta(chunk);
    }
    out = agenticdsl::TurnResponse{};
    out.ok = true;
    out.text = text;
    out.finish_reason = "stop";
    return true;
  }

  std::atomic<int> stream_calls{0};
  std::atomic<int> generate_calls{0};
  std::atomic<bool> cancelled{false};

 private:
  std::vector<std::string> chunks_;
  std::chrono::milliseconds delay_;
  std::vector<Clock::time_point>* times_;
};

/// 纯非流式 provider：只实现 generate（generate_stream 走默认 false 实现）。
class PlainTurnProvider : public agenticdsl::ITurnProvider {
 public:
  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                    std::stop_token) override {
    agenticdsl::TurnResponse r;
    r.ok = true;
    r.text = "plain-answer";
    r.finish_reason = "stop";
    return r;
  }
};

struct Fixture {
  TempDir tmp;
  std::shared_ptr<agenticdsl::InMemoryBus> bus = std::make_shared<agenticdsl::InMemoryBus>();
  agenticdsl::ToolRegistry registry;
  agenticdsl::SessionManager mgr{tmp.path()};
  AgentConfig agent;
  SessionConfig sess;
  std::unique_ptr<ChatSession> session;
  const std::string sid = "sess_token_streaming";

  Fixture() {
    agent.provider = "mock";
    agent.enable_turn_loop = true;
    sess.persist_dir = tmp.path().string();
    sess.enable_input_thread = false;
    mgr.open(sid);
    session = std::make_unique<ChatSession>(nullptr, bus, &registry, agent, sess, nullptr,
                                            nullptr, nullptr, nullptr, &mgr);
    session->set_model_capabilities(true);
  }

  void set_provider(std::shared_ptr<agenticdsl::ITurnProvider> p) {
    session->set_provider(std::move(p));
  }
};

struct DeltaCollector {
  std::mutex mu;
  std::vector<std::string> deltas;
  std::vector<std::uint64_t> indexes;
  std::vector<std::uint64_t> turns;

  void attach(const std::shared_ptr<agenticdsl::InMemoryBus>& bus) {
    bus->subscribe("harness.token.delta", [this](const agenticdsl::BusEvent& ev) {
      std::lock_guard<std::mutex> lock(mu);
      deltas.push_back(ev.payload.data.value("delta", std::string{}));
      indexes.push_back(ev.payload.data.value("index", std::uint64_t{0}));
      turns.push_back(ev.payload.data.value("turn", std::uint64_t{0}));
    });
  }
  std::string concatenated() {
    std::lock_guard<std::mutex> lock(mu);
    std::string s;
    for (const auto& d : deltas) s += d;
    return s;
  }
};

}  // namespace

TEST_CASE("harness token streaming: first delta arrives well before the full response",
          "[streaming][harness][token]") {
  std::vector<Clock::time_point> delta_times;
  auto provider = std::make_shared<StreamingTurnProvider>(
      std::vector<std::string>{"你", "好，", "世界", "!", " tail"},
      std::chrono::milliseconds(30), &delta_times);
  Fixture f;
  f.set_provider(provider);

  DeltaCollector collector;
  collector.attach(f.bus);

  const auto t0 = Clock::now();
  const auto res = f.session->chat("hello");
  const auto t1 = Clock::now();
  f.bus->wait_for_drain();

  REQUIRE(res.success);
  REQUIRE(provider->stream_calls.load() == 1);
  REQUIRE(provider->generate_calls.load() == 0);
  REQUIRE(delta_times.size() == 5);

  // AC-1: 首 delta 到达**远早于**整轮响应结束。
  //
  // ⚠️ **判据口径变更（2026-12-27）**：原式 `first_ms < total_ms * 0.3`（比值）
  //   在重负载下**假红**（同族 `test_streaming_real_delta` 的同一病，2026-12-14 已修）：
  //   首批到达的调度延迟 D 被分母计一次、被分子全额计入 ⇒ 比值 ≈ (d+D)/(N·d+D)，
  //   N=5 / d=30ms 时只容得下 D < 21ms。现改为**绝对裕量**判据：
  //   `总时长 − 首 delta 时长 > 3 个批次间隔`（90ms）⇒ 含义不变（首 delta 必须比流结束早
  //   至少 3 批），且与 D 无关；对「整段缓冲后一次性交付」的回归仍为假（那时 total−first ≈ 0）。
  const double total_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  const double first_ms =
      std::chrono::duration<double, std::milli>(delta_times.front() - t0).count();
  INFO("first_ms=" << first_ms << " total_ms=" << total_ms);
  REQUIRE(total_ms - first_ms > 3.0 * 30.0);

  // AC-4: delta 累加 == 全文（CJK 分片不乱码）；事件带 turn/index 且顺序递增
  collector.mu.lock();
  const auto deltas = collector.deltas;
  const auto indexes = collector.indexes;
  const auto turns = collector.turns;
  collector.mu.unlock();
  std::string joined;
  for (const auto& d : deltas) joined += d;
  REQUIRE(joined == res.response);
  REQUIRE(joined == "你好，世界! tail");
  REQUIRE(deltas.size() == 5);
  REQUIRE(indexes.size() == 5);
  for (std::size_t i = 0; i < indexes.size(); ++i) {
    REQUIRE(indexes[i] == i + 1);
    REQUIRE(turns[i] == 1);
  }
}

TEST_CASE("harness token streaming: non-streaming provider emits no delta events",
          "[streaming][harness][token]") {
  auto provider = std::make_shared<PlainTurnProvider>();
  Fixture f;
  f.set_provider(provider);

  std::atomic<int> delta_events{0};
  f.bus->subscribe("harness.token.delta", [&](const agenticdsl::BusEvent&) {
    delta_events.fetch_add(1);
  });

  const auto res = f.session->chat("hello");
  f.bus->wait_for_drain();

  REQUIRE(res.success);
  REQUIRE(res.response == "plain-answer");
  REQUIRE(delta_events.load() == 0);
}

TEST_CASE("harness token streaming: stop_token cancels an in-flight stream early",
          "[streaming][harness][token]") {
  auto provider = std::make_shared<StreamingTurnProvider>(
      std::vector<std::string>(20, std::string("chunk")), std::chrono::milliseconds(25),
      nullptr);
  Fixture f;
  f.set_provider(provider);

  std::stop_source source;
  std::thread canceller([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    source.request_stop();
  });

  const auto t0 = Clock::now();
  (void)f.session->chat("hello", source.get_token());
  const auto t1 = Clock::now();
  canceller.join();
  f.bus->wait_for_drain();

  // 取消后提前结束（全长 20*25 = 500ms）；provider 侧看到 stop_requested
  const double elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  REQUIRE(provider->cancelled.load());
  REQUIRE(elapsed_ms < 400.0);
}

TEST_CASE("ChatSession::set_llm_provider: public streaming entry (enable_streaming opt-in)",
          "[streaming][harness][token][sdk]") {
  // ADR-AF-005-U3：SDK 公共面的 streaming 开启入口。消费方只依赖 ChatSession +
  // ILLMProvider，不必 include TurnProviderAdapter / 自行构造适配器。
  SECTION("enable_streaming=true bridges text deltas end-to-end") {
    Fixture f;
    // 无 tools 轮（provider 的流式能力位未宣告 ToolUseStreaming ⇒ 带 tools 请求按设计回落）。
    for (const auto& name : f.registry.list_tools()) f.registry.unregister_tool_function(name);
    agenticdsl::MockLLMProvider mock;
    mock.set_stream_tokens({"to", "ken", "s"});
    mock.set_fixed_response("should-not-be-used");
    f.session->set_llm_provider(mock, /*enable_streaming=*/true);

    DeltaCollector collector;
    collector.attach(f.bus);
    const auto res = f.session->chat("hello");
    f.bus->wait_for_drain();

    REQUIRE(res.success);
    REQUIRE(res.response == "tokens");
    REQUIRE(collector.deltas.size() == 3);
    REQUIRE(collector.concatenated() == "tokens");
  }

  SECTION("enable_streaming=false keeps non-streaming behavior (zero delta events)") {
    Fixture f;
    for (const auto& name : f.registry.list_tools()) f.registry.unregister_tool_function(name);
    agenticdsl::MockLLMProvider mock;
    mock.set_stream_tokens({"to", "ken", "s"});
    mock.set_fixed_response("plain-answer");
    f.session->set_llm_provider(mock, /*enable_streaming=*/false);

    std::atomic<int> delta_events{0};
    f.bus->subscribe("harness.token.delta", [&](const agenticdsl::BusEvent&) {
      delta_events.fetch_add(1);
    });
    const auto res = f.session->chat("hello");
    f.bus->wait_for_drain();

    REQUIRE(res.success);
    REQUIRE(res.response == "plain-answer");
    REQUIRE(delta_events.load() == 0);
  }
}

TEST_CASE("TurnProviderAdapter streaming bridge: opt-in streams text chunks (no tools)",
          "[streaming][harness][token][adapter]") {
  agenticdsl::MockLLMProvider mock;
  mock.set_stream_tokens({"to", "ken", "s"});
  agenticdsl::TurnRequest req;
  req.messages.push_back(agenticdsl::ChatMessage("user", "hi"));

  // opt-in：文本流式桥接（逐 chunk 回调；累加 == 全文）
  agenticdsl::TurnProviderAdapter adapter(mock, /*enable_streaming=*/true);
  std::string joined;
  agenticdsl::TurnResponse out;
  REQUIRE(adapter.generate_stream(req, std::stop_token{},
                                  [&](const std::string& d) { joined += d; }, out));
  REQUIRE(out.ok);
  REQUIRE(out.text == "tokens");
  REQUIRE(joined == "tokens");

  // 带 tools 的请求 ⇒ 回落 generate()（provider 流式口不承载原生 tool_calls）
  agenticdsl::TurnRequest with_tools = req;
  with_tools.tools.push_back(agenticdsl::ToolSpec{"x", "desc", nlohmann::json::object()});
  agenticdsl::TurnResponse out2;
  REQUIRE_FALSE(adapter.generate_stream(with_tools, std::stop_token{},
                                         [](const std::string&) {}, out2));

  // 默认（未 opt-in）⇒ 不支持流式（行为逐字不变）
  agenticdsl::TurnProviderAdapter plain(mock);
  REQUIRE_FALSE(plain.generate_stream(req, std::stop_token{},
                                      [](const std::string&) {}, out2));
}
