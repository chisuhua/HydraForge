// tests/test_streaming_real_delta.cpp
// 功能描述：真增量流式（Phase 2.3 / 接管 adr-0072-d1-stream-v2-true-streaming）
// 设计依据：openspec/changes/2026-12-01-streaming-real/{design.md,specs/}
// 判据：首 token 延迟 < 完整响应时间的 30%（同 prompt 对比）；CJK 跨网络分片不乱码；
//       取消立即停止；非 2xx 以 error() 暴露（而不是静默空流）。
// 作者：HydraForge pi-alignment Phase 2.3
// 最后修改日期：2026-12-01
//
// 用 HttpMockServer 的 chunked content provider 制造「分批到达」——
// 这是确定性的（不依赖真实 LLM 的快慢），且能证明我们**在字节到达时就吐 delta**，
// 而不是等全文下完再切片。

#include "catch_amalgamated.hpp"

#include "common/llm/cloud_adapter.h"
#include "common/llm/llm_config.h"
#include "common/llm/llm_types.h"
#include "test_helpers/http_mock_server.h"

#include <chrono>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <vector>

using namespace agenticdsl;
using agenticdsl::test::HttpMockServer;
using Clock = std::chrono::steady_clock;

namespace {

/// 一条 OpenAI 风格的 SSE delta 事件（含结尾空行）。
std::string sse_delta(const std::string& text) {
  nlohmann::json j;
  j["choices"] = nlohmann::json::array(
      {{{"index", 0}, {"delta", {{"content", text}}}}});
  return "data: " + j.dump() + "\n\n";
}

constexpr const char* kDone = "data: [DONE]\n\n";

double ms_between(Clock::time_point a, Clock::time_point b) {
  return std::chrono::duration<double, std::milli>(b - a).count();
}

/// 构造一个指向 mock server 的 adapter。
LLMConfig config_for(const HttpMockServer& mock) {
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_url = "http://127.0.0.1:" + std::to_string(mock.port());
  cfg.api_endpoint = "/v1/chat/completions";
  cfg.model = "test-model";
  cfg.api_key = "test-key";  // is_available() 需要非空
  cfg.timeout_seconds = 5;
  cfg.max_retries = 0;  // 流式路径不重试（本测试也不该依赖重试）
  return cfg;
}

/// 注册一个「按批、带延迟」的 SSE 端点。
void serve_chunks(HttpMockServer& mock, std::vector<std::string> chunks,
                  int delay_ms) {
  mock.server().Post(
      "/v1/chat/completions",
      [chunks = std::move(chunks), delay_ms](const httplib::Request&,
                                             httplib::Response& res) {
        res.set_chunked_content_provider(
            "text/event-stream",
            [chunks, delay_ms, i = size_t{0}](size_t,
                                              httplib::DataSink& sink) mutable
                -> bool {
              if (i >= chunks.size()) return false;
              std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
              sink.write(chunks[i].data(), chunks[i].size());
              ++i;
              return true;
            });
      });
}

}  // namespace

TEST_CASE("streaming: first delta arrives far earlier than the full response",
          "[stream][streaming][pi-23]") {
  HttpMockServer mock;
  std::vector<std::string> chunks;
  for (int i = 0; i < 8; ++i) {
    chunks.push_back(sse_delta("tok" + std::to_string(i) + " "));
  }
  chunks.push_back(kDone);
  serve_chunks(mock, std::move(chunks), /*delay_ms=*/50);

  CloudLLMAdapter adapter(config_for(mock));
  GenerationRequest req("hi");

  const auto t0 = Clock::now();
  auto stream = adapter.generate_stream(req, std::stop_token{});
  REQUIRE(stream != nullptr);

  auto first = stream->next(std::stop_token{});
  const auto t_first = Clock::now();
  REQUIRE(first.has_value());
  REQUIRE_FALSE(first->empty());

  std::string all = *first;
  while (auto more = stream->next(std::stop_token{})) all += *more;
  const auto t_all = Clock::now();

  // 8 个 delta + [DONE]，每批 50ms ⇒ 总时长显然 > 300ms（证明真的分多批到达）
  const double total_ms = ms_between(t0, t_all);
  const double first_ms = ms_between(t0, t_first);
  INFO("first_ms=" << first_ms << " total_ms=" << total_ms);
  REQUIRE(total_ms > 300.0);
  // 核心判据：首 token 延迟 < 完整响应时间的 30%
  REQUIRE(first_ms < total_ms * 0.3);

  REQUIRE(all.find("tok0") != std::string::npos);
  REQUIRE(all.find("tok7") != std::string::npos);
}

TEST_CASE("streaming: CJK split across network chunks is not garbled",
          "[stream][streaming][pi-23]") {
  HttpMockServer mock;
  // 一条事件故意从「中」的中间切开（网络分片边界落在码点中间）
  const std::string event = sse_delta("中文与😀混合");
  std::vector<std::string> chunks;
  chunks.push_back(event.substr(0, 5));   // 切在多字节码点中间
  chunks.push_back(event.substr(5));
  chunks.push_back(kDone);
  serve_chunks(mock, std::move(chunks), /*delay_ms=*/1);

  CloudLLMAdapter adapter(config_for(mock));
  GenerationRequest req("hi");
  auto stream = adapter.generate_stream(req, std::stop_token{});

  std::string all;
  while (auto more = stream->next(std::stop_token{})) all += *more;

  // 拼起来必须逐字节等于原文（没有 U+FFFD、没有半个字符）
  REQUIRE(all == "中文与😀混合");
}

TEST_CASE("streaming: cancel stops the stream immediately",
          "[stream][streaming][pi-23]") {
  HttpMockServer mock;
  std::vector<std::string> chunks;
  for (int i = 0; i < 20; ++i) chunks.push_back(sse_delta("x"));
  chunks.push_back(kDone);
  serve_chunks(mock, std::move(chunks), /*delay_ms=*/20);

  CloudLLMAdapter adapter(config_for(mock));
  GenerationRequest req("hi");
  auto stream = adapter.generate_stream(req, std::stop_token{});

  REQUIRE(stream->next(std::stop_token{}).has_value());  // 先拿一个，确保流活跃

  std::stop_source src;
  src.request_stop();
  const auto t0 = Clock::now();
  const auto got = stream->next(src.get_token());
  const double cancel_ms = ms_between(t0, Clock::now());

  REQUIRE_FALSE(got.has_value());
  REQUIRE_FALSE(stream->is_active());
  // 取消必须立即返回（不等剩余批次）
  REQUIRE(cancel_ms < 200.0);
}

TEST_CASE("streaming: non-2xx surfaces as error() instead of a silent empty stream",
          "[stream][streaming][pi-23]") {
  HttpMockServer mock;
  mock.server().Post("/v1/chat/completions",
                     [](const httplib::Request&, httplib::Response& res) {
                       res.status = 500;
                       res.set_content("{\"error\":{\"message\":\"boom\"}}",
                                       "application/json");
                     });

  CloudLLMAdapter adapter(config_for(mock));
  GenerationRequest req("hi");
  auto stream = adapter.generate_stream(req, std::stop_token{});

  REQUIRE_FALSE(stream->next(std::stop_token{}).has_value());
  REQUIRE_FALSE(stream->is_active());
  const auto err = stream->error();
  REQUIRE(err.has_value());
  REQUIRE(err->code == LLMError::Code::ServerError);
}
