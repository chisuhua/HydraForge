// tests/test_tool_result_chain.cpp
// Pi #37 / #38（ADR-0091 §6.1）：ToolResult 的结构化扩展与工具调用链。
//
// 覆盖：
//  - #37 usage / details：末尾追加字段，走 JSON 往返；缺省时**不出现**在序列化结果里
//  - #37 回填消息形状不变：role:"tool" 的 content 仍是 {ok, data, meta}（provider 只接受字符串）
//  - #38 顶层调用链 ID = `<session>:<tool_call_id>`
//  - #38 嵌套调用继承父链 ID（不另起一条链）
//  - #38 嵌套调用的 token 用量向父级累加（父级 ToolResult::usage 含子调用）
#include "catch_amalgamated.hpp"

#include "agenticdsl/tools/tool_call_executor.h"
#include "agenticdsl/tools/tool_chain.h"
#include "common/tools/registry.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace {

agenticdsl::ToolMetadata make_meta(const std::string& name) {
  agenticdsl::ToolMetadata meta{};
  meta.name = name;
  meta.description = name + " test tool";
  meta.domain = "demo";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  return meta;
}

}  // namespace

TEST_CASE("ToolResult carries usage / details / chain_id through JSON",
          "[tool-result][pi-37][pi-38]") {
  agenticdsl::ToolResult r = agenticdsl::ToolResult::success(nlohmann::json{{"v", 1}});
  r.usage = agenticdsl::ToolUsage{7, 9};
  r.details = nlohmann::json{{"nested_calls", nlohmann::json::array({"inner-1"})}};
  r.chain_id = std::string("sess:call-1");

  const auto j = r.to_json();
  REQUIRE(j["usage"]["tokens_in"] == 7);
  REQUIRE(j["usage"]["tokens_out"] == 9);
  REQUIRE(j["details"]["nested_calls"][0] == "inner-1");
  REQUIRE(j["chain_id"] == "sess:call-1");

  const auto back = agenticdsl::ToolResult::from_json(j);
  REQUIRE(back.ok);
  REQUIRE(back.usage.has_value());
  REQUIRE(back.usage->tokens_in == 7);
  REQUIRE(back.usage->tokens_out == 9);
  REQUIRE(back.details.has_value());
  REQUIRE(back.chain_id.value() == "sess:call-1");

  // 缺省时字段不出现（旧消费方看到的形状不变）
  const auto bare = agenticdsl::ToolResult::success(nlohmann::json{{"v", 2}}).to_json();
  REQUIRE_FALSE(bare.contains("usage"));
  REQUIRE_FALSE(bare.contains("details"));
  REQUIRE_FALSE(bare.contains("chain_id"));
}

TEST_CASE("top-level tool call gets a chain id derived from session and call id",
          "[tool-result][pi-38]") {
  agenticdsl::ToolRegistry registry;
  registry.register_tool_function(
      "demo/leaf", make_meta("demo/leaf"),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ok", true}, {"value", 42}};
      });

  const auto batch = agenticdsl::execute_tool_calls(
      registry, {agenticdsl::ToolCall{"call-7", "demo/leaf", "{}"}}, "sess");

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE(batch.outcomes[0].result.ok);
  REQUIRE(batch.outcomes[0].result.chain_id.has_value());
  REQUIRE(batch.outcomes[0].result.chain_id.value() == "sess:call-7");
  // 回填消息形状不变：只有 ok / data / meta
  const auto msg = nlohmann::json::parse(batch.tool_messages[0].content);
  REQUIRE(msg.contains("ok"));
  REQUIRE(msg.contains("data"));
  REQUIRE(msg.contains("meta"));
  REQUIRE_FALSE(msg.contains("usage"));
  REQUIRE_FALSE(msg.contains("chain_id"));
}

TEST_CASE("nested tool calls inherit the parent chain id and accumulate usage",
          "[tool-result][pi-37][pi-38]") {
  agenticdsl::ToolRegistry registry;
  registry.register_tool_function(
      "demo/leaf", make_meta("demo/leaf"),
      [](const std::unordered_map<std::string, std::string>&) {
        // #37：工具用返回 JSON 的 `usage` / `details` 键自带用量与附加信息
        return nlohmann::json{{"ok", true},
                              {"value", 42},
                              {"usage", {{"tokens_in", 3}, {"tokens_out", 5}}},
                              {"details", {{"kind", "leaf"}}}};
      });

  std::vector<std::string> nested_chain_ids;
  registry.register_tool_function(
      "demo/outer", make_meta("demo/outer"),
      [&registry, &nested_chain_ids](const std::unordered_map<std::string, std::string>&) {
        // 嵌套调用：工具内部再发起一次工具调用（子引擎形态）。同线程 ⇒ 继承父链 ID。
        const auto inner = agenticdsl::execute_tool_calls(
            registry, {agenticdsl::ToolCall{"inner-1", "demo/leaf", "{}"}}, "sess");
        nested_chain_ids.push_back(inner.outcomes[0].result.chain_id.value_or("<none>"));
        return nlohmann::json{{"ok", true}, {"nested_ok", inner.outcomes[0].result.ok}};
      });

  const auto batch = agenticdsl::execute_tool_calls(
      registry, {agenticdsl::ToolCall{"outer-1", "demo/outer", "{}"}}, "sess");

  REQUIRE(batch.outcomes.size() == 1);
  const auto& outer = batch.outcomes[0].result;
  REQUIRE(outer.ok);
  // #38：嵌套调用不另起链 —— 与父级同一个 chain id
  REQUIRE(nested_chain_ids.size() == 1);
  REQUIRE(nested_chain_ids[0] == "sess:outer-1");
  REQUIRE(outer.chain_id.value() == "sess:outer-1");
  // #37/#38：子调用的 token 用量向父级累加
  REQUIRE(outer.usage.has_value());
  REQUIRE(outer.usage->tokens_in == 3);
  REQUIRE(outer.usage->tokens_out == 5);
  // 嵌套调用不产生额外的回填消息（transcript 只有顶层这一条）
  REQUIRE(batch.tool_messages.size() == 1);
}

TEST_CASE("tool_chain scope restores the parent chain after a nested call",
          "[tool-result][pi-38]") {
  using agenticdsl::tool_chain::Scope;

  REQUIRE(agenticdsl::tool_chain::current_id().empty());
  {
    Scope outer("chain-A");
    REQUIRE(agenticdsl::tool_chain::current_id() == "chain-A");
    agenticdsl::tool_chain::add_usage(2, 0);
    {
      Scope inner("");  // 空 id ⇒ 继承父链
      REQUIRE(agenticdsl::tool_chain::current_id() == "chain-A");
      agenticdsl::tool_chain::add_usage(0, 4);
    }
    // 子作用域的用量合并进父帧
    const auto acc = outer.accumulated();
    REQUIRE(acc.tokens_in == 2);
    REQUIRE(acc.tokens_out == 4);
  }
  REQUIRE(agenticdsl::tool_chain::current_id().empty());
}
