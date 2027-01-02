// pdk/chat_session/src/agent_harness.cpp
// harness turn 体实现（ADR-0090）。
#include "agent_harness.h"

#include "agenticdsl/contract/event_builder.h"
#include "agenticdsl/contract/iturn_provider_tool_call_delta.h"
#include "agenticdsl/tools/tool_declarations.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "agenticdsl/tools/free_text_tool_call.h"
#include "common/runtime/run_ledger.h"
#include "modules/budget/budget_controller.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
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

/// 构造一次扩展事件（Pi #53）。
///
/// ⚠️ 未注入扩展注册对象 ⇒ 调用方**不应**构造事件（直接跳过 ⇒ 零行为变化）。
agenticdsl::ExtensionEvent make_extension_event(const std::string& topic,
                                                 nlohmann::json payload) {
  agenticdsl::ExtensionEvent event;
  event.topic = topic;
  event.payload = std::move(payload);
  return event;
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

/// ADR-0091 §二.4：`free_text` fallback 路径的工具索引。
///
/// 能力表判定 provider **不支持**原生工具调用 ⇒ 不下发 `tools` 字段 ⇒ 模型无从知道
/// 能调用什么 ⇒ 必须用 system 消息告知工具名（**只有名字 + 一行描述，无 schema**，
/// 与 deferred 索引同一口径）。
std::string free_text_index_text(const std::vector<agenticdsl::ToolIndexEntry>& declared) {
  if (declared.empty()) return {};
  std::string text =
      "[available tools] 当前 provider 不支持原生工具调用；请用自由文本指定工具，"
      "格式为 {\"name\": \"<工具名>\", \"arguments\": {<参数>}}：\n";
  for (const auto& e : declared) {
    text += "- " + e.name;
    if (!e.description.empty()) text += " — " + e.description;
    text += "\n";
  }
  return text;
}

std::vector<ChatMessage> assemble_messages(
    const std::vector<ChatMessage>& history, const std::string& user_input,
    const std::vector<ChatMessage>& conversation,
    const std::vector<agenticdsl::ToolIndexEntry>& deferred,
    const std::vector<agenticdsl::ToolIndexEntry>& free_text_index = {}) {
  std::vector<ChatMessage> out;
  // 两种索引（deferred 激活索引 / free_text 工具索引）拼成**一条** system 消息。
  std::string index = deferred_index_text(deferred);
  const std::string ft_index = free_text_index_text(free_text_index);
  if (!ft_index.empty()) {
    index = index.empty() ? ft_index : index + "\n" + ft_index;
  }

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

/// 1.4b2a：`tool_search` —— harness 内建的**检索**能力（不注册进 engine registry：
/// registry 是引擎级且被多会话共享，注册进去会跨会话泄漏）。
/// 模型用它按「能做什么」检索尚未激活的 deferred 工具；返回**名字 + 一行描述**（不含 schema）。
constexpr const char* kToolSearchName = "tool_search";

/// 命中评分：名字精确 > 名字前缀 > 名字包含 > 描述包含（大小写不敏感）。
int score_entry(const agenticdsl::ToolIndexEntry& entry, const std::string& lower_query,
                const std::vector<std::string>& tokens) {
  std::string lower_name = entry.name;
  std::string lower_desc = entry.description;
  for (auto& c : lower_name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  for (auto& c : lower_desc) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

  if (lower_name == lower_query) return 1000;
  if (lower_name.rfind(lower_query, 0) == 0) return 500;
  int score = 0;
  for (const auto& t : tokens) {
    if (lower_name.find(t) != std::string::npos) score += 200;
    if (lower_desc.find(t) != std::string::npos) score += 50;
  }
  return score;
}

std::vector<std::string> split_query_tokens(const std::string& query) {
  std::vector<std::string> tokens;
  std::string current;
  for (const char c : query) {
    if (std::isspace(static_cast<unsigned char>(c))) {
      if (!current.empty()) { tokens.push_back(current); current.clear(); }
    } else {
      current.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
  }
  if (!current.empty()) tokens.push_back(current);
  return tokens;
}

/// 检索 deferred 索引：按分数降序、同分按名字升序（确定性），最多返回 kMaxHits 条。
std::vector<agenticdsl::ToolIndexEntry> search_deferred_index(
    const std::vector<agenticdsl::ToolIndexEntry>& index, const std::string& query) {
  constexpr size_t kMaxHits = 8;
  std::string lower_query = query;
  for (auto& c : lower_query) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  const auto tokens = split_query_tokens(query);

  std::vector<std::pair<int, agenticdsl::ToolIndexEntry>> hits;
  for (const auto& e : index) {
    const int score = score_entry(e, lower_query, tokens);
    if (score > 0) hits.emplace_back(score, e);
  }
  std::sort(hits.begin(), hits.end(),
            [](const auto& a, const auto& b) {
              if (a.first != b.first) return a.first > b.first;
              return a.second.name < b.second.name;
            });
  std::vector<agenticdsl::ToolIndexEntry> out;
  for (size_t i = 0; i < hits.size() && i < kMaxHits; ++i) out.push_back(hits[i].second);
  return out;
}

/// `tool_search` 的声明（只在存在 deferred 工具时注入；它不是 registry 工具，是 harness 能力）。
agenticdsl::ToolSpec make_tool_search_spec() {
  agenticdsl::ToolSpec spec;
  spec.name = kToolSearchName;
  spec.description =
      "按能力描述检索尚未激活的工具（返回名字与一行描述，不含参数说明）。"
      "对返回的工具按名调用即可激活，激活后下一轮会提供完整参数说明。";
  spec.input_schema = nlohmann::json{
      {"type", "object"},
      {"properties", {{"query", {{"type", "string"},
                                  {"description", "要检索的能力描述，如「读文件」"}}}}},
      {"required", nlohmann::json::array({"query"})}};
  return spec;
}

/// 从 tool_call 的 arguments（JSON 字符串）里取一个字符串参数；解析失败返回空串。
std::string extract_tool_argument(const std::string& arguments, const std::string& key) {
  if (arguments.empty()) return {};
  try {
    const auto j = nlohmann::json::parse(arguments);
    if (j.is_object()) return j.value(key, std::string{});
  } catch (const std::exception&) {
    // 参数不是合法 JSON ⇒ 按空串处理（模型侧会看到空结果，可自行重试）
  }
  return {};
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

/// ADR-0096 D4：把一次 provider 响应的用量翻译成账本条目（**逐维度**标注精度）。
///
/// - token 维：provider 给了数 ⇒ `exact`；适配器估算（`TurnUsage::estimated`）⇒ `estimated`；
///   完全没给 ⇒ `unavailable`（**不以 0 伪装不可用** —— design §D4）；
/// - cost 维（H3）：
///   - known 价目表且 cost_usd>0 ⇒ `exact`（微 USD）；llround==0 的极小额不得标 exact ⇒ `estimated`；
///   - unknown/默认价且 cost_usd>0 ⇒ `estimated`（不得标 exact，D4 :66）；
///   - known 0 价（local/gguf/llama）或无成本信息 ⇒ `not_applicable`。
agenticdsl::LedgerUsage to_ledger_usage(const agenticdsl::TurnUsage& usage) {
  using agenticdsl::LedgerDim;
  using agenticdsl::Precision;
  agenticdsl::LedgerUsage out;
  const bool has_tokens = usage.prompt_tokens > 0 || usage.completion_tokens > 0;
  const Precision token_precision =
      usage.estimated ? Precision::estimated
                       : (has_tokens ? Precision::exact : Precision::unavailable);
  out.input_tokens =
      LedgerDim{static_cast<std::int64_t>(usage.prompt_tokens), token_precision};
  out.output_tokens =
      LedgerDim{static_cast<std::int64_t>(usage.completion_tokens), token_precision};
  if (usage.cost_usd > 0.0) {
    const auto micro = static_cast<std::int64_t>(std::llround(usage.cost_usd * 1e6));
    if (usage.cost_known && micro > 0) {
      out.cost_usd = LedgerDim{micro, Precision::exact};
    } else {
      // 未知模型默认价 ⇒ estimated；或 known 但取整到 0 微 USD ⇒ 不得伪装 exact
      out.cost_usd = LedgerDim{micro, Precision::estimated};
    }
  } else {
    // cost_usd==0：local 0 价是正确的（not_applicable），无信息也是 not_applicable
    out.cost_usd = LedgerDim{0, Precision::not_applicable};
  }
  return out;
}

}  // namespace

AgentHarness::AgentHarness(agenticdsl::IToolRegistry& registry,
                           agenticdsl::IInteractionBus* bus)
    : registry_(registry), bus_(bus) {}

void AgentHarness::set_provider(std::shared_ptr<agenticdsl::ITurnProvider> provider) {
  provider_ = std::move(provider);
}

void AgentHarness::set_config(const HarnessConfig& config) { config_ = config; }

void AgentHarness::set_model_capabilities(std::optional<bool> supports_native_tool_calls) {
  config_.supports_native_tool_calls = supports_native_tool_calls;
}

void AgentHarness::set_llm_call_consumer(std::function<bool()> consumer) {
  llm_call_consumer_ = std::move(consumer);
}

void AgentHarness::set_tool_backend(agenticdsl::IToolExecutionBackend* backend) {
  config_.tool_backend = backend;
}

void AgentHarness::set_steering_source(std::function<std::optional<std::string>()> source) {
  steering_source_ = std::move(source);
}

void AgentHarness::set_pending_snapshot(std::function<std::vector<std::string>()> snapshot) {
  pending_snapshot_ = std::move(snapshot);
}

void AgentHarness::set_model(const std::string& model) { config_.model = model; }

void AgentHarness::set_thinking_level(std::optional<agenticdsl::ThinkingLevel> level) {
  config_.thinking_level = level;
}

void AgentHarness::set_turn_boundary_hook(
    std::function<std::optional<std::vector<agenticdsl::ChatMessage>>(std::size_t)> hook) {
  turn_boundary_hook_ = std::move(hook);
}

void AgentHarness::set_approval_gate(agenticdsl::ToolApprovalGate gate) {
  config_.approval_gate = std::move(gate);
}

bool AgentHarness::is_hidden_tool(const std::string& name) const {
  // 1.4b2 / Pi #57 残余：**策略**层面的排除（含技能作用域）同样让工具「不可按名调用」。
  if (current_exposure_policy_ && current_exposure_policy_->is_excluded(name)) return true;
  for (const auto& [n, meta] : registry_.list_metadata()) {
    if (n == name) return meta.exposure == agenticdsl::ToolExposure::kHidden;
  }
  return false;
}

HarnessRunResult AgentHarness::run(const std::string& user_input,
                                    const std::vector<ChatMessage>& history,
                                    const std::string& session_id,
                                    std::stop_token token,
                                    const agenticdsl::RunScope* scope,
                                    std::shared_ptr<agenticdsl::RunLedger> ledger) {
  HarnessRunResult out;

  // #5 / #6：宿主注入的两个接缝。未注入 ⇒ 行为与之前逐字一致（零回归）。
  auto take_steering = [&]() -> std::optional<std::string> {
    return steering_source_ ? steering_source_() : std::nullopt;
  };
  auto snapshot_pending = [&]() {
    if (pending_snapshot_) out.pending_messages = pending_snapshot_();
  };

  if (!provider_) {
    out.ok = false;
    out.stop_reason = "error";
    out.error_message = "harness: no provider configured";
    snapshot_pending();
    emit(bus_, "harness.run.error",
         {{"error_code", "NoProvider"}, {"message", out.error_message}}, session_id);
    return out;
  }

  // ADR-0091 §二.7.4：能力位是**装配期事实**（能力表 `available_models()` 的投影）。
  // 未填（nullopt）⇒ **run 启动即 fail-fast**：错误信息点名 `available_models()`。
  //
  // 为什么必须 fail-fast 而不是「当作 false 走 free_text」：
  //   宿主忘了装配时静默走 free_text = 「有能力却不用」（§二.6 要消灭的静默退化），
  //   且用户看到的现象是「工具突然不工作了」而不是「装配漏了一步」。
  if (!config_.supports_native_tool_calls.has_value()) {
    out.ok = false;
    out.stop_reason = "error";
    out.error_message =
        "harness: model capability unresolved — host must read available_models() and call "
        "ChatSession::set_model_capabilities() before running";
    snapshot_pending();
    emit(bus_, "harness.run.error",
         {{"error_code", "CapabilityUnknown"}, {"message", out.error_message}}, session_id);
    return out;
  }
  // true = 原生工具调用协议；false = 自由文本 fallback（§二.4）。
  const bool native_mode = *config_.supports_native_tool_calls;

  // 声明集 = 活动集 ∩ 暴露度策略（1.4a / ADR-0091 §2.5）。
  // 未注册的工具名 ⇒ **显式错误**，不静默丢弃（预检：不等 provider 调用就失败）。
  {
    const auto pre = agenticdsl::build_tool_declarations(
        registry_, config_.tools, /*strict=*/true, activated_,
        config_.exposure_policy.get());
    if (!pre.ok()) {
      out.ok = false;
      out.stop_reason = "error";
      out.error_message = pre.error_message();
      snapshot_pending();
      emit(bus_, "harness.run.error",
           {{"error_code", "ToolNotRegistered"}, {"message", out.error_message}}, session_id);
      return out;
    }
  }

  // 会话内累积的对话（assistant / tool 回填）；每轮请求 = system 索引 + 历史 + 用户 + 本段。
  std::vector<ChatMessage> conversation;
  // 历史可被 turn 边界检查点替换（压缩后重投影）。默认 = 传入的历史副本。
  std::vector<ChatMessage> hist = history;

  // Pi #53：扩展事件（session / input 两个通知类点位）。
  // 未注入扩展注册对象 ⇒ 完全跳过（零行为变化，既有路径逐字不动）。
  if (config_.extension_registry != nullptr) {
    auto session_ev = make_extension_event(
        "session.start", {{"session_id", session_id},
                          {"user_input", user_input},
                          {"history_size", hist.size()}});
    config_.extension_registry->dispatch_extension_event(session_ev);
    auto input_ev = make_extension_event(
        "input.received", {{"session_id", session_id}, {"input", user_input}});
    config_.extension_registry->dispatch_extension_event(input_ev);
  }

  const int max_turns = config_.max_turns > 0 ? config_.max_turns : 1;

  while (true) {
    if (out.turns >= max_turns) {
      // §二.10：max_turns 用尽**不是失败** —— 返回可区分的 stop_reason + 已完成的部分结果
      out.ok = true;
      out.stop_reason = "max_turns";
      // ADR-0096 D4 / design §4 T9：turn 维度用尽 ⇒ 约束三元组 = (turn, max_turns)，
      // 且**不是错误**（无 error_code）。
      out.constraint_scope = "turn";
      out.constraint_kind = "max_turns";
      snapshot_pending();  // 队列里还没轮到消费的消息回吐给宿主（#6）
      break;
    }

    if (token.stop_requested()) {
      out.ok = false;
      out.stop_reason = "cancelled";
      out.error_message = "harness: cancelled before turn";
      snapshot_pending();  // #6：中止时不静默吞掉排队消息
      emit(bus_, "harness.run.error",
           {{"error_code", "Cancelled"}, {"message", out.error_message}}, session_id);
      return out;
    }

    // Pi #20「工具批次后」检查点（ADR-0079 v1.3）：从第 2 轮起，在调用 provider 前
    // 给宿主一次压缩机会。宿主返回新历史 ⇒ 用它替换（run 内 conversation 不动）。
    // ⚠ 跳过条件（#21）：本分支只在**还有下一轮**时到达 —— settled 的那一轮直接 break，
    //   因此「批次终止且无排队」不会触发压缩。
    if (out.turns > 0 && turn_boundary_hook_) {
      // 本次请求的体量估算（4 chars ≈ 1 token，与 compaction::estimate_tokens 同口径）
      std::size_t chars = user_input.size();
      for (const auto& m : hist) chars += m.content.size();
      for (const auto& m : conversation) chars += m.content.size();
      const std::size_t request_tokens = (chars + 3) / 4;
      if (auto refreshed = turn_boundary_hook_(request_tokens); refreshed.has_value()) {
        hist = std::move(*refreshed);
      }
    }

    // §二.5：harness 直连 provider 的调用必须计入调用数上限（否则预算只覆盖 DSL 内部调用）。
    //
    // ADR-0096 D4：挂了 run 级账本时，**账本是唯一权威**（下面的 admit 会原子预留）；
    // 此处的 legacy consumer（BudgetController::try_consume_llm_call）不得再额外扣减，
    // 否则同一次调用被计两次（双写/双扣）。
    if (!ledger && llm_call_consumer_ && !llm_call_consumer_()) {
      out.ok = false;
      out.stop_reason = "error";
      out.error_message = "budget exhausted (max_llm_calls)";
      snapshot_pending();
      emit(bus_, "harness.run.error",
           {{"error_code", "BudgetExhausted"}, {"message", out.error_message}}, session_id);
      return out;
    }

    // ADR-0096 D3/D4（design §4 T1–T16）：run 级单账本的两阶段「准入」。
    //
    // - 准入在 provider 调用**之前**（原子预留 ⇒ 并发分支不会重复占额度）；
    // - 被拒 ⇒ 全局失败（scope=run）或子引擎局部失败（scope=subengine），
    //   约束三元组由账本给出（design §D5 的主耗尽项优先序）；
    // - call_id 由**账本签发**（D2：禁止用 provider 返回值 / 时间戳充当关联键）。
    //
    // ⚠️ 未挂账本（ledger == nullptr）⇒ 整段跳过 ⇒ 既有行为逐字不变。
    std::string ledger_call_id;
    if (ledger) {
      const auto constraint = ledger->admit("llm_call");
      if (constraint.hit) {
        out.ok = false;
        out.stop_reason = "error";
        out.error_code = "BudgetExhausted";
        out.constraint_scope = constraint.scope;
        out.constraint_kind = constraint.kind;
        out.constraint_also = constraint.also;
        out.error_message = "budget exhausted (" + constraint.scope + ":" +
                            constraint.kind + ")";
        snapshot_pending();
        emit(bus_, "harness.run.error",
             {{"error_code", "BudgetExhausted"},
              {"constraint_scope", constraint.scope},
              {"constraint_kind", constraint.kind},
              {"constraint_also", constraint.also},
              {"message", out.error_message}},
             session_id);
        return out;
      }
      ledger_call_id = ledger->issue_call_id();
    }
    // ADR-0096 D4（run-ledger-subengine-wiring）：admit→submit 之间的早退/异常统一 release
    //（先例 = 下方 ExtensionDenied 分支；submit 后必须 disarm，已结算不得 release）。
    struct HarnessLedgerGuard {
      agenticdsl::RunLedger* ledger;
      bool armed;
      ~HarnessLedgerGuard() {
        if (armed && ledger) ledger->release("llm_call");
      }
      void disarm() { armed = false; }
    } ledger_guard{ledger.get(), ledger != nullptr};

    // 每轮**重算**声明集（1.4b1）：上一轮按名激活的 deferred 工具 ⇒ 本轮进完整 schema。
    //
    // Pi #57 残余：技能作用域 ⇒ 本轮**可见工具集**收窄（未列出的工具视同 kHidden ⇒
    // 不下发给模型）。实现复用 **1.4 的暴露度策略**（`excludes`）⇒ 与「排除名单」
    // 同一套机制，不另造可见性开关。
    std::shared_ptr<const agenticdsl::ToolExposurePolicy> effective_policy =
        config_.exposure_policy;
    if (config_.skill_scope_resolver) {
      const auto scope =
          config_.skill_scope_resolver(last_tool_name_, last_tool_args_);
      if (scope.has_value()) {
        agenticdsl::ToolExposurePolicy scoped;
        if (config_.exposure_policy) scoped = *config_.exposure_policy;
        for (const auto& name : registry_.list_tools()) {
          if (std::find(scope->begin(), scope->end(), name) == scope->end()) {
            scoped.excludes.push_back(name);
          }
        }
        effective_policy = std::make_shared<const agenticdsl::ToolExposurePolicy>(
            std::move(scoped));
      }
    }
    // 本轮的策略同时是**按名调用**的闸口（1.4：`excludes` 命中的工具「不可按名调用」）。
    // 未下发的工具被模型幻觉式点名时按「未注册」拒绝（不暴露「它被隐藏」）。
    current_exposure_policy_ = effective_policy;

    const auto decl = agenticdsl::build_tool_declarations(
        registry_, config_.tools, /*strict=*/true, activated_,
        effective_policy.get());

    const int turn = out.turns + 1;
    emit(bus_, "harness.turn.start",
         {{"turn", turn},
          {"step", turn},
          // 可见性计数（1.4a）：复用既有主题的 payload 扩展，不新增事件主题。
          {"tools_declared", decl.declared.size()},
          {"tools_deferred", decl.deferred.size()},
          {"tools_hidden", decl.hidden.size()},
          // 1.4b3：声明集里但执行前需审批的工具数
          {"tools_model_only", decl.model_only.size()},
          // 1.4 收尾：会话级已激活的 deferred 工具数（提案 AC-6 原本要的就是这一项，
          // 1.4a 只落了前三项 ⇒ 补上后「声明/索引/激活」三个口径在同一事件里闭合，
          // 成本核算与回归排查都能只看一条 turn.start）。
          {"tools_activated", activated_.size()}},
         session_id);

    // Pi #53：turn 通知类扩展事件。
    if (config_.extension_registry != nullptr) {
      auto turn_ev = make_extension_event(
          "turn.start", {{"turn", turn}, {"session_id", session_id},
                         {"tools_declared", decl.declared.size()}});
      config_.extension_registry->dispatch_extension_event(turn_ev);
    }

    agenticdsl::TurnRequest req;
    // free_text 路径（能力表判定 provider 不支持原生工具调用）：不下发 `tools` 字段，
    // 改用 system 消息告知工具名 —— 否则模型无从知道能调用什么（fallback 必须**正向可用**）。
    std::vector<agenticdsl::ToolIndexEntry> free_text_index;
    if (!native_mode) {
      for (const auto& spec : decl.declared) {
        free_text_index.push_back({spec.name, spec.description});
      }
    }
    req.messages = assemble_messages(hist, user_input, conversation, decl.deferred, free_text_index);
    if (native_mode) {
      req.tools = decl.declared;
      // 1.4b2a：存在尚未激活的 deferred 工具时，把 harness 内建的 `tool_search` 一起声明给模型
      // （它是 harness 能力，不是 registry 工具 ⇒ 不进 registry，避免跨会话泄漏）。
      if (!decl.deferred.empty()) {
        req.tools.push_back(make_tool_search_spec());
      }
    }
    req.model = config_.model;
    // Pi #17：思考级别随请求下发（空 = 不请求）。
    req.thinking_level = config_.thinking_level;

    // Pi #53：请求组装完成（门控）+ `transform_context`（上下文修剪）。
    //
    // 顺序：**先变换、后门控** ⇒ 门控看到的 message_count 是变换后的真实值。
    // 门控被拒 ⇒ 本次 run 以 error 结束（附拒绝理由）⇒ 扩展可以「拒绝一次请求」。
    if (config_.extension_registry != nullptr) {
      config_.extension_registry->transform_context(req.messages);
      nlohmann::json roles = nlohmann::json::array();
      for (const auto& m : req.messages) roles.push_back(m.role);
      auto msg_ev = make_extension_event(
          "message.assembled",
          {{"turn", turn}, {"session_id", session_id},
           {"message_count", req.messages.size()}, {"roles", std::move(roles)}});
      if (!config_.extension_registry->dispatch_extension_event(msg_ev)) {
        // ADR-0096 D4: admit→submit 早退由 ledger_guard 析构统一 release
        out.ok = false;
        out.stop_reason = "error";
        out.error_message = "extension denied the request: " + msg_ev.cancel_reason;
        snapshot_pending();
        emit(bus_, "harness.run.error",
             {{"error_code", "ExtensionDenied"}, {"message", out.error_message}}, session_id);
        return out;
      }
      auto model_ev = make_extension_event(
          "model.selected", {{"turn", turn}, {"session_id", session_id},
                             {"model", config_.model}});
      config_.extension_registry->dispatch_extension_event(model_ev);
    }

    // token 级流式出口（`coding-agent-harness-token-streaming`，2026-12-16）：
    // provider 实现 `generate_stream()`（默认返回 false = 不支持）⇒ 回落 `generate()`
    // ⇒ 非流式行为逐字不变。支持时每个增量发 `harness.token.delta`（ADR-0068 附录 A）。
    agenticdsl::TurnResponse resp;
    bool streamed = false;
    // ADR-0096 D4/H2：绑定 call_id，使 CostTrackingDecorator 的 record_llm_call()
    // 知道“此调用将由 harness submit”⇒ 不重复记账；未绑定的调用（overflow 摘要等）
    // 会由 record_llm_call() 直接入账（挂载窗口内 token 唯一口径=账本）。
    struct PendingLedgerBindGuard {
      bool active = false;
      ~PendingLedgerBindGuard() { if (active) agenticdsl::BudgetController::clear_pending_ledger_call_id(); }
    } pending_bind;
    if (ledger) {
      agenticdsl::BudgetController::bind_pending_ledger_call_id(ledger_call_id);
      pending_bind.active = true;
    }
    {
      std::size_t delta_index = 0;
      auto on_delta = [&](const std::string& delta) {
        ++delta_index;
        emit(bus_, "harness.token.delta",
             {{"turn", turn}, {"index", delta_index}, {"delta", delta}}, session_id);
      };
      // tool_call 参数进度（`coding-agent-toolcall-delta-progress`）：
      // 探测可选接口，注册回调发 `harness.tool_call.delta`；RAII 确保调用后清除
      // （避免 provider 留住悬垂捕获）。未实现该接口 ⇒ 零行为变化。
      auto* delta_provider =
          dynamic_cast<agenticdsl::ITurnProviderToolCallDelta*>(provider_.get());
      struct ToolCallDeltaGuard {
        agenticdsl::ITurnProviderToolCallDelta* p;
        ~ToolCallDeltaGuard() {
          if (p) p->set_tool_call_delta_callback(nullptr);
        }
      } guard{delta_provider};
      if (delta_provider != nullptr) {
        delta_provider->set_tool_call_delta_callback(
            [&](const agenticdsl::ToolCallDelta& d) {
              nlohmann::json payload{{"turn", turn},
                                     {"index", d.index},
                                     {"arguments_delta", d.arguments_delta}};
              if (!d.tool_call_id.empty()) payload["tool_call_id"] = d.tool_call_id;
              if (!d.name.empty()) payload["name"] = d.name;
              emit(bus_, "harness.tool_call.delta", std::move(payload), session_id);
            });
      }
      streamed = provider_->generate_stream(req, token, on_delta, resp);
    }
    if (!streamed) {
      resp = provider_->generate(req, token);
    }
    out.routing = resp.routing;  // Phase 4.2 / #48：最后一次 turn 的路由结果
    out.turns = turn;  // §2.1：turn 数 = provider 响应次数
    if (ledger) {
      // ADR-0096 D3/D4：两阶段的「结算」——响应后写入账本（call_id 幂等 ⇒
      // 重复投递不二次计费）。随后本 run 的用量字段**从账本读**（只读投影），
      // **不再就地累加**（避免「投影当总量」的双写）。
      ledger->submit(ledger_call_id, to_ledger_usage(resp.usage));
      ledger_guard.disarm();  // 已结算（含失败响应）⇒ 不得 release
      const auto total = ledger->total();
      out.input_tokens = static_cast<std::uint64_t>(
          total.input_tokens.value > 0 ? total.input_tokens.value : 0);
      out.output_tokens = static_cast<std::uint64_t>(
          total.output_tokens.value > 0 ? total.output_tokens.value : 0);
      out.tokens_used = out.input_tokens + out.output_tokens;
      out.cost_usd = (total.cost_usd.precision == agenticdsl::Precision::exact ||
                      total.cost_usd.precision == agenticdsl::Precision::estimated)
                         ? static_cast<double>(total.cost_usd.value) / 1e6
                         : 0.0;
    } else {
      // 未挂账本 ⇒ 旧语义（就地累加；此时本 run 没有权威账本，行为逐字不变）。
      out.input_tokens += resp.usage.prompt_tokens;
      out.output_tokens += resp.usage.completion_tokens;
      out.tokens_used = out.input_tokens + out.output_tokens;
      out.cost_usd += resp.usage.cost_usd;
    }

    // Pi #53：模型响应通知类扩展事件。
    if (config_.extension_registry != nullptr) {
      // Phase 4.2 / #48：载荷 additive 增路由结果（**非空才加键** ⇒ 未装配路由时逐字等价）。
      nlohmann::json model_payload{{"turn", turn}, {"session_id", session_id},
                                   {"ok", resp.ok}, {"text", resp.text}};
      if (!resp.routing.physical_model.empty()) {
        model_payload["physical_model"] = resp.routing.physical_model;
      }
      if (!resp.routing.virtual_model.empty()) {
        model_payload["virtual_model"] = resp.routing.virtual_model;
      }
      if (!resp.routing.reason.empty()) {
        model_payload["reason"] = resp.routing.reason;
      }
      auto model_ev = make_extension_event("model.response", std::move(model_payload));
      config_.extension_registry->dispatch_extension_event(model_ev);
    }

    if (!resp.ok) {
      // AC-12：流式取消可能以 ok=false 返回 ⇒ 复用既有 cancelled 分支（ADR-0001），
      // 不得落进 ProviderError 分支。
      if (token.stop_requested()) {
        out.ok = false;
        out.stop_reason = "cancelled";
        out.error_message = "harness: cancelled during provider call";
        snapshot_pending();
        emit(bus_, "harness.run.error",
             {{"error_code", "Cancelled"}, {"message", out.error_message}}, session_id);
        return out;
      }
      out.ok = false;
      out.stop_reason = "error";
      out.error_message = resp.error_message.empty() ? "provider error" : resp.error_message;
      snapshot_pending();
      // #4：turn.end 带本轮 assistant 文本 + 工具结果摘要（provider 失败 ⇒ 无工具结果）。
      emit(bus_, "harness.turn.end",
           {{"turn", turn},
            {"decision", "error"},
            {"text", resp.text},
            {"tool_results", nlohmann::json::array()}},
           session_id);
      emit(bus_, "harness.run.error",
           {{"error_code", "ProviderError"}, {"message", out.error_message}}, session_id);
      return out;
    }

    // ADR-0091 §二.4：能力表判定 provider **不支持**原生工具调用 ⇒ 走自由文本 fallback。
    //
    // 解析器与 `pdk/loop_agent` 插件**共用同一份实现**（不是两份拷贝）：
    // `agenticdsl::parse_free_text_tool_call`（见 include/agenticdsl/tools/free_text_tool_call.h）。
    //
    // ⚠️ 只有 `!native_mode` 才会调用它 —— 原生路径**绝不**碰自由文本解析器
    //    （ADR-0091 §二.6：不得静默降级）。
    std::vector<agenticdsl::ToolCall> turn_calls = resp.tool_calls;
    std::string assistant_text = resp.text;
    if (!native_mode && turn_calls.empty()) {
      agenticdsl::FreeTextToolCall parsed;
      bool parsed_ok = true;
      try {
        parsed = agenticdsl::parse_free_text_tool_call(resp.text);
      } catch (const std::exception&) {
        // 畸形 payload（如 `name` 不是字符串 ⇒ json::type_error）⇒ 视为「没有工具调用」。
        parsed_ok = false;
      }
      if (parsed_ok && parsed.is_tool_call) {
        agenticdsl::ToolCall call;
        // free_text 没有 provider 给的调用 ID ⇒ 合成一个（回填 role:"tool" 需要它）。
        call.id = "free_text_" + std::to_string(turn) + "_0";
        call.name = parsed.tool_name;
        call.arguments = parsed.arguments.dump();
        turn_calls.push_back(std::move(call));
      } else if (parsed_ok) {
        // 最终回答（"Final Answer: ..." 抽取后的文本）。
        assistant_text = parsed.response;
      }
    }

    bool wants_tools = !turn_calls.empty();
    emit(bus_, "harness.turn.decision",
         {{"decision", wants_tools ? "tool_call" : "respond"},
          {"tool", wants_tools ? turn_calls.front().name : std::string()}},
         session_id);

    // Pi #53：决策点（门控）—— 扩展可**拒绝本轮**，也可**改写决策**
    // （把 `decision` 从 "tool_call" 改成 "respond" ⇒ 本轮不再执行工具调用）。
    if (config_.extension_registry != nullptr) {
      auto decision_ev = make_extension_event(
          "turn.decision",
          {{"turn", turn}, {"session_id", session_id},
           {"decision", wants_tools ? "tool_call" : "respond"},
           {"tool", wants_tools ? turn_calls.front().name : std::string()}});
      if (!config_.extension_registry->dispatch_extension_event(decision_ev)) {
        out.ok = false;
        out.stop_reason = "error";
        out.error_message = "extension denied the turn: " + decision_ev.cancel_reason;
        snapshot_pending();
        emit(bus_, "harness.run.error",
             {{"error_code", "ExtensionDenied"}, {"message", out.error_message}}, session_id);
        return out;
      }
      if (decision_ev.payload.contains("decision") &&
          decision_ev.payload["decision"].is_string()) {
        const std::string rewritten = decision_ev.payload["decision"].get<std::string>();
        if (rewritten == "respond" && wants_tools) {
          // 改写为「直接回答」⇒ 丢弃本轮工具调用（assistant 消息也不带 tool_calls，
          // 否则模型会看到「请求了调用却没有结果」）。
          wants_tools = false;
          turn_calls.clear();
        }
      }
    }

    // AC-8：截断判定前移到 assistant 消息构造之前（扩展门控之后）——
    // 工具不执行、assistant 消息不带 tool_calls、本轮终止（stop_reason="length"）。
    if (resp.finish_reason == "length") {
      wants_tools = false;
      turn_calls.clear();
    }

    // assistant 消息**必须**带 tool_calls（协议必需）：否则随后 push 的 role:"tool" 消息
    // 在 transcript 里无所依附 ⇒ 模型看不到自己请求过哪些调用（真实 LLM 验收发现的「反复重做」）
    ChatMessage assistant_msg{"assistant", resp.text};
    assistant_msg.tool_calls = turn_calls;
    // Phase 4.2 / #48：assistant 消息记录**实际派发的物理模型**（空 = 未装配路由 ⇒ 不写）。
    if (!resp.routing.physical_model.empty()) {
      assistant_msg.model = resp.routing.physical_model;
    }
    conversation.push_back(std::move(assistant_msg));

    if (!wants_tools) {
      // #5 turn 边界注入：本轮已 respond，但队列里有 steering 消息 ⇒ 不 settle，
      // 把它作为下一轮的 user 消息继续跑（那才是「盯着 agent 改方向」的语义）。
      if (auto steering = take_steering()) {
        emit(bus_, "harness.turn.end",
             {{"turn", turn},
              {"decision", "respond"},
              {"text", resp.text},
              {"tool_results", nlohmann::json::array()}},
             session_id);
        conversation.push_back(ChatMessage{"user", *steering});
        continue;
      }
      out.response = assistant_text;
      out.ok = true;
      // ADR-0079 v1.3 #27：provider 因输出上限截断 ⇒ 可恢复（宿主做一次压缩 + 重跑）。
      // 这不是 provider 错误 ⇒ ok 仍为 true，但 stop_reason 必须可区分。
      out.stop_reason = (resp.finish_reason == "length") ? "length" : "settled";
      emit(bus_, "harness.turn.end",
           {{"turn", turn},
            {"decision", "respond"},
            {"text", resp.text},
            {"tool_results", nlohmann::json::array()}},
           session_id);
      break;
    }

    // AC-12：工具执行前补一次取消检查（取消后不得再尝试执行工具）。
    if (token.stop_requested()) {
      out.ok = false;
      out.stop_reason = "cancelled";
      out.error_message = "harness: cancelled before tool execution";
      snapshot_pending();
      emit(bus_, "harness.run.error",
           {{"error_code", "Cancelled"}, {"message", out.error_message}}, session_id);
      return out;
    }

    // 1.4b1 按需激活：模型按名调用了一个「当前只在索引里（deferred）」的工具 ⇒ 激活它。
    // 激活是**会话级**状态（不进 registry，避免跨会话泄漏与未加锁的读路径竞争）。
    for (const auto& call : turn_calls) {
      if (call.name == kToolSearchName) continue;       // 检索能力，不是待激活的工具
      if (is_declared(decl, call.name)) continue;      // 已在声明集里
      if (!is_deferred(decl, call.name)) continue;      // 不在索引里 ⇒ 不是 deferred
      if (std::find(activated_.begin(), activated_.end(), call.name) == activated_.end()) {
        activated_.push_back(call.name);
      }
    }

    // 1.4b2a：`tool_search` 由 harness 自己处理（不注册进 registry），其余调用走执行回路。
    // 合并时保持**原始调用顺序**（回填消息与调用一一对应）。
    std::vector<agenticdsl::ToolCall> exec_calls;
    std::vector<agenticdsl::ToolCall> search_calls;
    for (const auto& call : turn_calls) {
      if (call.name == kToolSearchName) {
        search_calls.push_back(call);
      } else {
        exec_calls.push_back(call);
      }
    }

    // Pi #53：`tool.before_call`（门控）—— 逐调用派发。
    // 被拒的调用**不进**执行回路，但仍**回填一条错误结果**（模型每个 tool_call 都必须有
    // 对应回填，否则协议断裂 ⇒ 下一轮模型会等一个永远不来的结果）。
    std::vector<agenticdsl::ToolCall> allowed_calls;
    std::map<std::string, std::string> denied_reasons;  // tool_call_id → 拒绝理由
    if (config_.extension_registry != nullptr) {
      for (const auto& call : exec_calls) {
        auto call_ev = make_extension_event(
            "tool.before_call",
            {{"turn", turn}, {"session_id", session_id}, {"tool", call.name},
             {"tool_call_id", call.id}, {"arguments", call.arguments}});
        if (config_.extension_registry->dispatch_extension_event(call_ev)) {
          allowed_calls.push_back(call);
        } else {
          denied_reasons[call.id] = call_ev.cancel_reason;
        }
      }
    } else {
      allowed_calls = exec_calls;
    }

    auto batch = agenticdsl::execute_tool_calls(
        registry_, allowed_calls, session_id, bus_,
        [this](const std::string& name) { return is_hidden_tool(name); },
        config_.approval_gate, config_.tool_output_limit, config_.tool_backend,
        // ADR-0091 §二.7.3：协议标注（成功 / 失败 / 本地拒绝全覆盖，由执行回路收尾处打标）。
        native_mode ? agenticdsl::ToolCallProtocol::kNativeToolCall
                    : agenticdsl::ToolCallProtocol::kFreeText,
        /*parallel=*/true,
        /*stream_redactor=*/nullptr,
        // ADR-0096 D1/D2：run 级作用域透传（缺省 = 旧语义）
        scope != nullptr ? scope->cancel_token : std::stop_token{},
        scope != nullptr ? scope->llm_provider : agenticdsl::LlmProviderResolver{},
        // ADR-0096 D4：run 级单账本透传给工具（工具只读其投影，不得改写账本）
        ledger);

    // 把被拒的调用按**原始调用顺序**合回结果序列（回填顺序恒等于调用顺序）。
    if (!denied_reasons.empty()) {
      std::vector<agenticdsl::ToolExecutionOutcome> merged_outcomes;
      std::vector<agenticdsl::ChatMessage> merged_messages;
      merged_outcomes.reserve(exec_calls.size());
      merged_messages.reserve(exec_calls.size());
      std::size_t bi = 0;
      for (const auto& call : exec_calls) {
        const auto it = denied_reasons.find(call.id);
        if (it != denied_reasons.end()) {
          agenticdsl::ToolExecutionOutcome outcome;
          outcome.call = call;
          outcome.result = agenticdsl::ToolResult::error(
              agenticdsl::ErrorCode::PermissionDenied,
              "tool call denied by extension: " + it->second);
          outcome.result.meta["error_code"] = "PermissionDenied";
          outcome.result.meta["error_message"] = it->second;
          merged_messages.push_back(
              agenticdsl::detail::make_tool_message(call, outcome.result));
          merged_outcomes.push_back(std::move(outcome));
        } else {
          merged_outcomes.push_back(batch.outcomes[bi]);
          merged_messages.push_back(batch.tool_messages[bi]);
          ++bi;
        }
      }
      batch.outcomes = std::move(merged_outcomes);
      batch.tool_messages = std::move(merged_messages);
    }

    // Pi #53：`tool.after_call`（通知类）—— 逐调用派发（含被拒的调用）。
    if (config_.extension_registry != nullptr) {
      for (const auto& outcome : batch.outcomes) {
        auto after_ev = make_extension_event(
            "tool.after_call",
            {{"turn", turn}, {"session_id", session_id}, {"tool", outcome.call.name},
             {"tool_call_id", outcome.call.id}, {"ok", outcome.result.ok}});
        config_.extension_registry->dispatch_extension_event(after_ev);
      }
    }

    // Pi #57 残余：记住本轮**最后一次**工具调用 ⇒ 下一轮的技能作用域解析器据此判断
    // 「模型是否刚读入了某个技能」。
    if (!batch.outcomes.empty()) {
      const auto& last = batch.outcomes.back().call;
      last_tool_name_ = last.name;
      last_tool_args_ = last.arguments;
    }

    // 检索结果：名字 + 一行描述（**不含 schema**）；模型对返回的名字按名调用即可激活。
    std::vector<agenticdsl::ChatMessage> search_messages;
    for (const auto& call : search_calls) {
      const std::string query = extract_tool_argument(call.arguments, "query");
      const auto hits = search_deferred_index(decl.deferred, query);
      std::string content;
      if (hits.empty()) {
        content = "未找到匹配的工具。可用工具名：";
        for (const auto& e : decl.deferred) content += e.name + " ";
      } else {
        content = "找到 " + std::to_string(hits.size()) + " 个候选工具（按名调用即可激活）：\n";
        for (const auto& e : hits) content += "- " + e.name + " — " + e.description + "\n";
      }
      search_messages.push_back(agenticdsl::ChatMessage{
          "tool", content, call.id, kToolSearchName});
      out.tool_calls += 1;
    }

    out.tool_calls += static_cast<int>(batch.outcomes.size());
    for (auto& m : batch.tool_messages) {
      conversation.push_back(std::move(m));
    }
    for (auto& m : search_messages) {
      conversation.push_back(std::move(m));
    }

    // #4：本轮工具结果摘要（只放 {tool, ok, tool_call_id}；完整结果在 transcript 与
    // `tool.execution.end` 里 —— 避免事件体积随工具输出膨胀）。
    nlohmann::json tool_results = nlohmann::json::array();
    for (const auto& outcome : batch.outcomes) {
      tool_results.push_back({{"tool", outcome.call.name},
                              {"ok", outcome.result.ok},
                              {"tool_call_id", outcome.call.id}});
    }
    for (const auto& call : search_calls) {
      // `tool_search` 是 harness 内建检索，也会以 role:"tool" 回填 ⇒ 一并计入本轮结果摘要。
      tool_results.push_back(
          {{"tool", kToolSearchName}, {"ok", true}, {"tool_call_id", call.id}});
    }

    emit(bus_, "harness.turn.end",
         {{"turn", turn},
          {"decision", "tool_call"},
          {"text", resp.text},
          {"tool_results", std::move(tool_results)}},
         session_id);

    // #5 turn 边界注入：工具轮结束后取一条 steering 消息，作为下一轮的 user 消息。
    if (auto steering = take_steering()) {
      conversation.push_back(ChatMessage{"user", *steering});
    }
  }

  // 消息折叠（§二.7）：一次 chat 内的多 turn 折叠为一条 assistant 消息。
  if (config_.fold_turns) {
    out.messages.clear();
    if (!out.response.empty()) {
      ChatMessage folded{"assistant", out.response};
      // Phase 4.2 / #48：折叠消息**同样**记录实际派发的物理模型（空 = 未装配路由 ⇒ 不写）。
      // ⚠️ NOT redundant: 折叠路径重建消息（不是复用 conversation 里那条）⇒ 漏设会让
      //    「折叠模式」下物理模型丢失（守卫：test_model_physical_observability 第 1 例）。
      if (!out.routing.physical_model.empty()) {
        folded.model = out.routing.physical_model;
      }
      out.messages.push_back(std::move(folded));
    }
  } else {
    for (const auto& m : conversation) {
      if (m.role == "assistant" || m.role == "tool") {
        out.messages.push_back(m);
      }
    }
  }

  // Pi #53：session 结束通知类扩展事件。
  if (config_.extension_registry != nullptr) {
    auto end_ev = make_extension_event(
        "session.end", {{"session_id", session_id}, {"turns", out.turns},
                        {"stop_reason", out.stop_reason}, {"ok", out.ok}});
    config_.extension_registry->dispatch_extension_event(end_ev);
  }

  emit(bus_, "harness.run.done",
       {{"turns", out.turns},
        {"stop_reason", out.stop_reason},
        {"tool_calls", out.tool_calls}},
       session_id);
  return out;
}

}  // namespace hydraforge::pdk
