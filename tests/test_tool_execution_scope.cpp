// tests/test_tool_execution_scope.cpp
// ADR-0096 D1/D2：executor 透传（execute_tool_calls → ToolCallContext；backend 带 ctx 重载）。
#include <catch_amalgamated.hpp>

#include <stop_token>
#include <string>
#include <unordered_map>
#include <vector>

#include "agenticdsl/tools/tool_call_executor.h"
#include "agenticdsl/tools/tool_execution_backend.h"
#include "common/tools/registry.h"

using namespace agenticdsl;

namespace {
ToolMetadata meta_for(const std::string& name) {
  ToolMetadata m;
  m.name = name;
  m.description = name;
  m.domain = "demo";
  m.category = ToolCategory::ReadOnly;
  m.min_layer = LayerProfile::Workflow;
  return m;
}
}  // namespace

TEST_CASE("execute_tool_calls propagates the run scope into ToolCallContext",
          "[run-scope][executor]") {
  ToolRegistry registry;
  ToolCallContext seen;
  registry.register_tool_function_contextual(
      "demo/ctx", meta_for("demo/ctx"),
      [&seen](const std::unordered_map<std::string, std::string>&,
              const ToolCallContext& ctx) {
        seen = ctx;
        return nlohmann::json{{"ok", true}};
      });

  std::stop_source src;
  bool resolver_hit = false;
  LlmProviderResolver resolver = [&resolver_hit]() -> ILLMProvider* {
    resolver_hit = true;
    return nullptr;
  };

  auto batch = execute_tool_calls(registry, {ToolCall{"c1", "demo/ctx", "{}"}}, "sess-scope",
                                  /*bus=*/nullptr, /*is_model_hidden=*/{},
                                  /*approval_gate=*/{}, /*output_limit=*/{},
                                  /*backend=*/nullptr, ToolCallProtocol::kUnset,
                                  /*parallel=*/false, /*stream_redactor=*/nullptr,
                                  src.get_token(), resolver);

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE(batch.outcomes[0].result.ok);
  // 判别力：scope 的两个字段都被搬进 ToolCallContext 并抵达工具
  REQUIRE(seen.cancel_token.stop_possible());
  REQUIRE(static_cast<bool>(seen.llm_provider_resolver));
  (void)seen.llm_provider_resolver();
  REQUIRE(resolver_hit);
}

TEST_CASE("execute_tool_calls default (no scope) keeps legacy empty ToolCallContext",
          "[run-scope][executor]") {
  ToolRegistry registry;
  ToolCallContext seen;
  registry.register_tool_function_contextual(
      "demo/ctx", meta_for("demo/ctx"),
      [&seen](const std::unordered_map<std::string, std::string>&,
              const ToolCallContext& ctx) {
        seen = ctx;
        return nlohmann::json{{"ok", true}};
      });

  auto batch = execute_tool_calls(registry, {ToolCall{"c1", "demo/ctx", "{}"}}, "sess-legacy",
                                  nullptr, {}, {}, {}, nullptr, ToolCallProtocol::kUnset,
                                  false, nullptr);
  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE(batch.outcomes[0].result.ok);
  REQUIRE_FALSE(seen.cancel_token.stop_possible());
  REQUIRE_FALSE(static_cast<bool>(seen.llm_provider_resolver));
}

namespace {
/// 记录带 ctx 重载收到的 scope —— 判别力载体。
struct CtxSpyBackend final : IToolExecutionBackend {
  bool called_with_ctx = false;
  bool called_legacy = false;
  std::stop_token seen_token;
  bool seen_resolver = false;
  bool resolver_hit = false;

  ToolResult execute(const ToolCall&, const ToolMetadata&) override {
    called_legacy = true;
    return ToolResult::success(nlohmann::json::object());
  }
  ToolResult execute(const ToolCall&, const ToolMetadata&,
                     const ToolCallContext* scope) override {
    called_with_ctx = true;
    if (scope != nullptr) {
      seen_token = scope->cancel_token;
      seen_resolver = static_cast<bool>(scope->llm_provider_resolver);
      if (seen_resolver) (void)scope->llm_provider_resolver();
    }
    return ToolResult::success(nlohmann::json::object());
  }
};

/// 只实现旧 2 参 execute 的后端（既有实现形状）：默认带 ctx 重载须委托旧路径。
struct LegacyBackend final : IToolExecutionBackend {
  bool called = false;
  ToolResult execute(const ToolCall&, const ToolMetadata&) override {
    called = true;
    return ToolResult::success(nlohmann::json::object());
  }
};
}  // namespace

TEST_CASE("execute_tool_calls hands the run scope to the backend ctx overload",
          "[run-scope][executor][backend]") {
  ToolRegistry registry;
  registry.register_tool_function("demo/tool", meta_for("demo/tool"),
                                  [](const std::unordered_map<std::string, std::string>&) {
                                    return nlohmann::json{{"ok", true}};
                                  });

  CtxSpyBackend backend;
  std::stop_source src;
  LlmProviderResolver resolver = [&backend]() -> ILLMProvider* {
    backend.resolver_hit = true;
    return nullptr;
  };

  auto batch = execute_tool_calls(registry, {ToolCall{"c1", "demo/tool", "{}"}}, "sess-backend",
                                  nullptr, {}, {}, {}, &backend,
                                  ToolCallProtocol::kUnset, false, nullptr,
                                  src.get_token(), resolver);

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE(batch.outcomes[0].result.ok);
  REQUIRE(backend.called_with_ctx);
  REQUIRE_FALSE(backend.called_legacy);
  REQUIRE(backend.seen_token.stop_possible());
  REQUIRE(backend.seen_resolver);
  REQUIRE(backend.resolver_hit);
}

TEST_CASE("a legacy backend (2-arg only) still works through the default ctx overload",
          "[run-scope][executor][backend]") {
  ToolRegistry registry;
  registry.register_tool_function("demo/tool", meta_for("demo/tool"),
                                  [](const std::unordered_map<std::string, std::string>&) {
                                    return nlohmann::json{{"ok", true}};
                                  });

  LegacyBackend backend;
  std::stop_source src;
  auto batch = execute_tool_calls(registry, {ToolCall{"c1", "demo/tool", "{}"}}, "sess-legacy",
                                  nullptr, {}, {}, {}, &backend,
                                  ToolCallProtocol::kUnset, false, nullptr,
                                  src.get_token(), LlmProviderResolver{});

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE(batch.outcomes[0].result.ok);
  REQUIRE(backend.called);
}
