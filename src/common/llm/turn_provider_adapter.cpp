// src/common/llm/turn_provider_adapter.cpp
// ITurnProvider（L3 契约）← ILLMProvider（L1）适配实现。
//
// 语义要点：
//  - 失败**不抛**：provider 返回 error / 抛异常 / messages 为空 ⇒ ok=false + error_message；
//  - 用量：provider 给出 token 数则直传；全是 0 时按字符数估算并标 estimated=true
//    （ADR-0090 §二.5「禁止写死常量」）；金额不臆造（由 CostTrackingDecorator 记账）。
#include "common/llm/turn_provider_adapter.h"
#include "common/llm/tool_call_stream.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <stop_token>
#include <string>

namespace agenticdsl {
namespace {

/// 粗略 token 估算：4 字符 ≈ 1 token（向上取整）。
/// 只用于「provider 不给 usage」时的兜底，且必标 estimated=true。
std::uint64_t estimate_tokens(std::size_t chars) {
  return static_cast<std::uint64_t>((chars + 3) / 4);
}

std::size_t messages_chars(const std::vector<ChatMessage>& messages) {
  std::size_t total = 0;
  for (const auto& m : messages) {
    total += m.content.size();
  }
  return total;
}

/// AC-13：completion 估算口径必须覆盖 tool name + arguments 字符数
/// （流式 / 非流式共用同一实现，口径不得分裂）。
std::size_t completion_chars(const std::string& text,
                             const std::vector<ToolCall>& tool_calls) {
  std::size_t total = text.size();
  for (const auto& tc : tool_calls) {
    total += tc.name.size() + tc.arguments.size();
  }
  return total;
}

/// TurnRequest → GenerationRequest（generate 与 generate_stream 共用同一映射，避免两处漂移）。
GenerationRequest to_generation_request(const TurnRequest& request) {
  GenerationRequest req;
  req.messages = request.messages;
  req.tools = request.tools;
  // prompt 留空：messages 非空时优先于 prompt（llm_types.h 的 GenerationRequest 契约）
  if (!request.model.empty()) {
    req.params.model = request.model;
  }
  // Pi #17：思考级别只在**显式请求**时覆盖（语义与 model 的写法对齐）。
  if (request.thinking_level.has_value()) {
    req.params.thinking_level = *request.thinking_level;
  }
  return req;
}

/// ADR-0096 D4/H3：USD 计价（与 BudgetController::cost_per_token_for 口径保持一致）。
/// 返回 (usd, known_model, zero_price)。
struct CostQuote {
  double usd = 0.0;
  bool known_model = false;
  bool zero_price = false;
};

CostQuote quote_cost_usd(const std::string& model, std::uint64_t total_tokens) {
  auto contains = [](const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
  };
  CostQuote q;
  const int tokens = static_cast<int>(total_tokens > static_cast<std::uint64_t>(INT32_MAX)
                                          ? static_cast<std::uint64_t>(INT32_MAX)
                                          : total_tokens);
  if (contains(model, "llama") || contains(model, "gguf") || contains(model, "local")) {
    q.known_model = true;
    q.zero_price = true;
    q.usd = 0.0;
    return q;
  }
  const double unit =
      contains(model, "gpt-4o-mini") ? 0.00000015
      : (contains(model, "gpt-3.5") || contains(model, "gpt-3.5-turbo")) ? 0.000002
      : contains(model, "gpt-4") ? 0.00003
                                 : 0.000001;
  q.known_model = !(unit == 0.000001 &&
                    !(contains(model, "gpt-4o-mini") || contains(model, "gpt-3.5") ||
                      contains(model, "gpt-3.5-turbo") || contains(model, "gpt-4")));
  // 上面的 known_model 计算有点绕；直接显式：
  if (contains(model, "gpt-4o-mini") || contains(model, "gpt-3.5") ||
      contains(model, "gpt-3.5-turbo") || contains(model, "gpt-4")) {
    q.known_model = true;
  } else {
    q.known_model = false; // 默认价
  }
  q.usd = (tokens <= 0) ? 0.0 : unit * static_cast<double>(tokens);
  return q;
}

void fill_cost(TurnUsage& usage, const std::string& model) {
  const std::uint64_t total = usage.prompt_tokens + usage.completion_tokens;
  if (total == 0) {
    // 无 token ⇒ 无法计成本（本地 0 价模型仍属 known zero-price，但 total=0 时 cost 为 0）
    auto contains = [](const std::string& s, const std::string& sub) {
      return s.find(sub) != std::string::npos;
    };
    if (contains(model, "llama") || contains(model, "gguf") || contains(model, "local")) {
      usage.cost_usd = 0.0;
      usage.cost_known = true;
    } else {
      usage.cost_usd = 0.0;
      usage.cost_known = false;
    }
    return;
  }
  const CostQuote q = quote_cost_usd(model, total);
  usage.cost_usd = q.usd;
  usage.cost_known = q.known_model;
}

}  // namespace

TurnResponse TurnProviderAdapter::generate(const TurnRequest& request,
                                         std::stop_token token) {
  TurnResponse out;

  if (request.messages.empty()) {
    out.ok = false;
    out.error_message = "TurnRequest.messages must not be empty";
    return out;
  }

  GenerationRequest req = to_generation_request(request);

  try {
    auto result = provider_.generate(req, token);
    if (!result.has_value()) {
      out.ok = false;
      out.error_message = result.error().message.empty()
                              ? std::string("provider returned an error")
                              : result.error().message;
      return out;
    }

    const GenerationResult& r = result.value();
    out.ok = true;
    out.text = r.text;
    out.tool_calls = r.tool_calls;
    // ADR-0079 v1.3 #27：截断检测需要 provider 的原始 finish_reason（`"length"`）。
    out.finish_reason = r.finish_reason;
    // Phase 4.2 / #48：路由结果**整体拷贝**（同一类型 ⇒ 漏拷字段在结构上不可能）。
    out.routing = r.routing;

    if (r.prompt_tokens > 0 || r.completion_tokens > 0) {
      out.usage.prompt_tokens = static_cast<std::uint64_t>(r.prompt_tokens > 0 ? r.prompt_tokens : 0);
      out.usage.completion_tokens =
          static_cast<std::uint64_t>(r.completion_tokens > 0 ? r.completion_tokens : 0);
      out.usage.estimated = false;
    } else {
      out.usage.prompt_tokens = estimate_tokens(messages_chars(request.messages));
      out.usage.completion_tokens =
          estimate_tokens(completion_chars(r.text, r.tool_calls));
      out.usage.estimated = true;
    }
    // ADR-0096 D4/H3：填 USD（唯一权威源 = RunLedger；本地 CostTracker 不再由此双写）。
    fill_cost(out.usage, req.params.model);
    return out;
  } catch (const std::exception& e) {
    out.ok = false;
    out.error_message = e.what();
    return out;
  } catch (...) {
    out.ok = false;
    out.error_message = "unknown provider exception";
    return out;
  }
}

bool TurnProviderAdapter::generate_stream(const TurnRequest& request, std::stop_token token,
                                          const TurnStreamCallback& on_delta,
                                          TurnResponse& out) {
  // 开关 opt-in（默认 false ⇒ 既有非流式行为逐字不变）。
  if (!enable_streaming_) return false;
  // 请求前主判定（AC-2）：带 tools 且能力位 false ⇒ 回落 generate()（零流式请求）。
  if (!request.tools.empty() && !tool_streaming_capable_) return false;
  out = TurnResponse{};
  if (request.messages.empty()) {
    out.ok = false;
    out.error_message = "TurnRequest.messages must not be empty";
    return true;
  }

  GenerationRequest req = to_generation_request(request);
  std::unique_ptr<IGenerationStream> stream;
  try {
    stream = provider_.generate_stream(req, token);
  } catch (const std::exception& e) {
    out.ok = false;
    out.error_message = e.what();
    return true;
  } catch (...) {
    out.ok = false;
    out.error_message = "unknown provider exception";
    return true;
  }
  if (!stream) return false;  // 没有可消费的流 ⇒ 回落 generate()

  // 取流后的运行时探测（第二道保险，AC-3）：带 tools 时必须确认链上真的产片段，
  // 否则回落 generate()（不静默丢 tool_calls）。
  if (!request.tools.empty()) {
    auto* chunk_stream = dynamic_cast<IToolCallChunkStream*>(stream.get());
    if (chunk_stream == nullptr || !chunk_stream->supports_tool_call_chunks()) {
      stream.reset();
      return false;  // 回落 generate()
    }
  }

  TurnResponse r;
  r.ok = true;
  bool cancelled = false;

  // 实时 tool_call 进度（`coding-agent-toolcall-delta-progress`）：探测 L1 监听接口。
  // 只对带 tools 的请求注册（无 tools 轮零回调）；未命中 ⇒ 保持既有「循环后排空」路径。
  auto* chunk_stream = dynamic_cast<IToolCallChunkStream*>(stream.get());
  const bool chunk_stream_ok =
      chunk_stream != nullptr && chunk_stream->supports_tool_call_chunks();
  ToolCallAggregator aggregator;
  bool used_listener = false;
  IToolCallChunkStreamListener* listener_stream = nullptr;
  // 回调捕获栈上 aggregator ⇒ 返回前必须注销（不依赖 stream 生命周期）。
  struct ListenerGuard {
    IToolCallChunkStreamListener* s = nullptr;
    ~ListenerGuard() {
      if (s != nullptr) s->set_tool_call_chunk_listener(nullptr);
    }
  } listener_guard;
  if (!request.tools.empty() && chunk_stream_ok) {
    // 两件套探测：dynamic_cast 只判最外层静态类型；还必须做链内能力查询
    // （装饰器恒继承 listener 接口，内层不支持时 set 为 no-op）。
    auto* candidate =
        dynamic_cast<IToolCallChunkStreamListener*>(stream.get());
    if (candidate != nullptr &&
        candidate->supports_tool_call_chunk_listener()) {
      listener_stream = candidate;
      used_listener = true;
      listener_guard.s = listener_stream;
      auto cb = tool_call_delta_cb_;
      listener_stream->set_tool_call_chunk_listener(
          [&aggregator, cb](const ToolCallChunk& chunk) {
            aggregator.apply_chunk(chunk);
            if (!cb) return;
            // 空片段不发；首片仅带 name/id 而 arguments 为空串时照发。
            if (chunk.arguments.empty() && chunk.name.empty() &&
                chunk.id.empty()) {
              return;
            }
            ToolCallDelta delta;
            delta.index = chunk.has_index ? chunk.index : 0;
            delta.arguments_delta = chunk.arguments;
            delta.tool_call_id = chunk.id;
            delta.name = chunk.name;
            cb(delta);
          });
    }
  }

  try {
    while (stream->is_active()) {
      if (token.stop_requested()) {
        cancelled = true;
        break;
      }
      auto chunk = stream->next(token);
      if (!chunk.has_value()) break;
      r.text += *chunk;
      if (!chunk->empty()) on_delta(*chunk);
    }
    if (auto err = stream->error(); err.has_value()) {
      r.ok = false;
      r.error_message = err->message.empty() ? std::string("provider stream error") : err->message;
    }
  } catch (const std::exception& e) {
    r.ok = false;
    r.error_message = e.what();
  } catch (...) {
    r.ok = false;
    r.error_message = "unknown provider exception";
  }
  if (cancelled && r.ok) {
    r.ok = false;
    r.error_message = "cancelled by caller";
  }

  if (!r.ok) {
    out = std::move(r);
    return true;
  }

  // 聚合 tool_call 片段 + 取 finish_reason（尾块）。
  if (chunk_stream_ok) {
    if (!used_listener) {
      while (auto chunk = chunk_stream->next_chunk()) {
        aggregator.apply_chunk(*chunk);
      }
    }
    auto calls = aggregator.finish();
    if (!calls.has_value()) {
      r.ok = false;
      r.error_message = "invalid tool_call stream payload";
      out = std::move(r);
      return true;
    }
    r.tool_calls = std::move(*calls);
    if (auto fr = chunk_stream->finish_reason(); fr.has_value()) {
      r.finish_reason = *fr;
    }
  }
  if (r.finish_reason == "tool_calls" && r.tool_calls.empty()) {
    r.ok = false;
    r.error_message = "finish_reason=tool_calls but no tool_calls aggregated";
    out = std::move(r);
    return true;
  }
  if (r.finish_reason.empty()) r.finish_reason = "stop";

  // usage 估算：与 generate() 的「无 usage」兜底一致（AC-13 覆盖工具参数）。
  r.usage.prompt_tokens = estimate_tokens(messages_chars(request.messages));
  r.usage.completion_tokens = estimate_tokens(completion_chars(r.text, r.tool_calls));
  r.usage.estimated = true;
  fill_cost(r.usage, req.params.model);
  out = std::move(r);
  return true;
}

}  // namespace agenticdsl
