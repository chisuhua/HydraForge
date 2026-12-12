#include "common/tools/registry.h"

#include <stdexcept>
#include <limits>

#include <mutex>
#include <set>

#include "common/log/log.h"                  // LOG_WARN（fail-closed 的可读反馈）
#include "common/policy/layer_profile.h"      // C6: check_registration_permission
#include "agenticdsl/contract/i_stream_redactor.h"  // 闸口完整类型（execution_policy.h 只前向声明）

namespace agenticdsl {

ToolRegistry::ToolRegistry() {
  register_default_tools();
}

void ToolRegistry::register_default_tools() {
    register_tool("web_search", 
        ToolMetadata{"web_search", "Search the web", "builtin", ToolCategory::ReadOnly, LayerProfile::Workflow, ApprovalPolicy{true, true, false, false}},
        [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
            auto it = args.find("query");
            std::string query = (it != args.end()) ? it->second : "default query";
            return nlohmann::json{{"results", "[MOCK] Search results for: " + query}};
        });

    register_tool("get_weather",
        ToolMetadata{"get_weather", "Get weather info", "builtin", ToolCategory::ReadOnly, LayerProfile::Workflow, ApprovalPolicy{true, true, false, false}},
        [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
            auto it = args.find("location");
            std::string loc = (it != args.end()) ? it->second : "unknown";
            return nlohmann::json{
                {"location", loc},
                {"condition", "Sunny"},
                {"temperature_c", 22}
            };
        });

    register_tool("calculate",
        ToolMetadata{"calculate", "Calculate expression", "builtin", ToolCategory::ReadOnly, LayerProfile::Workflow, ApprovalPolicy{true, true, false, false}},
        [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
            auto a_it = args.find("a");
            auto b_it = args.find("b");
            auto op_it = args.find("op");

            if (a_it == args.end() || b_it == args.end() || op_it == args.end()) {
                return nlohmann::json{{"error", "Missing arguments: a, b, op"}};
            }

            try {
                double a = std::stod(a_it->second);
                double b = std::stod(b_it->second);
                std::string op = op_it->second;

                if (op == "/" && b == 0.0) {
                    return nlohmann::json{{"error", "Division by zero"}};
                }

                double result = 0.0;
                if (op == "+") result = a + b;
                else if (op == "-") result = a - b;
                else if (op == "*") result = a * b;
                else if (op == "/") result = a / b;
                else return nlohmann::json{{"error", "Unsupported operator: " + op}};

                return nlohmann::json{{"result", result}};
            } catch (const std::exception& e) {
                return nlohmann::json{{"error", "Invalid number format"}};
            }
        });
}

std::shared_ptr<const ToolRegistry::Snapshot> ToolRegistry::load_snapshot() const {
  // 临界区里只做一次 shared_ptr 拷贝（引用计数 +1），**不**含遍历、**不**含拷贝 N 份
  // ToolMetadata ⇒ 这就是 design D3 说的"极短"，其代价由 AC-5 实测而非口头承诺。
  std::lock_guard<std::mutex> lock(*mutation_mutex_);
  return snapshot_;
}

bool ToolRegistry::has_tool(const std::string& name) const {
  // 函数工具面走快照；`llm_tools_` 是 D1 的**排除项**（见头文件保证边界），
  // 这里维持原样不是遗漏，是"不假装它也有保证"。
  return load_snapshot()->tools.count(name) > 0 || llm_tools_.count(name) > 0;
}

nlohmann::json ToolRegistry::call_tool(const std::string& name, const std::unordered_map<std::string, std::string>& args) {
  // ⚠️ 关键是**先把快照引用拿在手里再调用**：只要 snap 还活着，它持有的
  // std::function 就一定活着 ⇒ 并发 unregister 只是发布新快照，不会析构正在执行的
  // handler（AC-3 免 UAF 的机制；旧实现是 `tools_.find()` 后裸引用 ⇒ ASan 实测
  // heap-use-after-free）。
  auto snap = load_snapshot();
  auto it = snap->tools.find(name);
  if (it == snap->tools.end()) {
    return nlohmann::json{{"error", "Tool not found: " + name}};
  }

  try {
    return it->second(args);
  } catch (const std::exception& e) {
    return nlohmann::json{{"error", std::string("Tool execution failed: ") + e.what()}};
  }
}

std::vector<std::string> ToolRegistry::list_tools() const {
  auto snap = load_snapshot();
  std::vector<std::string> names;
  names.reserve(snap->tools.size() + llm_tools_.size());
  for (const auto& [name, _] : snap->tools) {
    names.push_back(name);
  }
  for (const auto& [name, _] : llm_tools_) {  // D1 排除项，原样保留
    names.push_back(name);
  }
  return names;
}

void ToolRegistry::register_tool_function(std::string name, ToolMetadata meta, ToolFunc fn) {
    std::lock_guard<std::mutex> lock(*mutation_mutex_);  // 写-写互斥 + 发布点（同一把锁）
    const auto current = snapshot_;

    // design D6 / 硬约束 3：四项策略校验**一条都不能松动**，且必须在构建新快照**之前**
    // —— 抛错时旧快照仍在发布 ⇒ 「失败零状态变更」（AC-4 有断言）。
    validate_registration_locked(*current, name, meta);

    // COW：拷一份 → 改副本 → 发布。读者要么看到旧切片、要么看到新切片，
    // 永远看不到"改了一半"的表（这正是它相对 shared_mutex 方案的语义优势）。
    auto next = std::make_shared<Snapshot>();
    next->tools = current->tools;
    next->metadata = current->metadata;
    next->tools_ctx = current->tools_ctx;
    next->tools[name] = std::move(fn);
    next->metadata[name] = std::move(meta);
    snapshot_ = std::move(next);
}

void ToolRegistry::register_tool_function_contextual(std::string name, ToolMetadata meta,
                                                     ToolFuncContextual fn) {
    std::lock_guard<std::mutex> lock(*mutation_mutex_);
    const auto current = snapshot_;
    validate_registration_locked(*current, name, meta);

    auto next = std::make_shared<Snapshot>();
    next->tools = current->tools;
    next->metadata = current->metadata;
    next->tools_ctx = current->tools_ctx;
    // 降级 shim：不 context 的旧调用路径仍可执行（拿不到 stream_chunk）
    next->tools[name] = [fn](const std::unordered_map<std::string, std::string>& args) {
        static const ToolCallContext kEmpty{};
        return fn(args, kEmpty);
    };
    next->tools_ctx[name] = std::move(fn);
    next->metadata[name] = std::move(meta);
    snapshot_ = std::move(next);
}

namespace {
// ── 流式脱敏闸口（change 2026-12-10-stream-redaction-gate，design D1 的**唯一汇聚点**）──
//
// 为什么放这里：所有调用链（Coordinator / agent 回路 / NodeExecutor 的两处直接调用）最终都从
// `call_tool_with_context` dispatch ⇒ 在这里包一层，天然覆盖全部**增量**路径，且**只包一次**
// （不会出现「coordinator 与 tool_call_executor 各包一次、同一块脱敏两遍」）。
// ⚠️ 两处 V1 回放（tool_call 回退 / dsl_call）**绕过**这里，由 NodeExecutor 单独接。
ToolCallContext apply_stream_gate(const ToolCallContext& ctx, const ToolMetadata& meta) {
  if (!ctx.stream_chunk) return ctx;  // 无消费者 ⇒ 无内容外发，闸口无事可做

  const auto sensitivity = classify_tool_sensitivity(meta);
  ToolCallContext gated = ctx;

  if (ctx.stream_redactor == nullptr) {
    // fail-closed（design D4）：敏感工具 + 无 redactor ⇒ **不产流**，且把 suppressed 打上标记。
    // 标记是给回放路径看的 —— 否则「不产增量」会被 V1 回放重新送出**终态原文**。
    if (sensitivity.sensitive) {
      // 2026-12-10（H 的 B 部分「配置面」）：fail-closed **不得静默** ——
      // 用户写了 `stream: true` 却看不到增量，必须知道原因（敏感 + 没注入闸口）。
      // 每工具只告警一次（否则高频调用会刷屏）。
      {
        static std::mutex warn_mu;
        static std::set<std::string> warned;
        std::lock_guard<std::mutex> lock(warn_mu);
        if (warned.insert(meta.name).second) {
          LOG_WARN("tool '" << meta.name
                            << "' output is judged sensitive but no stream redactor is injected"
                            << " => streaming suppressed (fail-closed). "
                            << "Inject set_stream_redactor() to enable streaming output.");
        }
      }
      if (gated.stream_counters) {
        gated.stream_counters->suppressed.store(true);
      }
      gated.stream_chunk = nullptr;  // 工具看到空回调 ⇒ 按其既有契约不产流
    }
    // 非敏感 + 无 redactor ⇒ 原样（逐字节不变）
    return gated;
  }

  IStreamRedactor* redactor = ctx.stream_redactor;
  auto inner = ctx.stream_chunk;
  auto counters = ctx.stream_counters;
  RedactionContext rc{meta.name, sensitivity.sensitive, sensitivity.basis};

  gated.stream_chunk = [redactor, inner = std::move(inner), counters, rc](std::string chunk) {
    if (counters) counters->offered.fetch_add(1);
    if (!redactor->redact(chunk, rc)) {
      // 拒绝 = 该块**不出现**（不是发空串）
      if (counters) counters->rejected.fetch_add(1);
      return;
    }
    if (counters) counters->emitted.fetch_add(1);
    inner(std::move(chunk));
  };
  return gated;
}
}  // namespace

nlohmann::json ToolRegistry::call_tool_with_context(
    const std::string& name, const std::unordered_map<std::string, std::string>& args,
    const ToolCallContext& ctx) {
    // 与 call_tool 同样的快照持有纪律：先拿 shared_ptr，再调用（免并发 unregister 的 UAF）。
    auto snap = load_snapshot();
    auto it = snap->tools_ctx.find(name);
    if (it == snap->tools_ctx.end()) {
        // 没有 contextual 实现 ⇒ 退回旧路径（含 LLM 工具语义不变）
        return call_tool(name, args);
    }
    // 闸口包裹（敏感工具无 redactor ⇒ 抑制；有 redactor ⇒ 逐块过闸）
    // ⚠️ metadata 也用于**流结束**时重建 `RedactionContext`（ADR-0072 D5 的 R1），
    //    所以这里把指针留到 tail flush（不复制 ToolMetadata）。
    const ToolMetadata* gate_meta = nullptr;
    ToolMetadata fallback_meta;
    if (auto mit = snap->metadata.find(name); mit != snap->metadata.end()) {
        gate_meta = &mit->second;
    } else {
        // 没登记 metadata ⇒ 按「未表态 ⇒ 敏感」保守处理（与 classify_tool_sensitivity 同口径）
        fallback_meta.name = name;
        fallback_meta.sensitive_output = std::nullopt;
        gate_meta = &fallback_meta;
    }
    ToolCallContext gated = apply_stream_gate(ctx, *gate_meta);

    nlohmann::json result;
    try {
        result = it->second(args, gated);
    } catch (const std::exception& e) {
        result = nlohmann::json{{"error", std::string("Tool execution failed: ") + e.what()}};
    }

    // ===== ADR-0072 D5 的 R1：流结束时交还 redactor 自己的 carry =====
    // 前置条件（ADR D2 五态）：必须有 redactor（态②/③不调）且必须有消费者。
    // ⚠️ tail 走**原始** `ctx.stream_chunk`（未包裹）：走 gated 会二次 redact + 误加 offered。
    if (ctx.stream_redactor != nullptr && ctx.stream_chunk) {
        const ToolSensitivity sens = classify_tool_sensitivity(*gate_meta);
        RedactionContext rc{name, sens.sensitive, sens.basis};
        std::string tail;
        if (ctx.stream_redactor->on_stream_end(tail, rc) && !tail.empty()) {
            std::string piece = std::move(tail);
            if (ctx.stream_redactor->redact(piece, rc)) {
                if (ctx.stream_counters) ctx.stream_counters->emitted.fetch_add(1);
                ctx.stream_chunk(std::move(piece));
            } else if (ctx.stream_counters) {
                ctx.stream_counters->rejected.fetch_add(1);
            }
        }
    }
    return result;
}

void ToolRegistry::validate_registration_locked(const Snapshot& current, const std::string& name,
                                                const ToolMetadata& meta) const {
    if (name.empty()) throw std::invalid_argument("ToolRegistry: tool name must not be empty");
    if (current.tools.count(name) || current.tools_ctx.count(name)) {
        throw std::invalid_argument("ToolRegistry: tool '" + name + "' already registered");
    }

    bool no_plan_or_agent = !meta.approval.requires_approval_in_plan && !meta.approval.requires_approval_in_agent;
    // 第三项尤其要紧：Phase 4.1 的 MCP 工具正是靠「category=Network + 要求审批」
    // 才不被这道校验拒掉；静默松动会让 fail-closed 守卫消失，而症状是"注册成功了"。
    bool dangerous = (meta.category == ToolCategory::Execute || meta.category == ToolCategory::Network || meta.category == ToolCategory::StateModify);
    if (no_plan_or_agent && dangerous) {
        throw std::invalid_argument("ToolRegistry: tool '" + name + "' has dangerous category but no plan or agent approval");
    }

    if (!meta.allowed_layers.empty()) {
        bool found = false;
        for (auto& l : meta.allowed_layers) { if (l == meta.min_layer) found = true; }
        if (!found) throw std::invalid_argument("ToolRegistry: min_layer not in allowed_layers for '" + name + "'");
    }
}

void ToolRegistry::unregister_tool_function(const std::string& name) {
    std::lock_guard<std::mutex> lock(*mutation_mutex_);  // 写-写互斥 + 发布点
    const auto current = snapshot_;
    // 未知名 ⇒ **真的什么都不做**（连新快照都不发布）。旧实现是两次 erase（no-op），
    // 语义相同，但 COW 下若无条件发布会白付一次整表拷贝。
    if (!current->tools.count(name) && !current->metadata.count(name) &&
        !current->tools_ctx.count(name)) return;
    auto next = std::make_shared<Snapshot>();
    next->tools = current->tools;
    next->metadata = current->metadata;
    next->tools_ctx = current->tools_ctx;
    next->tools.erase(name);
    next->metadata.erase(name);
    next->tools_ctx.erase(name);
    snapshot_ = std::move(next);
}

void ToolRegistry::register_llm_tool(std::string name, std::unique_ptr<ILLMTool> tool, const LLMParams& default_params) {
  std::lock_guard<std::mutex> lock(*mutation_mutex_);  // D3: 写-写互斥
  llm_tools_[std::move(name)] = LLMToolEntry{std::move(tool), default_params};
}

bool ToolRegistry::is_llm_tool(const std::string& name) const {
  return llm_tools_.count(name) > 0;
}

const LLMParams& ToolRegistry::get_llm_params(const std::string& name) const {
  auto it = llm_tools_.find(name);
  if (it == llm_tools_.end()) {
    throw std::runtime_error("Not an LLM tool: " + name);
  }
  return it->second.default_params;
}

namespace {
// LLM 参数合并（defaults + overrides 的「非默认值才覆盖」口径）—— 抽出来供两条调用路径共用。
LLMParams merge_llm_params(const LLMParams& defaults, const LLMParams& overrides) {
  const LLMParams kDefaults{};
  LLMParams merged = defaults;
  if (overrides.temperature != kDefaults.temperature) merged.temperature = overrides.temperature;
  if (overrides.max_tokens != kDefaults.max_tokens) merged.max_tokens = overrides.max_tokens;
  if (overrides.top_p != kDefaults.top_p) merged.top_p = overrides.top_p;
  if (overrides.n_ctx != kDefaults.n_ctx) merged.n_ctx = overrides.n_ctx;
  if (overrides.n_threads != kDefaults.n_threads) merged.n_threads = overrides.n_threads;
  if (!overrides.model.empty()) merged.model = overrides.model;
  return merged;
}
}  // namespace

LlmStreamOutcome ToolRegistry::call_llm_tool_stream(
    const std::string& name, const std::string& prompt, const LLMParams& params,
    const std::function<void(std::string)>& on_chunk) {
  auto it = llm_tools_.find(name);
  if (it == llm_tools_.end()) {
    return LlmStreamOutcome{false, "LLM tool not found: " + name, 0, LlmDeliveryMode::kOneShot, false};
  }

  try {
    const LLMParams merged_params = merge_llm_params(it->second.default_params, params);

    // 工具是否提供**真流式**？⇒ 动态探测 `ILLMToolStreaming`（独立接口 ⇒ 既有工具零改动）
    if (auto* streaming = dynamic_cast<ILLMToolStreaming*>(it->second.tool.get())) {
      LlmStreamOutcome outcome = streaming->generate_stream_delta(prompt, merged_params, on_chunk);
      if (outcome.ok && cost_callback_) {
        try {
          cost_callback_(outcome.tokens_generated, merged_params.model);
        } catch (...) {
        }
      }
      return outcome;
    }

    // 不支持流式 ⇒ **一次性**交出全文（mode = kOneShot ⇒ 调用方不得称其为实时）
    auto result = it->second.tool->generate(prompt, merged_params);
    if (result.success) {
      if (on_chunk) on_chunk(result.text);
      if (cost_callback_) {
        try {
          cost_callback_(result.tokens_generated, merged_params.model);
        } catch (...) {
        }
      }
    }
    return LlmStreamOutcome{result.success, result.error, result.tokens_generated,
                            LlmDeliveryMode::kOneShot, false};
  } catch (const std::exception& e) {
    return LlmStreamOutcome{false, std::string("LLM tool execution failed: ") + e.what(), 0,
                            LlmDeliveryMode::kOneShot, false};
  }
}

bool ToolRegistry::supports_llm_streaming(const std::string& name) const {
  auto it = llm_tools_.find(name);
  if (it == llm_tools_.end()) return false;
  return dynamic_cast<const ILLMToolStreaming*>(it->second.tool.get()) != nullptr;
}

nlohmann::json ToolRegistry::call_llm_tool(const std::string& name, const std::string& prompt, const LLMParams& params) {
  auto it = llm_tools_.find(name);
  if (it == llm_tools_.end()) {
    return nlohmann::json{{"error", "LLM tool not found: " + name}};
  }

  try {
    // 参数合并**抽成 helper** ⇒ `call_llm_tool` 与 `call_llm_tool_stream` **同口径**（不各自漂移）
    const LLMParams merged_params = merge_llm_params(it->second.default_params, params);

    auto result = it->second.tool->generate(prompt, merged_params);

    nlohmann::json json_result;
    json_result["success"] = result.success;
    if (result.success) {
      json_result["text"] = result.text;
      json_result["tokens_generated"] = result.tokens_generated;

      if (cost_callback_) {
        try {
          cost_callback_(result.tokens_generated, merged_params.model);
        } catch (...) {
        }
      }
    } else {
      json_result["error"] = result.error;
    }
    return json_result;
  } catch (const std::exception& e) {
    return nlohmann::json{{"error", std::string("LLM tool execution failed: ") + e.what()}};
  }
}

void validate_tool_metadata(const ToolMetadata& meta) {
  check_registration_permission(meta);
}

std::vector<std::pair<std::string, ToolMetadata>> ToolRegistry::list_metadata() const {
  // harness 每轮 build_tool_declarations() 都走这条 ⇒ 它是"读路径必须安全"的直接原因。
  // 拿到快照后**不持锁**遍历：写者不会阻塞本函数的拷贝，读者也不会把写者饿死。
  auto snap = load_snapshot();
  std::vector<std::pair<std::string, ToolMetadata>> result;
  result.reserve(snap->metadata.size());
  for (const auto& [name, meta] : snap->metadata) result.emplace_back(name, meta);
  return result;
}

} // namespace agenticdsl