// tests/test_cloud_stream_sse.cpp
// 功能描述：CloudLLMAdapter 流式路径的**真实 HTTP + SSE** 守卫。
//
// 背景（change 2026-12-11-dsl-call-realtime-streaming 的 B3/C1 验证）：
//   真流式此前只用 **mock provider**（直接调 `on_chunk`）验过 ⇒ `CloudLLMAdapter` 的
//   「边收网络字节边解析 SSE」这条路径**没有端到端证据**。本文件用 httplib mock server
//   发**慢速 chunked SSE** 补上这个洞；同一个 server 也用来验证取消语义。
//
// 覆盖：
//   1. 真增量：首块到达时刻**显著早于**总时长（回放路径不可能满足）。
//   2. 取消：`next(stop_token)` 终止后 `error()` = `Cancelled`（ADR-0001 语义）。
//   3. 正常结束：`error()` 为空（取消不得污染正常路径）。
#include "catch_amalgamated.hpp"

#include "common/llm/cloud_adapter.h"
#include "test_helpers/http_mock_server.h"

#include <chrono>
#include <stop_token>
#include <string>
#include <thread>

using namespace agenticdsl;
using Clock = std::chrono::steady_clock;

namespace {

long long ms_since(Clock::time_point t0) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
}

LLMConfig cfg_for(int port) {
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_url = "http://127.0.0.1:" + std::to_string(port);
  cfg.api_endpoint = "/chat/completions";
  cfg.api_key = "test-key";  // 直填（最低优先级），避免依赖环境变量
  cfg.model = "test-model";
  cfg.timeout_seconds = 30;
  cfg.max_tokens = 32;
  return cfg;
}

/// 注册一个**慢速** SSE handler：首块前 delay_first，块间 gap，共 n 块（内容 c0..c{n-1}）。
void install_sse(agenticdsl::test::HttpMockServer& mock, int n,
                 std::chrono::milliseconds delay_first,
                 std::chrono::milliseconds gap) {
  mock.server().Post(
      "/chat/completions",
      [n, delay_first, gap](const httplib::Request&, httplib::Response& res) {
        res.set_chunked_content_provider(
            "text/event-stream",
            [n, delay_first, gap, i = 0](std::size_t, httplib::DataSink& sink) mutable {
              if (i == 0) std::this_thread::sleep_for(delay_first);
              if (i >= n) {
                const std::string done = "data: [DONE]\n\n";
                sink.write(done.data(), done.size());
                sink.done();
                return true;
              }
              const std::string ev =
                  "data: {\"choices\":[{\"delta\":{\"content\":\"c" +
                  std::to_string(i) + "\"}}]}\n\n";
              sink.write(ev.data(), ev.size());
              // 块间延迟：让「首块早于总时长」具有判别力（回放路径会把它们攒到最后）。
              std::this_thread::sleep_for(gap);
              ++i;
              return true;
            });
      });
}

}  // namespace

TEST_CASE("CloudLLMAdapter stream delivers deltas as bytes arrive",
          "[cloud_stream][sse]") {
  agenticdsl::test::HttpMockServer mock;
  install_sse(mock, /*n=*/5, std::chrono::milliseconds(300),
              std::chrono::milliseconds(150));

  CloudLLMAdapter adapter(cfg_for(mock.port()));
  REQUIRE(adapter.is_available());

  auto t0 = Clock::now();
  auto stream = adapter.generate_stream(GenerationRequest{"hi"}, {});
  REQUIRE(stream != nullptr);

  long long first_ms = -1;
  int chunks = 0;
  std::string full;
  while (stream->is_active()) {
    auto piece = stream->next({});
    if (!piece.has_value()) break;
    if (piece->empty()) continue;
    if (first_ms < 0) first_ms = ms_since(t0);
    ++chunks;
    full += *piece;
  }
  const long long total_ms = ms_since(t0);

  INFO("first_ms=" << first_ms << " total_ms=" << total_ms << " chunks=" << chunks);
  REQUIRE(chunks == 5);
  CHECK(full == "c0c1c2c3c4");
  // 首块必须**早于**总时长（真增量）。回放路径会在最后一次性交付 ⇒ first_ms ≈ total_ms。
  REQUIRE(first_ms >= 0);
  CHECK(first_ms < total_ms);
  // 首块应在首段延迟附近（宽松上界，避免 CI 抖动）；若走回放，first 会 ≥ 300+4*150=900ms。
  CHECK(first_ms < 800);
  CHECK_FALSE(stream->error().has_value());  // 正常结束不得带 error
}

TEST_CASE("CloudLLMAdapter stream reports Cancelled after stop_request",
          "[cloud_stream][cancel]") {
  agenticdsl::test::HttpMockServer mock;
  install_sse(mock, /*n=*/5, std::chrono::milliseconds(150),
              std::chrono::milliseconds(200));

  CloudLLMAdapter adapter(cfg_for(mock.port()));
  std::stop_source src;
  auto stream = adapter.generate_stream(GenerationRequest{"hi"}, src.get_token());
  REQUIRE(stream != nullptr);

  // 先正常取到首块
  auto first = stream->next(src.get_token());
  REQUIRE(first.has_value());
  CHECK(*first == "c0");

  src.request_stop();
  auto after = stream->next(src.get_token());
  CHECK_FALSE(after.has_value());
  CHECK_FALSE(stream->is_active());

  // ADR-0001：取消必须可识别（此前 error() 恒 nullopt ⇒ 上层误判为正常 EOF）。
  const auto err = stream->error();
  REQUIRE(err.has_value());
  CHECK(err->code == LLMError::Code::Cancelled);
}

TEST_CASE("CloudLLMAdapter stream completes normally without cancellation",
          "[cloud_stream][sse]") {
  agenticdsl::test::HttpMockServer mock;
  install_sse(mock, /*n=*/2, std::chrono::milliseconds(10),
              std::chrono::milliseconds(10));

  CloudLLMAdapter adapter(cfg_for(mock.port()));
  auto stream = adapter.generate_stream(GenerationRequest{"hi"}, {});
  REQUIRE(stream != nullptr);

  std::string full;
  while (stream->is_active()) {
    auto piece = stream->next({});
    if (!piece.has_value()) break;
    full += *piece;
  }
  CHECK(full == "c0c1");
  CHECK_FALSE(stream->error().has_value());
}
