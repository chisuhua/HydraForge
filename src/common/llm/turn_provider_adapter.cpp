// src/common/llm/turn_provider_adapter.cpp
// ITurnProvider（L3 契约）← ILLMProvider（L1）适配实现。
//
// 语义要点：
//  - 失败**不抛**：provider 返回 error / 抛异常 / messages 为空 ⇒ ok=false + error_message；
//  - 用量：provider 给出 token 数则直传；全是 0 时按字符数估算并标 estimated=true
//    （ADR-0090 §二.5「禁止写死常量」）；金额不臆造（由 CostTrackingDecorator 记账）。
#include "common/llm/turn_provider_adapter.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <stop_token>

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
      out.usage.completion_tokens = estimate_tokens(r.text.size());
      out.usage.estimated = true;
    }
    // usage.cost_usd 保持 0：金额记在 BudgetController（CostTrackingDecorator 唯一写入点）。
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
  // provider 的流式口只产出文本 delta（不承载原生 tool_calls）⇒ 带 tools 的请求回落 generate()。
  if (!request.tools.empty()) return false;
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

  TurnResponse r;
  r.ok = true;
  try {
    while (stream->is_active()) {
      if (token.stop_requested()) break;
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

  if (!r.ok) {
    out = std::move(r);
    return true;
  }
  // 流式口不提供 finish_reason/usage ⇒ 与 generate() 的「无 usage」兜底一致：估算并标 estimated。
  r.finish_reason = "stop";
  r.usage.prompt_tokens = estimate_tokens(messages_chars(request.messages));
  r.usage.completion_tokens = estimate_tokens(r.text.size());
  r.usage.estimated = true;
  out = std::move(r);
  return true;
}

}  // namespace agenticdsl
