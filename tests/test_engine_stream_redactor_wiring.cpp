// tests/test_engine_stream_redactor_wiring.cpp
// 功能描述：DSLEngine::set_stream_redactor() 的**接线**守卫（engine → SchedulerConfig → TopoScheduler::Config
//           → ExecutionSession → NodeExecutor）。
//
// 缺陷背景（2026-12-18）：`engine.cpp` 把 `stream_redactor_` 写进 `scheduler::SchedulerConfig`，
// 但 `src/modules/scheduler/factory.cpp` 构造 `TopoScheduler::Config` 时**漏搬该字段**
// ⇒ `TopoScheduler::Config::stream_redactor` 恒为 nullptr ⇒ `NodeExecutor::stream_redactor_` 恒空
// ⇒ 敏感工具 + 无 redactor 的 fail-closed（ADR-0072 v1.1 amendment §D4）在真实 run() 里
// 变成 fail-open：未脱敏内容直接外发。
//
// 为什么必须有本文件：既有 `test_stream_redaction_gate` 只测 `NodeExecutor` 层（直接
// `set_stream_redactor`），**不经过 factory** ⇒ 该漏搬在 381 个测试全绿时依然存在。
// 本文件的判据是「经公开入口 DSLEngine::run() 后闸口确实生效」，即接线本身。

#include "catch_amalgamated.hpp"

#include "core/engine.h"
#include "common/tools/registry.h"
#include "agenticdsl/contract/i_stream_redactor.h"
#include "agenticdsl/contract/i_stream_handle.h"

#include <atomic>
#include <optional>
#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

// 记录调用并可选拒绝的 redactor
class RecordingRedactor : public IStreamRedactor {
 public:
  std::atomic<int> calls{0};
  bool reject_all = false;
  std::vector<std::string> seen;

  bool redact(std::string& chunk, const RedactionContext&) override {
    ++calls;
    seen.push_back(chunk);
    return !reject_all;
  }
  bool on_stream_end(std::string&, const RedactionContext&) override { return false; }
};

// 记录 push 内容的 sink
class RecordingSink : public IStreamHandle {
 public:
  std::vector<std::string> chunks;
  std::optional<std::string> next(std::stop_token) override { return std::nullopt; }
  bool is_active() const override { return false; }
  std::optional<LLMError> error() const override { return std::nullopt; }
  void push(std::string chunk) override { chunks.push_back(std::move(chunk)); }
  void close(std::optional<LLMError> = std::nullopt) override {}
};

std::string graph(const std::string& nodes) {
  return "### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" +
         nodes + "\n# --- END AgenticDSL ---\n```\n";
}

// 注册一个能产流的工具：tool_call 节点带 stream: true 时把 PAYLOAD 推给 stream_chunk。
// ReadOnly 类别 ⇒ 不触发审批（本测试只关心闸口接线，不引入审批变量）。
void register_streaming_tool(DSLEngine& engine, const std::string& payload) {
  ToolMetadata m;
  m.name = "t/stream";
  m.description = "test-only streaming tool";
  m.domain = "test";
  m.category = ToolCategory::ReadOnly;
  m.min_layer = LayerProfile::Workflow;
  m.approval = ApprovalPolicy{.requires_approval_in_plan = false,
                              .requires_approval_in_agent = false,
                              .requires_approval_in_yolo = false,
                              .force_approval_always = false};
  m.allowed_layers = {LayerProfile::Workflow};
  m.read_only = true;
  m.destructive = false;
  m.idempotent = true;
  m.open_world = false;
  m.sensitive_output = false;
  m.input_schema = nlohmann::json({{"type", "object"},
                                  {"properties", {{"x", {{"type", "string"}}}}}});
  engine.get_tool_registry().register_tool_function_contextual(
      "t/stream", m,
      [payload](const std::unordered_map<std::string, std::string>&, const ToolCallContext& c)
          -> nlohmann::json {
        if (c.stream_chunk) c.stream_chunk(payload);
        return {{"out", "ok"}};
      });
}

std::string streaming_graph() {
  return graph(
      "    - {id: start, type: start, next: [\"/main/tc\"]}\n"
      "    - {id: tc, type: tool_call, tool: \"t/stream\", arguments: {x: \"1\"}, output_keys: [out], stream: true}\n");
}

}  // namespace

TEST_CASE("engine.run() wires stream_redactor down to the executor",
          "[stream-redaction][wiring][engine]") {
  auto engine = DSLEngine::from_markdown(streaming_graph());
  REQUIRE(engine != nullptr);
  register_streaming_tool(*engine, "PAYLOAD-ABC");

  RecordingRedactor redactor;
  RecordingSink sink;
  engine->set_stream_redactor(&redactor);
  engine->set_stream_sink(&sink);

  auto result = engine->run(LayeredContext{});
  REQUIRE(result.success);

  // 接线判据：redactor 必须被调用（漏搬 factory 字段时恒为 0）
  CHECK(redactor.calls.load() > 0);
  // 内容判据：产出的块确实经过了 redactor
  REQUIRE(!redactor.seen.empty());
  CHECK(redactor.seen.front().find("PAYLOAD-ABC") != std::string::npos);
}

TEST_CASE("engine.run() honors a redactor that rejects chunks",
          "[stream-redaction][wiring][engine]") {
  auto engine = DSLEngine::from_markdown(streaming_graph());
  REQUIRE(engine != nullptr);
  register_streaming_tool(*engine, "SECRET-PAYLOAD");

  RecordingRedactor redactor;
  redactor.reject_all = true;
  RecordingSink sink;
  engine->set_stream_redactor(&redactor);
  engine->set_stream_sink(&sink);

  auto result = engine->run(LayeredContext{});
  REQUIRE(result.success);

  // 拒绝 = 该块不出现（不是空串占位）⇒ sink 不应收到原始内容
  CHECK(redactor.calls.load() > 0);
  for (const auto& chunk : sink.chunks) {
    CHECK(chunk.find("SECRET-PAYLOAD") == std::string::npos);
  }
}
