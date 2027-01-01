// tests/test_run_ledger_provider_llm_tool.cpp
// ADR-0096 D4（run-ledger-subengine-wiring）AC-2 / AC-4：ProviderLLMTool 的流式成员
// （`pdk_entry.cpp:78` generate_stream_delta）与空文本 throw 路径（`:136-142`）入账。
//
// ProviderLLMTool 是 pdk/loop_agent/src/pdk_entry.cpp 的 TU-local（anonymous namespace）类
// ⇒ 本测试直接白盒包含该 TU 后构造（不经 dlopen；故与本仓其它 dlopen libLoopAgent.so 的测试互不影响）。
#include "../pdk/loop_agent/src/pdk_entry.cpp"

#include "catch_amalgamated.hpp"

#include "common/llm/mock_provider.h"
#include "common/runtime/run_ledger.h"

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

/// generate_stream 返回空流的 provider（模拟「无流式能力」的 provider 实现）。
class NoStreamProvider : public ILLMProvider {
 public:
  std::expected<GenerationResult, LLMError> generate(const GenerationRequest&,
                                                     std::stop_token) override {
    GenerationResult r;
    r.text = "text";
    r.prompt_tokens = 2;
    r.completion_tokens = 3;
    return r;
  }
  std::unique_ptr<IGenerationStream> generate_stream(const GenerationRequest&,
                                                     std::stop_token) override {
    return nullptr;
  }
  std::vector<ModelInfo> available_models() const override { return {}; }
};

GenerationResult text_result(const std::string& text, int prompt_tokens, int completion_tokens) {
  GenerationResult r;
  r.text = text;
  r.prompt_tokens = prompt_tokens;
  r.completion_tokens = completion_tokens;
  return r;
}

}  // namespace

// ── AC-2 / AC-4：流式路径一次响应入账 +1，精度 unavailable（不得 0 伪装 exact）─────────
TEST_CASE("ProviderLLMTool generate_stream_delta submits one ledger entry per stream",
          "[ledger][subengine][ac2][ac4]") {
  MockLLMProvider prov;
  prov.set_stream_tokens({"Hel", "lo"});
  auto ledger = std::make_shared<RunLedger>("s-stream");

  ProviderLLMTool tool(prov, std::stop_token{}, {}, {}, ledger);
  std::string streamed;
  auto out = tool.generate_stream_delta("hi", {}, [&](std::string chunk) { streamed += chunk; });

  REQUIRE(out.ok);
  REQUIRE(out.mode == LlmDeliveryMode::kLiveDelta);
  REQUIRE(streamed == "Hello");
  // 流式无逐块 token 计数 ⇒ tokens_generated 保持 0 且精度不得伪装 exact
  REQUIRE(out.tokens_generated == 0);

  REQUIRE(ledger->entry_count() == 1);
  REQUIRE(ledger->commit_count() == 1);
  REQUIRE(ledger->inflight_calls() == 0);
  REQUIRE(ledger->llm_calls_used() == 1);
  const auto t = ledger->total();
  REQUIRE(t.input_tokens.precision == Precision::unavailable);
  REQUIRE(t.output_tokens.precision == Precision::unavailable);
  REQUIRE(t.input_tokens.value == 0);
  REQUIRE(t.output_tokens.value == 0);
}

// ── AC-7：无流（未取得响应）⇒ admit 预约 release，不产生条目 ───────────────────────
TEST_CASE("ProviderLLMTool generate_stream_delta releases admit when provider has no stream",
          "[ledger][subengine][ac7]") {
  NoStreamProvider prov;
  auto ledger = std::make_shared<RunLedger>("s-stream-null");

  ProviderLLMTool tool(prov, std::stop_token{}, {}, {}, ledger);
  auto out = tool.generate_stream_delta("hi", {}, nullptr);

  REQUIRE_FALSE(out.ok);
  REQUIRE(ledger->entry_count() == 0);
  REQUIRE(ledger->commit_count() == 0);
  REQUIRE(ledger->inflight_calls() == 0);
  REQUIRE(ledger->llm_calls_used() == 0);
}

// ── AC-4：空文本 throw 路径 token 仍入账（先 submit 再 throw）──────────────────────
TEST_CASE("ProviderLLMTool empty-text throw still submits token usage",
          "[ledger][subengine][ac4]") {
  MockLLMProvider prov;
  prov.enqueue_response(text_result("   ", 3, 4));
  auto ledger = std::make_shared<RunLedger>("s-empty");

  ProviderLLMTool tool(prov, std::stop_token{}, {}, {}, ledger);
  REQUIRE_THROWS_AS(tool.generate("hi", {}), std::runtime_error);

  REQUIRE(ledger->entry_count() == 1);
  REQUIRE(ledger->commit_count() == 1);
  REQUIRE(ledger->inflight_calls() == 0);
  REQUIRE(ledger->llm_calls_used() == 1);
  const auto t = ledger->total();
  REQUIRE(t.input_tokens.value == 3);
  REQUIRE(t.output_tokens.value == 4);
  REQUIRE(t.input_tokens.precision == Precision::exact);
  REQUIRE(t.output_tokens.precision == Precision::exact);
}

// ── AC-9 口径：失败响应（provider 返回 error）记 unavailable 条目（与 harness 同口径）───
TEST_CASE("ProviderLLMTool failed response submits an unavailable ledger entry",
          "[ledger][subengine][ac9]") {
  MockLLMProvider prov;
  prov.set_simulate_error(LLMError::Code::Unknown, "boom");
  auto ledger = std::make_shared<RunLedger>("s-fail");

  ProviderLLMTool tool(prov, std::stop_token{}, {}, {}, ledger);
  auto out = tool.generate("hi", {});
  REQUIRE_FALSE(out.success);
  REQUIRE(out.error.find("boom") != std::string::npos);

  REQUIRE(ledger->entry_count() == 1);
  REQUIRE(ledger->commit_count() == 1);
  REQUIRE(ledger->inflight_calls() == 0);
  REQUIRE(ledger->llm_calls_used() == 1);
  const auto t = ledger->total();
  REQUIRE(t.input_tokens.precision == Precision::unavailable);
  REQUIRE(t.output_tokens.precision == Precision::unavailable);
}

// ── AC-6 / 未挂账本：路径逐字不变（不出错、不产生条目）────────────────────────────
TEST_CASE("ProviderLLMTool without a ledger keeps legacy behavior",
          "[ledger][subengine][ac6]") {
  MockLLMProvider prov;
  prov.enqueue_response(text_result("ok", 2, 3));
  auto ledger = std::make_shared<RunLedger>("s-unused");

  ProviderLLMTool tool(prov, std::stop_token{}, {}, {}, nullptr);
  auto out = tool.generate("hi", {});
  REQUIRE(out.success);
  REQUIRE(out.text == "ok");
  REQUIRE(ledger->entry_count() == 0);
}
