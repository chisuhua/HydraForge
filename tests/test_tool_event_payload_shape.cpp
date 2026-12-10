// tests/test_tool_event_payload_shape.cpp
// 功能描述：`tool.execution.*` 事件的 `session_id` **唯一位置 = meta**（工作项 ①）
//
// 覆盖映射（proposal AC）：
//   AC-1 三个事件（start / end / update）的 args 侧**不再有** session_id，meta 侧有
//   AC-2 缺省语义 = **空则省略键**（空 session id ⇒ meta 里没有该键，而非空串）
//   AC-3 消费方（`otel_exporter`）从 meta 取到 session_id
//
// ⚠️ 本文件只管 `tool.execution.*` 三个事件；**其他事件族**（`llm.response` /
//    `context.compact.*` …）的 `session_id` 仍在 args —— 那是另一个族，不在归一范围。
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/contract/i_stream_redactor.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "common/tools/registry.h"
#include "common/tools/tool_coordinator.h"

#include <mutex>
#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

struct EventShape {
  std::string topic;
  bool args_has_session = false;
  bool meta_has_session = false;
  std::string meta_session;
};

ToolMetadata meta_for(const std::string& name) {
  ToolMetadata m;
  m.name = name;
  m.description = "shape test tool";
  m.domain = "test";
  m.category = ToolCategory::ReadOnly;
  m.min_layer = LayerProfile::Workflow;
  m.allowed_layers = {LayerProfile::Workflow};
  m.sensitive_output = false;  // 显式表态非敏感（否则会被 fail-closed 抑制）
  return m;
}

}  // namespace

TEST_CASE("tool.execution events carry session_id in meta only", "[policy][payload]") {
  ToolRegistry reg;
  reg.register_tool_function_contextual("t.shape", meta_for("t.shape"),
      [](const std::unordered_map<std::string, std::string>&, const ToolCallContext& ctx) {
        if (ctx.stream_chunk) ctx.stream_chunk("chunk");
        return nlohmann::json{{"ok", true}};
      });

  auto bus = std::make_shared<InMemoryBus>();
  std::vector<EventShape> shapes;
  std::mutex mu;
  auto collect = [&](const BusEvent& ev) {
    std::lock_guard<std::mutex> lock(mu);
    EventShape s;
    s.topic = ev.topic;
    s.args_has_session =
        ev.payload.data.is_object() && ev.payload.data.contains("session_id");
    if (ev.payload.meta.is_object() && ev.payload.meta.contains("session_id") &&
        ev.payload.meta["session_id"].is_string()) {
      s.meta_has_session = true;
      s.meta_session = ev.payload.meta["session_id"].get<std::string>();
    }
    shapes.push_back(s);
  };
  bus->subscribe("tool.execution.start", collect);
  bus->subscribe("tool.execution.end", collect);
  bus->subscribe("tool.execution.update", collect);

  execute_tool_calls(reg, {ToolCall{"c1", "t.shape", "{}"}}, "sess-shape", bus.get());
  bus->wait_for_drain();

  std::lock_guard<std::mutex> lock(mu);
  REQUIRE(shapes.size() >= 3);  // start + update + end
  bool saw_start = false, saw_update = false, saw_end = false;
  for (const auto& s : shapes) {
    // AC-1：args 侧**不得**有 session_id
    REQUIRE_FALSE(s.args_has_session);
    // AC-2：meta 侧有（非空 session id ⇒ 必须写）
    REQUIRE(s.meta_has_session);
    REQUIRE(s.meta_session == "sess-shape");
    if (s.topic == "tool.execution.start") saw_start = true;
    if (s.topic == "tool.execution.update") saw_update = true;
    if (s.topic == "tool.execution.end") saw_end = true;
  }
  REQUIRE(saw_start);
  REQUIRE(saw_update);   // ⚠️ update 是独立构造的（不走 emit_tool_event）⇒ 必须单独覆盖
  REQUIRE(saw_end);
}

TEST_CASE("empty session id yields no session_id key at all", "[policy][payload]") {
  ToolRegistry reg;
  reg.register_tool_function_contextual("t.shape2", meta_for("t.shape2"),
      [](const std::unordered_map<std::string, std::string>&, const ToolCallContext&) {
        return nlohmann::json{{"ok", true}};
      });

  auto bus = std::make_shared<InMemoryBus>();
  std::vector<EventShape> shapes;
  std::mutex mu;
  bus->subscribe("tool.execution.start", [&](const BusEvent& ev) {
    std::lock_guard<std::mutex> lock(mu);
    EventShape s;
    s.topic = ev.topic;
    s.args_has_session =
        ev.payload.data.is_object() && ev.payload.data.contains("session_id");
    if (ev.payload.meta.is_object() && ev.payload.meta.contains("session_id")) {
      s.meta_has_session = true;
    }
    shapes.push_back(s);
  });

  // session id 留空
  execute_tool_calls(reg, {ToolCall{"c1", "t.shape2", "{}"}}, "", bus.get());
  bus->wait_for_drain();

  std::lock_guard<std::mutex> lock(mu);
  REQUIRE_FALSE(shapes.empty());
  for (const auto& s : shapes) {
    REQUIRE_FALSE(s.args_has_session);
    // AC-2：键**缺席**（不是空串）—— 「没有 session」≠「session 是空串」
    REQUIRE_FALSE(s.meta_has_session);
  }
}

// ── Coordinator 路径（DSL + coordinator）：同一形状要求 ─────────────────────────
TEST_CASE("coordinator path carries session_id in meta only", "[policy][payload]") {
  ToolRegistry reg;
  reg.register_tool_function_contextual("t.coord", meta_for("t.coord"),
      [](const std::unordered_map<std::string, std::string>&, const ToolCallContext& ctx) {
        if (ctx.stream_chunk) ctx.stream_chunk("chunk");
        return nlohmann::json{{"ok", true}};
      });

  auto bus = std::make_shared<InMemoryBus>();
  std::vector<EventShape> shapes;
  std::mutex mu;
  auto collect = [&](const BusEvent& ev) {
    std::lock_guard<std::mutex> lock(mu);
    EventShape s;
    s.topic = ev.topic;
    s.args_has_session =
        ev.payload.data.is_object() && ev.payload.data.contains("session_id");
    if (ev.payload.meta.is_object() && ev.payload.meta.contains("session_id") &&
        ev.payload.meta["session_id"].is_string()) {
      s.meta_has_session = true;
      s.meta_session = ev.payload.meta["session_id"].get<std::string>();
    }
    shapes.push_back(s);
  };
  bus->subscribe("tool.execution.start", collect);
  bus->subscribe("tool.execution.end", collect);
  bus->subscribe("tool.execution.update", collect);

  // policy = nullptr ⇒ 走「无策略路径」；callback = nullptr（默认放行）
  ToolCoordinator coord(reg, nullptr, nullptr, bus);
  ToolCallContext ctx;
  ctx.session_id = "sess-coord";
  ctx.caller_layer = "workflow";
  ctx.stream_counters = std::make_shared<StreamGateCounters>();
  coord.execute(meta_for("t.coord"), ctx, {{"x", "1"}});
  bus->wait_for_drain();

  std::lock_guard<std::mutex> lock(mu);
  REQUIRE_FALSE(shapes.empty());
  for (const auto& s : shapes) {
    REQUIRE_FALSE(s.args_has_session);
    REQUIRE(s.meta_has_session);
    REQUIRE(s.meta_session == "sess-coord");
  }
}
