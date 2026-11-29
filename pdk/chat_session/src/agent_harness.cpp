// pdk/chat_session/src/agent_harness.cpp
// harness turn 体实现（ADR-0090）。
#include "agent_harness.h"

#include "agenticdsl/contract/event_builder.h"
#include "agenticdsl/tools/tool_declarations.h"
#include "agenticdsl/tools/tool_call_executor.h"

#include <algorithm>
#include <utility>

namespace hydraforge::pdk {
namespace {

using agenticdsl::ChatMessage;

/// 发事件（payload 字段严格对齐 ADR-0068 附录 A 登记的必填字段）。
void emit(agenticdsl::IInteractionBus* bus, const std::string& topic,
          nlohmann::json args, const std::string& session_id) {
  if (bus == nullptr) return;
  if (!session_id.empty()) args["session_id"] = session_id;
  bus->emit(agenticdsl::EventBuilder(topic).args(std::move(args)).build());
}

/// 组装一次 provider 请求的消息序列（1.4b1）：
///   system 工具索引（若有 deferred） + 会话历史 + 用户输入 + 本次 run 的对话增量。
///
/// 工具索引走 **system message** 而非 `tools` 数组 —— ADR-0091 §2.5 要求「未暴露的工具不出现在
/// provider 的 `tools` 字段里」；索引条目只有 name + description（无 schema）。
std::string deferred_index_text(const std::vector<agenticdsl::ToolIndexEntry>& deferred) {
  if (deferred.empty()) return {};
  std::string text = "[available tools] 以下工具当前未下发参数说明；按名调用即可激活，"
                     "激活后下一轮会提供完整参数说明：\n";
  for (const auto& e : deferred) {
    text += "- " + e.name;
    if (!e.description.empty()) text += " — " + e.description;
    text += "\n";
  }
  return text;
}

std::vector<ChatMessage> assemble_messages(
    const std::vector<ChatMessage>& history, const std::string& user_input,
    const std::vector<ChatMessage>& conversation,
    const std::vector<agenticdsl::ToolIndexEntry>& deferred) {
  std::vector<ChatMessage> out;
  const std::string index = deferred_index_text(deferred);

  // 已有 system 消息 ⇒ 追加索引到它的尾部；否则单独插一条 system。
  bool has_system = false;
  for (const auto& m : history) {
    if (m.role == "system") { has_system = true; break; }
  }
  if (!index.empty()) {
    if (has_system) {
      for (const auto& m : history) {
        if (m.role == "system") {
          ChatMessage sys = m;
          sys.content = m.content.empty() ? index : m.content + "\n\n" + index;
          out.push_back(std::move(sys));
        } else {
          out.push_back(m);
        }
      }
    } else {
      out.push_back(ChatMessage{"system", index});
    }
  } else {
    for (const auto& m : history) out.push_back(m);
  }

  out.push_back(ChatMessage{"user", user_input});
  for (const auto& m : conversation) out.push_back(m);
  return out;
}

bool is_declared(const agenticdsl::ToolDeclarationResult& decl, const std::string& name) {
  for (const auto& s : decl.declared) {
    if (s.name == name) return true;
  }
  return false;
}

bool is_deferred(const agenticdsl::ToolDeclarationResult& decl, const std::string& name) {
  for (const auto& e : decl.deferred) {
    if (e.name == name) return true;
  }
  return false;
}

}  // namespace

AgentHarness::AgentHarness(agenticdsl::IToolRegistry& registry,
                           agenticdsl::IInteractionBus* bus)
    : registry_(registry), bus_(bus) {}

void AgentHarness::set_provider(std::shared_ptr<agenticdsl::ITurnProvider> provider) {
  provider_ = std::move(provider);
}

void AgentHarness::set_config(const HarnessConfig& config) { config_ = config; }

void AgentHarness::set_llm_call_consumer(std::function<bool()> consumer) {
  llm_call_consumer_ = std::move(consumer);
}

bool AgentHarness::is_hidden_tool(const std::string& name) const {
  for (const auto& [n, meta] : registry_.list_metadata()) {
    if (n == name) return meta.exposure == agenticdsl::ToolExposure::kHidden;
  }
  return false;
}

HarnessRunResult AgentHarness::run(const std::string& user_input,
                                    const std::vector<ChatMessage>& history,
                                    const std::string& session_id,
                                    std::stop_token token) {
  HarnessRunResult out;

  if (!provider_) {
    out.ok = false;
    out.stop_reason = "error";
    out.error_message = "harness: no provider configured";
    emit(bus_, "harness.run.error",
         {{"error_code", "NoProvider"}, {"message", out.error_message}}, session_id);
    return out;
  }

  // 声明集 = 活动集 ∩ 暴露度策略（1.4a / ADR-0091 §2.5）。
  // 未注册的工具名 ⇒ **显式错误**，不静默丢弃（预检：不等 provider 调用就失败）。
  {
    const auto pre = agenticdsl::build_tool_declarations(
        registry_, config_.tools, /*strict=*/true, activated_);
    if (!pre.ok()) {
      out.ok = false;
      out.stop_reason = "error";
      out.error_message = pre.error_message();
      emit(bus_, "harness.run.error",
           {{"error_code", "ToolNotRegistered"}, {"message", out.error_message}}, session_id);
      return out;
    }
  }

  // 会话内累积的对话（assistant / tool 回填）；每轮请求 = system 索引 + 历史 + 用户 + 本段。
  std::vector<ChatMessage> conversation;

  const int max_turns = config_.max_turns > 0 ? config_.max_turns : 1;

  while (true) {
    if (out.turns >= max_turns) {
      // §二.10：max_turns 用尽**不是失败** —— 返回可区分的 stop_reason + 已完成的部分结果
      out.ok = true;
      out.stop_reason = "max_turns";
      break;
    }

    if (token.stop_requested()) {
      out.ok = false;
      out.stop_reason = "cancelled";
      out.error_message = "harness: cancelled before turn";
      emit(bus_, "harness.run.error",
           {{"error_code", "Cancelled"}, {"message", out.error_message}}, session_id);
      return out;
    }

    // §二.5：harness 直连 provider 的调用必须计入调用数上限（否则预算只覆盖 DSL 内部调用）。
    if (llm_call_consumer_ && !llm_call_consumer_()) {
      out.ok = false;
      out.stop_reason = "error";
      out.error_message = "budget exhausted (max_llm_calls)";
      emit(bus_, "harness.run.error",
           {{"error_code", "BudgetExhausted"}, {"message", out.error_message}}, session_id);
      return out;
    }

    // 每轮**重算**声明集（1.4b1）：上一轮按名激活的 deferred 工具 ⇒ 本轮进完整 schema。
    const auto decl = agenticdsl::build_tool_declarations(
        registry_, config_.tools, /*strict=*/true, activated_);

    const int turn = out.turns + 1;
    emit(bus_, "harness.turn.start",
         {{"turn", turn},
          {"step", turn},
          // 可见性计数（1.4a）：复用既有主题的 payload 扩展，不新增事件主题。
          {"tools_declared", decl.declared.size()},
          {"tools_deferred", decl.deferred.size()},
          {"tools_hidden", decl.hidden.size()}},
         session_id);

    agenticdsl::TurnRequest req;
    req.messages = assemble_messages(history, user_input, conversation, decl.deferred);
    req.tools = decl.declared;
    req.model = config_.model;

    const agenticdsl::TurnResponse resp = provider_->generate(req, token);
    out.turns = turn;  // §2.1：turn 数 = provider 响应次数
    out.tokens_used += resp.usage.prompt_tokens + resp.usage.completion_tokens;
    out.cost_usd += resp.usage.cost_usd;

    if (!resp.ok) {
      out.ok = false;
      out.stop_reason = "error";
      out.error_message = resp.error_message.empty() ? "provider error" : resp.error_message;
      emit(bus_, "harness.turn.end", {{"turn", turn}, {"decision", "error"}}, session_id);
      emit(bus_, "harness.run.error",
           {{"error_code", "ProviderError"}, {"message", out.error_message}}, session_id);
      return out;
    }

    const bool wants_tools = !resp.tool_calls.empty();
    emit(bus_, "harness.turn.decision",
         {{"decision", wants_tools ? "tool_call" : "respond"},
          {"tool", wants_tools ? resp.tool_calls.front().name : std::string()}},
         session_id);

    conversation.push_back(ChatMessage{"assistant", resp.text});

    if (!wants_tools) {
      out.response = resp.text;
      out.ok = true;
      out.stop_reason = "settled";
      emit(bus_, "harness.turn.end", {{"turn", turn}, {"decision", "respond"}}, session_id);
      break;
    }

    // 1.4b1 按需激活：模型按名调用了一个「当前只在索引里（deferred）」的工具 ⇒ 激活它。
    // 激活是**会话级**状态（不进 registry，避免跨会话泄漏与未加锁的读路径竞争）。
    for (const auto& call : resp.tool_calls) {
      if (is_declared(decl, call.name)) continue;      // 已在声明集里
      if (!is_deferred(decl, call.name)) continue;      // 不在索引里 ⇒ 不是 deferred
      if (std::find(activated_.begin(), activated_.end(), call.name) == activated_.end()) {
        activated_.push_back(call.name);
      }
    }

    auto batch = agenticdsl::execute_tool_calls(
        registry_, resp.tool_calls, session_id, bus_,
        [this](const std::string& name) { return is_hidden_tool(name); });
    out.tool_calls += static_cast<int>(batch.outcomes.size());
    for (auto& m : batch.tool_messages) {
      conversation.push_back(std::move(m));
    }

    emit(bus_, "harness.turn.end", {{"turn", turn}, {"decision", "tool_call"}}, session_id);
  }

  // 消息折叠（§二.7）：一次 chat 内的多 turn 折叠为一条 assistant 消息。
  if (config_.fold_turns) {
    out.messages.clear();
    if (!out.response.empty()) {
      out.messages.push_back(ChatMessage{"assistant", out.response});
    }
  } else {
    for (const auto& m : conversation) {
      if (m.role == "assistant" || m.role == "tool") {
        out.messages.push_back(m);
      }
    }
  }

  emit(bus_, "harness.run.done",
       {{"turns", out.turns},
        {"stop_reason", out.stop_reason},
        {"tool_calls", out.tool_calls}},
       session_id);
  return out;
}

}  // namespace hydraforge::pdk
