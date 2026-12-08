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

}  // namespace

TurnResponse TurnProviderAdapter::generate(const TurnRequest& request,
                                         std::stop_token token) {
  TurnResponse out;

  if (request.messages.empty()) {
    out.ok = false;
    out.error_message = "TurnRequest.messages must not be empty";
    return out;
  }

  GenerationRequest req;
  req.messages = request.messages;
  req.tools = request.tools;
  // prompt 留空：messages 非空时优先于 prompt（llm_types.h 的 GenerationRequest 契约）
  if (!request.model.empty()) {
    req.params.model = request.model;
  }
  // Pi #17：思考级别的传播。⚠️ 用 `if (has_value)` 只在**显式请求**时覆盖 ——
  //   语义与 `model` 的写法对齐（`if (!request.model.empty())`）。
  //   ⚠️ 注：`req.params` 是**局部默认构造**的（`GenerationRequest() = default`），
  //   **不**继承 provider 的 `config_` ⇒ 无条件赋值在「未设置」时等价于默认值。
  //   但 `if (has_value)` 让「显式请求才覆盖」逐字可读，且对「将来改为继承配置」免疫。
  if (request.thinking_level.has_value()) {
    req.params.thinking_level = *request.thinking_level;
  }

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

}  // namespace agenticdsl
