// tests/test_run_scope_provider.cpp
// ADR-0096 D1/D2：run 级执行作用域载体（RunScope / ToolCallContext additive 字段 /
// RunScopeProvider token 注入）。
#include <catch_amalgamated.hpp>

#include <stop_token>
#include <vector>

#include "common/llm/run_scope_provider.h"
#include "common/policy/execution_policy.h"

using namespace agenticdsl;

namespace {
/// 记录每次 generate 收到的 token —— 本 Task 的判别力载体。
struct SpyProvider final : ILLMProvider {
  std::vector<std::stop_token> seen;
  std::expected<GenerationResult, LLMError> generate(const GenerationRequest& req,
                                                     std::stop_token tok) override {
    (void)req;
    seen.push_back(tok);
    return GenerationResult{};
  }
  std::unique_ptr<IGenerationStream> generate_stream(const GenerationRequest&,
                                                     std::stop_token) override {
    return nullptr;
  }
  std::vector<ModelInfo> available_models() const override { return {}; }
};
}  // namespace

TEST_CASE("run scope provider injects the run cancel token into every generate",
          "[run-scope][provider]") {
  SpyProvider spy;
  std::stop_source src;
  RunScopeProvider scoped(spy, src.get_token());

  scoped.generate(GenerationRequest{}, std::stop_token{});
  REQUIRE(spy.seen.size() == 1);
  REQUIRE(spy.seen[0].stop_requested() == false);

  src.request_stop();
  scoped.generate(GenerationRequest{}, std::stop_token{});
  REQUIRE(spy.seen.size() == 2);
  // 判别力：第二次调用收到的是 **run 的 token**（已请求取消），不是调用方传入的空 token
  REQUIRE(spy.seen[1].stop_requested() == true);
}

TEST_CASE("ToolCallContext carries the run scope additively (empty = legacy semantics)",
          "[run-scope][context]") {
  ToolCallContext ctx;
  // 默认态 = 旧语义：不可取消、无 provider 视图
  REQUIRE(ctx.cancel_token.stop_possible() == false);
  REQUIRE(static_cast<bool>(ctx.llm_provider_resolver) == false);

  std::stop_source src;
  ctx.cancel_token = src.get_token();
  REQUIRE(ctx.cancel_token.stop_possible() == true);

  SpyProvider spy;
  ctx.llm_provider_resolver = [&spy] { return &spy; };
  REQUIRE(ctx.llm_provider_resolver() == &spy);
}
