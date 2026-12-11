// tests/test_dsl_call_realtime_streaming.cpp
// 功能描述：`dsl_call` 真流式守卫（change 2026-12-11-dsl-call-realtime-streaming，工作项 ③）
//
// 覆盖映射（proposal AC）：
//   AC-1  既有 LLM 工具（**不实现** `ILLMToolStreaming`）⇒ 走既有一次性路径，**零改动**
//   AC-3  真流式：**首个 chunk 早于终态**（受控时序判别力点）
//   AC-3  累加得**正确全文**（终态语义不变）
//   AC-4  流式 chunk **过脱敏闸**
//   AC-5  Q3①：sink 收到的字节拼起来 == `nlohmann::json(full).dump()`（逐字节）
//   AC-5  Q5：整份纯空白 ⇒ **零 chunk 外发** + 抛错；失败 ⇒ 已发部分保留 + `close(error)`
//
// ⚠️ **判别力点必须用受控时序**（oracle 指出「首个 chunk 早于终态」不够 —— 若「终态」指
//    `close()` 或 `execute_node` 返回，**回放同样满足**）⇒ 工具在交出首块后**暂停**，
//    由测试在该刻检查 sink 是否已收到首块 ⇒ 回放路径**不可能**满足 ⇒ 突变体必红。
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/i_stream_redactor.h"
#include "agenticdsl/contract/itool_registry.h"
#include "agenticdsl/contract/itool_registry_streaming.h"
#include "common/llm/llm_tool.h"
#include "common/runtime/stream_handle.h"
#include "modules/executor/node_executor.h"

#include <functional>
#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

// ── 受控的流式 LLM 工具：交出首块后**暂停**，交给测试检查 ──────────────────────
class ControlledStreamingTool : public ILLMTool, public ILLMToolStreaming {
 public:
  std::vector<std::string> chunks;
  /// 测试钩子：在**首块已交付**之后被调用（此时流尚未结束）
  std::function<void()> after_first_chunk;
  /// 是否实现真流式（false ⇒ 模拟「不支持流式的既有工具」）
  bool streaming_capable = true;
  /// 取消型结果（true ⇒ 交出 chunks 后返回 cancelled=true / ok=false）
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
    for (std::size_t i = 0; i < chunks.size(); ++i) {
      on_chunk(chunks[i]);
      if (i == 0 && after_first_chunk) after_first_chunk();
    }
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

// ── 测试用注册表：实现 IToolRegistry（8 个纯虚）+ IToolRegistryStreaming（2 个）──
class StreamingTestRegistry : public IToolRegistry, public IToolRegistryStreaming {
 public:
  ControlledStreamingTool tool;

  bool has_tool(const std::string& name) const override { return name == tool.name(); }
  nlohmann::json call_tool(const std::string& name,
                           const std::unordered_map<std::string, std::string>& args) override {
    (void)args;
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
    if (name != tool.name()) {
      return nlohmann::json{{"success", false}, {"error", "not found"}};
    }
    // ⚠️ 回退路径依赖这里返回**真实全文**（否则会撞上「空响应」检查而抛错）
    const auto r = tool.generate(prompt);
    return nlohmann::json{{"success", r.success}, {"text", r.text}};
  }
  const LLMParams& get_llm_params(const std::string&) const override { return params_; }
  void set_cost_callback(CostCallback) override {}

  // === 流式扩展 ===
  bool supports_llm_streaming(const std::string& name) const override {
    return tool.streaming_capable && name == tool.name();
  }
  LlmStreamOutcome call_llm_tool_stream(const std::string& name, const std::string& prompt,
                                       const LLMParams& params,
                                       const std::function<void(std::string)>& on_chunk) override {
    if (name != tool.name()) {
      return LlmStreamOutcome{false, "not found", 0, LlmDeliveryMode::kOneShot, false};
    }
    return tool.generate_stream_delta(prompt, params, on_chunk);
  }

 private:
  LLMParams params_{};
};

DSLNode make_dsl_node(const std::string& tool_name) {
  DSLNode node("/main/llm", "hello {name}", tool_name, LLMParams{}, {"out"}, {});
  node.metadata["stream"] = true;   // ← 触发流式分支（否则走主路径）
  return node;
}

std::string drain(BufferedStreamHandle& sink) {
  sink.close(std::nullopt);
  std::string out;
  while (auto c = sink.next(std::stop_token{})) out += *c;
  return out;
}

}  // namespace

// ── AC-3：真流式（受控时序）+ AC-3 终态全文 + AC-5 字节一致 ──────────────────
TEST_CASE("dsl_call streams live deltas (first chunk before end) and keeps terminal text",
          "[executor][dsl-call][realtime]") {
  StreamingTestRegistry reg;
  reg.tool.chunks = {"Hello", ", ", "world"};
  reg.tool.after_first_chunk = [] {};  // 占位（下面用 sink 检查代替）

  NodeExecutor executor(reg);
  BufferedStreamHandle sink;
  executor.set_stream_sink(&sink);

  // 受控时序：首块交付后**立刻**检查 sink 是否已收到 ⇒ 回放路径不可能满足
  // ⚠️ 钩子里读 sink 会**消费**队列 ⇒ 把读到的内容存下来，最终断言用「钩子读到的 + 剩余的」拼回完整
  std::string early_seen;
  reg.tool.after_first_chunk = [&] {
    while (auto c = sink.next(std::stop_token{})) early_seen += *c;
  };

  DSLNode node = make_dsl_node(reg.tool.name());
  Context ctx;
  Context result = executor.execute_node(&node, ctx);

  // ← **判别力点**：首块在流结束**之前**就已外发（钩子里读到了内容）
  // ⚠️ 回放路径（先拿全文再切片）**不可能**满足本断言 ⇒ 突变体必红。
  REQUIRE_FALSE(early_seen.empty());
  REQUIRE(result.contains("out"));
  REQUIRE(result.at("out").get<std::string>() == "Hello, world");   // 终态全文（原始）
  // Q3①：sink 收到的字节拼起来 == json(full).dump()（逐字节）
  const std::string rest = drain(sink);
  REQUIRE(early_seen + rest == nlohmann::json("Hello, world").dump());
}

// ── AC-1：既有工具（不实现流式）⇒ 走既有一次性路径，行为不变 ──────────────────
TEST_CASE("tools without streaming support fall back to the existing one-shot path",
          "[executor][dsl-call][realtime]") {
  StreamingTestRegistry reg;
  reg.tool.chunks = {"Hello", ", ", "world"};
  reg.tool.streaming_capable = false;   // ⇒ supports_llm_streaming == false

  NodeExecutor executor(reg);
  BufferedStreamHandle sink;
  executor.set_stream_sink(&sink);

  DSLNode node = make_dsl_node(reg.tool.name());
  Context ctx;
  Context result = executor.execute_node(&node, ctx);

  REQUIRE(result.at("out").get<std::string>() == "Hello, world");
  // 回退路径推的是**完整 JSON 字符串**（与既有行为一致）
  const std::string received = drain(sink);
  {
    std::string hex;
    for (unsigned char c : received) { char b[8]; snprintf(b, sizeof(b), "%02x ", c); hex += b; }
    std::string hex2;
    const auto exp = nlohmann::json("Hello, world").dump();
    for (unsigned char c : exp) { char b[8]; snprintf(b, sizeof(b), "%02x ", c); hex2 += b; }
    INFO("received hex=[" << hex << "] len=" << received.size()
         << " expected hex=[" << hex2 << "] len=" << exp.size());
  }
  REQUIRE(received == nlohmann::json("Hello, world").dump());
}

// ── AC-4：流式 chunk 过脱敏闸 ─────────────────────────────────────────────────
TEST_CASE("dsl_call streaming chunks pass through the redaction gate", "[executor][dsl-call][realtime]") {
  StreamingTestRegistry reg;
  reg.tool.chunks = {"prefix LEAK-1234567890abcdef suffix"};

  class MaskAll : public IStreamRedactor {
   public:
    bool redact(std::string& chunk, const RedactionContext&) override {
      chunk = "[MASKED]";
      return true;
    }
  } mask;

  NodeExecutor executor(reg);
  BufferedStreamHandle sink;
  executor.set_stream_sink(&sink);
  executor.set_stream_redactor(&mask);

  DSLNode node = make_dsl_node(reg.tool.name());
  Context ctx;
  executor.execute_node(&node, ctx);

  const std::string received = drain(sink);
  REQUIRE(received.find("LEAK-") == std::string::npos);
  REQUIRE(received.find("[MASKED]") != std::string::npos);
}

// ── AC-5：整份纯空白 ⇒ 零 chunk 外发 + 抛错（Q5） ─────────────────────────────
TEST_CASE("blank response yields zero chunks and an error", "[executor][dsl-call][realtime]") {
  StreamingTestRegistry reg;
  reg.tool.chunks = {"   ", "\n\t  "};

  NodeExecutor executor(reg);
  BufferedStreamHandle sink;
  executor.set_stream_sink(&sink);

  DSLNode node = make_dsl_node(reg.tool.name());
  Context ctx;
  REQUIRE_THROWS_AS(executor.execute_node(&node, ctx), std::runtime_error);

  // 零 chunk 外发（纯空白被暂存，从未释放）
  std::string seen;
  while (auto c = sink.next(std::stop_token{})) seen += *c;
  REQUIRE(seen.empty());
}

// ── C1：取消 ⇒ 可识别为 Cancelled（而非被当成正常 EOF）────────────────────────
// 背景：B3 端到端验证（2026-12-11）发现 `CloudLLMAdapter` 取消时 `error()` 为空、
//       `ProviderLLMTool` 因此把取消报成 `ok=true` ⇒ 上层无法区分「正常结束」与「用户取消」。
//       ADR-0001 明写「Cancelled 区分用户主动取消 vs 错误取消」⇒ 本用例锁该契约。
TEST_CASE("dsl_call surfaces cancellation as Cancelled, not normal EOF",
          "[executor][dsl-call][cancel]") {
  StreamingTestRegistry reg;
  reg.tool.chunks = {"partial"};
  reg.tool.cancel_outcome = true;

  NodeExecutor executor(reg);
  BufferedStreamHandle sink;
  executor.set_stream_sink(&sink);

  DSLNode node = make_dsl_node(reg.tool.name());
  Context ctx;
  REQUIRE_THROWS_AS(executor.execute_node(&node, ctx), std::runtime_error);

  // 已发部分保留（不可撤回），但终态错误码必须是 Cancelled
  const auto err = sink.error();
  REQUIRE(err.has_value());
  CHECK(err->code == LLMError::Code::Cancelled);
}
