// tests/test_tool_exposure_tiering.cpp
// 1.4a：工具暴露度分层（direct / deferred / hidden）的行为守卫。
// 设计依据：openspec/changes/2026-11-29-tool-exposure-tiering/{proposal,design,spec}.md
//   - 声明集唯一入口 = build_tool_declarations（tool_declarations.h）
//   - deferred 索引不带 schema（ADR-0091 §2.5）
//   - hidden 双闸口：execute_tool_calls（harness）与 node_executor（DSL act）；错误码与「未注册」相同
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "agenticdsl/tools/tool_declarations.h"
#include "common/tools/registry.h"

#include <string>
#include <unordered_map>
#include <vector>

using agenticdsl::ToolExposure;
using agenticdsl::ToolMetadata;

namespace {

ToolMetadata make_meta(const std::string& name, ToolExposure exposure,
                       bool with_schema = true) {
  ToolMetadata meta{};
  meta.name = name;
  meta.description = "tool " + name;
  meta.domain = "test";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.exposure = exposure;
  if (with_schema) {
    meta.input_schema = nlohmann::json{{"type", "object"},
                                       {"properties", nlohmann::json::object()}};
  }
  return meta;
}

void add_tool(agenticdsl::ToolRegistry& registry, const std::string& name,
              ToolExposure exposure, bool with_schema = true) {
  registry.register_tool_function(
      name, make_meta(name, exposure, with_schema),
      [name](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ok", true}, {"tool", name}};
      });
}

std::vector<std::string> names_of(const std::vector<agenticdsl::ToolSpec>& specs) {
  std::vector<std::string> out;
  out.reserve(specs.size());
  for (const auto& s : specs) out.push_back(s.name);
  return out;
}

}  // namespace

TEST_CASE("exposure: 55 tools with 35 deferred yields a small declaration set",
          "[tool-exposure][tiering]") {
  agenticdsl::ToolRegistry registry;   // 注意：构造时自带 3 个内建工具 ⇒ 用显式白名单限定范围
  std::vector<std::string> wanted;
  int direct = 0;
  for (int i = 0; i < 55; ++i) {
    const bool is_deferred = (i % 5 != 0);  // 44 deferred
    const auto name = "tool_" + std::to_string(i);
    add_tool(registry, name,
             is_deferred ? ToolExposure::kDeferred : ToolExposure::kDirect);
    wanted.push_back(name);
    if (!is_deferred) ++direct;
  }

  auto decl = agenticdsl::build_tool_declarations(registry, wanted);

  REQUIRE(decl.ok());
  REQUIRE(decl.declared.size() == static_cast<size_t>(direct));
  REQUIRE(decl.declared.size() <= 20);
  REQUIRE(decl.deferred.size() == 44);
  REQUIRE(decl.hidden.empty());
  // 索引条目只有 name + description：结构体里根本没有 schema 槽位
  for (const auto& entry : decl.deferred) {
    REQUIRE_FALSE(entry.name.empty());
    REQUIRE_FALSE(entry.description.empty());
  }
}

TEST_CASE("exposure: hidden tools never appear in declarations or index",
          "[tool-exposure][hidden]") {
  agenticdsl::ToolRegistry registry;
  add_tool(registry, "visible", ToolExposure::kDirect);
  add_tool(registry, "later", ToolExposure::kDeferred);
  add_tool(registry, "internal/secret", ToolExposure::kHidden);

  auto decl = agenticdsl::build_tool_declarations(
      registry, {"visible", "later", "internal/secret"});

  REQUIRE(names_of(decl.declared) == std::vector<std::string>{"visible"});
  REQUIRE(decl.deferred.size() == 1);
  REQUIRE(decl.deferred[0].name == "later");
  REQUIRE(decl.hidden == std::vector<std::string>{"internal/secret"});
}

TEST_CASE("exposure: calling a hidden tool is rejected like an unknown tool",
          "[tool-exposure][hidden][executor]") {
  agenticdsl::ToolRegistry registry;
  add_tool(registry, "internal/secret", ToolExposure::kHidden);
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();

  std::vector<std::string> topics;
  bus->subscribe("tool.execution.end", [&](const agenticdsl::BusEvent& e) {
    topics.push_back(e.topic);
    REQUIRE(e.payload.data.contains("error_code"));
  });

  auto batch = agenticdsl::execute_tool_calls(
      registry, {agenticdsl::ToolCall{"c1", "internal/secret", "{}"}}, "s1", bus.get(),
      [&registry](const std::string& name) {
        for (const auto& [n, meta] : registry.list_metadata()) {
          if (n == name) return meta.exposure == ToolExposure::kHidden;
        }
        return false;
      });
  bus->wait_for_drain();

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE_FALSE(batch.outcomes[0].ok());
  // 与「未注册」同码：模型不得区分「被隐藏」与「不存在」
  REQUIRE(batch.outcomes[0].result.error_code == agenticdsl::ErrorCode::ToolNotRegistered);
  REQUIRE(topics.size() == 1);  // tool.execution.end 仍然发出
}

TEST_CASE("exposure: whitelisting a deferred tool does not leak its schema",
          "[tool-exposure][whitelist]") {
  agenticdsl::ToolRegistry registry;
  add_tool(registry, "later", ToolExposure::kDeferred);

  auto decl = agenticdsl::build_tool_declarations(registry, {"later"});

  REQUIRE(decl.declared.empty());
  REQUIRE(decl.deferred.size() == 1);
  REQUIRE(decl.deferred[0].name == "later");
  REQUIRE(decl.missing.empty());
}

TEST_CASE("exposure: whitelisting a hidden tool reports hidden, not missing",
          "[tool-exposure][whitelist][hidden]") {
  agenticdsl::ToolRegistry registry;
  add_tool(registry, "internal/secret", ToolExposure::kHidden);

  auto decl = agenticdsl::build_tool_declarations(registry, {"internal/secret"});

  REQUIRE(decl.declared.empty());
  REQUIRE(decl.hidden == std::vector<std::string>{"internal/secret"});
  REQUIRE(decl.missing.empty());  // 已注册 ⇒ 不算缺失
  REQUIRE(decl.ok());
}

TEST_CASE("exposure: default policy keeps the pre-1.4 declaration set",
          "[tool-exposure][regression]") {
  agenticdsl::ToolRegistry registry;
  for (const char* n : {"a/one", "b/two", "c/three"}) {
    add_tool(registry, n, ToolExposure::kDirect);
  }
  // 期望基线 = registry 的 metadata 名字序（= 引入 exposure 前的「全部」语义）
  std::vector<std::string> baseline;
  for (const auto& [n, meta] : registry.list_metadata()) {
    (void)meta;
    baseline.push_back(n);
  }

  auto decl = agenticdsl::build_tool_declarations(registry, {});

  REQUIRE(names_of(decl.declared) == baseline);
  REQUIRE(decl.deferred.empty());
  REQUIRE(decl.hidden.empty());
  REQUIRE(decl.missing.empty());
}

TEST_CASE("exposure: legacy strict=false still reports missing without failing",
          "[tool-exposure][legacy]") {
  agenticdsl::ToolRegistry registry;
  add_tool(registry, "a/one", ToolExposure::kDirect);

  auto decl = agenticdsl::build_tool_declarations(
      registry, {"a/one", "code_review/run"}, /*strict=*/false);

  REQUIRE_FALSE(decl.missing.empty());
  REQUIRE(decl.missing[0] == "code_review/run");
  REQUIRE(decl.ok());  // legacy 语义：缺失只回报，不失败
  REQUIRE(decl.error_message().find("code_review/run") != std::string::npos);
}
