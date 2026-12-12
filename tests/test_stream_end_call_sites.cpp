// tests/test_stream_end_call_sites.cpp
// 功能描述：ADR-0072 D5 的守卫 —— `on_stream_end` 在**每个调用点**的调用义务。
//
// 覆盖映射（change 2026-12-12-adr0072-post-hook-stream-impl 的 AC-2/AC-3/AC-4）：
//   R1（`ToolRegistry::call_tool_with_context`）：
//     - 恰好一次；
//     - tail 过 `redact` 后作为最后一帧外发，`emitted+1`；
//     - tail 被拒 ⇒ `rejected+1` 且不外发；
//     - 无 redactor（态②/③）⇒ **不调**；
//     - 无消费者（`stream_chunk` 为空）⇒ **不调**。
//   R2 / R3 / R5（`NodeExecutor`）见文件后半（含 R3 取消分支、R4 不调）。
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/i_stream_redactor.h"
#include "common/policy/execution_policy.h"
#include "common/tools/registry.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

class RecordingRedactor : public IStreamRedactor {
 public:
  int redact_calls = 0;
  int end_calls = 0;
  bool emit_tail = false;    // on_stream_end 是否交出 tail
  bool reject_tail = false;  // redact 是否拒绝 tail（按内容匹配）
  std::string tail_payload = "TAIL";

  bool redact(std::string& chunk, const RedactionContext&) override {
    ++redact_calls;
    if (reject_tail && chunk == tail_payload) return false;
    return true;
  }
  bool on_stream_end(std::string& tail, const RedactionContext&) override {
    ++end_calls;
    if (!emit_tail) return false;
    tail = tail_payload;
    return true;
  }
};

ToolMetadata make_meta(const std::string& name, std::optional<bool> sens) {
  ToolMetadata m;
  m.name = name;
  m.domain = "test";
  m.category = ToolCategory::ReadOnly;
  m.sensitive_output = sens;
  return m;
}

const std::optional<bool> kNotSensitive = false;   // 显式非敏感（唯一放行通道）
const std::optional<bool> kSensitive = true;      // 显式敏感

struct R1Fixture {
  ToolRegistry reg;
  RecordingRedactor redactor;
  std::vector<std::string> out;
  std::shared_ptr<StreamGateCounters> counters = std::make_shared<StreamGateCounters>();
  std::shared_ptr<ToolCallContext> ctx = std::make_shared<ToolCallContext>();

  explicit R1Fixture(std::optional<bool> sens = kNotSensitive,
                     bool with_redactor = true, bool with_consumer = true) {
    if (with_redactor) ctx->stream_redactor = &redactor;
    ctx->stream_counters = counters;
    if (with_consumer) {
      ctx->stream_chunk = [this](std::string c) { out.push_back(std::move(c)); };
    }
    reg.register_tool_function_contextual(
        "probe", make_meta("probe", sens),
        [](const std::unordered_map<std::string, std::string>&,
           const ToolCallContext&) -> nlohmann::json {
          return nlohmann::json{{"ok", true}};  // 工具不产流 ⇒ 只有 tail 可能外发
        });
  }
};

}  // namespace

// ── R1：恰好一次 ─────────────────────────────────────────────────────
TEST_CASE("R1 calls on_stream_end exactly once after the tool returns",
          "[stream_end][r1]") {
  R1Fixture f;
  auto r = f.reg.call_tool_with_context("probe", {}, *f.ctx);
  CHECK(r.contains("ok"));
  CHECK(f.redactor.end_calls == 1);
  CHECK(f.out.empty());  // 无 tail ⇒ 不外发
}

// ── R1：tail 通过 ⇒ 作为最后一帧外发 + emitted+1 ──────────────────────
TEST_CASE("R1 forwards the reducer tail and counts it as emitted",
          "[stream_end][r1][tail]") {
  R1Fixture f;
  f.redactor.emit_tail = true;
  auto r = f.reg.call_tool_with_context("probe", {}, *f.ctx);
  CHECK(r.contains("ok"));
  CHECK(f.redactor.end_calls == 1);
  REQUIRE(f.out.size() == 1);
  CHECK(f.out[0] == "TAIL");
  CHECK(f.counters->emitted.load() == 1);
  CHECK(f.counters->rejected.load() == 0);
  CHECK(f.counters->offered.load() == 0);  // tail 不计 offered（那是工具回调次数）
}

// ── R1：tail 被拒 ⇒ rejected+1 且不外发 ─────────────────────────────
TEST_CASE("R1 drops a rejected reducer tail and counts it as rejected",
          "[stream_end][r1][tail]") {
  R1Fixture f;
  f.redactor.emit_tail = true;
  f.redactor.reject_tail = true;
  auto r = f.reg.call_tool_with_context("probe", {}, *f.ctx);
  CHECK(r.contains("ok"));
  CHECK(f.out.empty());
  CHECK(f.counters->emitted.load() == 0);
  CHECK(f.counters->rejected.load() == 1);
}

// ── R1：无 redactor（态②/③）⇒ 不调 ─────────────────────────────────
TEST_CASE("R1 does not call on_stream_end without a redactor",
          "[stream_end][r1][precondition]") {
  R1Fixture f{kSensitive, /*with_redactor=*/false};
  auto r = f.reg.call_tool_with_context("probe", {}, *f.ctx);
  CHECK(r.contains("ok"));
  CHECK(f.redactor.end_calls == 0);
  CHECK(f.redactor.redact_calls == 0);
}

// ── R1：无消费者 ⇒ 不调 ─────────────────────────────────────────────
TEST_CASE("R1 does not call on_stream_end without a consumer",
          "[stream_end][r1][precondition]") {
  R1Fixture f{kNotSensitive, /*with_redactor=*/true, /*with_consumer=*/false};
  auto r = f.reg.call_tool_with_context("probe", {}, *f.ctx);
  CHECK(r.contains("ok"));
  CHECK(f.redactor.end_calls == 0);
}

// ═══════════════════════════════════════════════════════════════════════
// R2 / R3 / R5（`NodeExecutor` 侧）—— 复用 `test_dsl_call_realtime_streaming` 的模式
// ═══════════════════════════════════════════════════════════════════════

#include "agenticdsl/contract/itool_registry_streaming.h"
#include "common/llm/llm_tool.h"
#include "common/runtime/stream_handle.h"
#include "modules/executor/node_executor.h"

namespace {

class ControlledStreamingTool : public ILLMTool, public ILLMToolStreaming {
 public:
  std::vector<std::string> chunks = {"Hello", " world"};
  bool streaming_capable = true;
  bool cancel_outcome = false;

  LLMResult generate(const std::string&, const LLMParams& = {}) override {
    LLMResult r;
    r.success = true;
    for (const auto& c : chunks) r.text += c;
    return r;
  }
  bool is_available() const override { return true; }
  std::string name() const override { return "controlled-streaming-tool"; }

  LlmStreamOutcome generate_stream_delta(const std::string&, const LLMParams&,
                                         const std::function<void(std::string)>& on_chunk) override {
    LlmStreamOutcome out;
    out.mode = LlmDeliveryMode::kLiveDelta;
    for (const auto& c : chunks) on_chunk(c);
    if (cancel_outcome) {
      out.ok = false;
      out.cancelled = true;
      out.error = "cancelled by caller";
      return out;
    }
    out.ok = true;
    return out;
  }
};

class StreamingTestRegistry : public IToolRegistry, public IToolRegistryStreaming {
 public:
  ControlledStreamingTool tool;

  bool has_tool(const std::string& name) const override { return name == tool.name(); }
  nlohmann::json call_tool(const std::string& name,
                           const std::unordered_map<std::string, std::string>&) override {
    return nlohmann::json{{"success", name == tool.name()}};
  }
  std::vector<std::string> list_tools() const override { return {tool.name()}; }
  std::vector<std::pair<std::string, ToolMetadata>> list_metadata() const override {
    ToolMetadata m;
    m.name = tool.name();
    m.category = ToolCategory::ReadOnly;
    return {{m.name, m}};
  }
  void register_tool_function(std::string, ToolMetadata, ToolFunc) override {}
  void unregister_tool_function(const std::string&) override {}
  void register_llm_tool(std::string, std::unique_ptr<ILLMTool>, const LLMParams& = {}) override {}
  bool is_llm_tool(const std::string& name) const override { return name == tool.name(); }
  nlohmann::json call_llm_tool(const std::string& name, const std::string& prompt,
                               const LLMParams& = {}) override {
    if (name != tool.name()) return nlohmann::json{{"success", false}};
    const auto r = tool.generate(prompt);
    return nlohmann::json{{"success", r.success}, {"text", r.text}};
  }
  const LLMParams& get_llm_params(const std::string&) const override { return params_; }
  void set_cost_callback(CostCallback) override {}

  bool supports_llm_streaming(const std::string& name) const override {
    return tool.streaming_capable && name == tool.name();
  }
  LlmStreamOutcome call_llm_tool_stream(const std::string& name, const std::string& prompt,
                                       const LLMParams& params,
                                       const std::function<void(std::string)>& on_chunk) override {
    if (name != tool.name()) return LlmStreamOutcome{false, "not found", 0, LlmDeliveryMode::kOneShot, false};
    return tool.generate_stream_delta(prompt, params, on_chunk);
  }

 private:
  LLMParams params_{};
};

DSLNode make_dsl_node(const std::string& tool_name) {
  DSLNode node("/main/llm", "hello", tool_name, LLMParams{}, {"out"}, {});
  node.metadata["stream"] = true;
  return node;
}

}  // namespace

TEST_CASE("R2 calls on_stream_end once for dsl_call V1 replay", "[stream_end][r2]") {
  StreamingTestRegistry reg;
  reg.tool.streaming_capable = false;  // ⇒ 走 dsl_call 回放
  NodeExecutor exec(reg);
  BufferedStreamHandle sink;
  exec.set_stream_sink(&sink);
  RecordingRedactor redactor;
  exec.set_stream_redactor(&redactor);

  DSLNode node = make_dsl_node(reg.tool.name());
  Context ctx;
  exec.execute_node(&node, ctx);
  CHECK(redactor.end_calls == 1);
}

TEST_CASE("R3 calls on_stream_end once for live dsl_call streaming", "[stream_end][r3]") {
  StreamingTestRegistry reg;
  reg.tool.streaming_capable = true;  // ⇒ 真流式
  NodeExecutor exec(reg);
  BufferedStreamHandle sink;
  exec.set_stream_sink(&sink);
  RecordingRedactor redactor;
  exec.set_stream_redactor(&redactor);

  DSLNode node = make_dsl_node(reg.tool.name());
  Context ctx;
  exec.execute_node(&node, ctx);
  // R4（编码器尾帧）不调 ⇒ 总计数仍是 1（不是 2）
  CHECK(redactor.end_calls == 1);
}

TEST_CASE("R3 flushes the carry on the cancellation path too", "[stream_end][r3][cancel]") {
  StreamingTestRegistry reg;
  reg.tool.streaming_capable = true;
  reg.tool.cancel_outcome = true;
  NodeExecutor exec(reg);
  BufferedStreamHandle sink;
  exec.set_stream_sink(&sink);
  RecordingRedactor redactor;
  exec.set_stream_redactor(&redactor);

  DSLNode node = make_dsl_node(reg.tool.name());
  Context ctx;
  REQUIRE_THROWS_AS(exec.execute_node(&node, ctx), std::runtime_error);
  // 取消分支必须在 close 前 flush（改了顺序就会掉到 0）
  CHECK(redactor.end_calls == 1);
}

#include "core/types/node.h"

TEST_CASE("R5 calls on_stream_end once for tool_call V1 replay", "[stream_end][r5]") {
  StreamingTestRegistry reg;
  NodeExecutor exec(reg);
  BufferedStreamHandle sink;
  exec.set_stream_sink(&sink);
  RecordingRedactor redactor;
  exec.set_stream_redactor(&redactor);

  ToolCallNode node("/main/tool", reg.tool.name(), {}, {"out"});
  node.metadata["stream"] = true;
  Context ctx;
  exec.execute_node(&node, ctx);
  CHECK(redactor.end_calls == 1);
}
