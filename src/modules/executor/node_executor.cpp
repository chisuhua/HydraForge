// modules/executor/src/node_executor.cpp
#include "executor/node_executor.h"
#include "agenticdsl/contract/i_stream_redactor.h"  // 2026-12-10: 闸口完整类型
#include "common/utils/json_string_stream_encoder.h"  // 2026-12-11: JSON 字符串增量编码（Q3①）
#include "agenticdsl/executor/signature_validator.h"
#include "common/llm/llm_types.h" // C₁.2: 需要完整定义（生成 GenerationRequest/ILLMProvider）
#include "common/log/log.h"  // agenticdsl::log facade
#include "common/utils/template_renderer.h" // 引入 InjaTemplateRenderer (for rendering)
#include "core/types/tool_result.h" // Phase 1 Sprint 1a (S1a.T2): ToolResult envelope parsing (ADR-0023)
#include "agenticdsl/tools/tool_chain.h" // Pi #38: 工具调用链 ID 传播
#include "agenticdsl/stream/utf8_chunk.h" // Phase 2.3: UTF-8 码点边界切片（CJK/emoji 不乱码）
#include "modules/parser/markdown_parser.h" // Stage 4 Task 20: 仅在 .cpp 内用于默认 shim，不再被 header 引入
#include "scheduler/execution_session.h" // C12 §4 + §6.0: BudgetExceededException (executor 不调用 session_ 方法, 避免链接循环)
#include "yield_stream_bridge.h" // C12 §6a: IGenerationStream pull-based bridge
#include <stdexcept>
#include <stop_token>
#include <inja/inja.hpp> // For RenderError
#include <algorithm>
#include <cctype>
#include <thread> // For std::this_thread::sleep_for (if needed for mock)
#include <chrono> // For std::chrono_literals + std::chrono::steady_clock
#include <string>
#include "agenticdsl/contract/bus_event.h" // BusEvent 统一事件信封
#include "agenticdsl/contract/event_builder.h" // ADR-0068 EventBuilder 链式构造

// C4 Sprint 14 (ADR-0031 P3-P4, Oracle ses_0ed4408faffeLv8VfrC0s5PzW7): ToolCoordinator
#include "common/tools/tool_coordinator.h"
#include "common/policy/fail_closed_readonly_policy.h"  // ADR-0092 D6: 无策略路径判定
#include "common/policy/approval_handler.h"  // ADR-0092 D6: 默认策略的判定入口
#include "common/policy/dangerous_patterns.h"  // 2026-12-18: 危险命令守卫（单一判据，与 ToolCoordinator 共用）

namespace agenticdsl {

namespace {

/// ADR-0072 D5（change 2026-12-12-adr0072-post-hook-stream-impl）：交出 redactor 自己的 carry。
///
/// - `redactor == nullptr` ⇒ **不调**（ADR D2 五态中的态②/③：无闸口 / 被抑制）；
/// - `on_stream_end` 返回 false 或 tail 为空 ⇒ 无事可做；
/// - 过闸通过 ⇒ 交 `push` 外发（`counters` 非空时计 `emitted`）；被拒 ⇒ 计 `rejected` 且不外发。
///
/// ⚠️ 刻意**不**处理工具自身的 UTF-8 carry（那归生产者）；`encoder.finish()` 的尾帧也**不**走这里（ADR D5 的 R4）。
void flush_redactor_carry(IStreamRedactor* redactor, const RedactionContext& rc,
                          const std::function<void(std::string)>& push,
                          StreamGateCounters* counters = nullptr) {
  if (redactor == nullptr || !push) return;
  std::string tail;
  if (!redactor->on_stream_end(tail, rc) || tail.empty()) return;
  std::string piece = std::move(tail);
  if (redactor->redact(piece, rc)) {
    if (counters != nullptr) counters->emitted.fetch_add(1);
    push(std::move(piece));
  } else if (counters != nullptr) {
    counters->rejected.fetch_add(1);
  }
}

}  // namespace

// ADR-0096 D4（run-ledger-subengine-wiring）：GenerationResult → LedgerUsage（token 维；
// USD 维 not_applicable，归 H3）。空 token ⇒ unavailable（不得 0 伪装 exact）。
static LedgerUsage ledger_usage_from_generation(const GenerationResult& r) {
  LedgerUsage u;
  const bool has_tokens = r.prompt_tokens > 0 || r.completion_tokens > 0;
  const Precision p = has_tokens ? Precision::exact : Precision::unavailable;
  u.input_tokens = LedgerDim{static_cast<std::int64_t>(r.prompt_tokens), p};
  u.output_tokens = LedgerDim{static_cast<std::int64_t>(r.completion_tokens), p};
  u.cost_usd = LedgerDim{0, Precision::not_applicable};  // USD 维 → H3
  return u;
}

// ADR-0098 D2：结构化 outcome → 拒绝原因（**单点映射**，执行器不重算 policy）。
//
// - `denied_by_policy`   ⇒ `DenialReason::denied_by_policy`（策略判定拒绝）
// - `no_transport`       ⇒ `DenialReason::no_transport`（无审批通道）
// - `denied_by_approval` ⇒ `DenialReason::denied_by_approval`（callback 明确拒绝）
//
// ⚠ 子引擎路径的**既有三格判定序优先**（`node_executor.cpp` 内联保留，本函数只兜底三格不命中时）。
static DenialReason reason_from_approval_outcome(ApprovalOutcome outcome) {
  switch (outcome) {
    case ApprovalOutcome::denied_by_policy:   return DenialReason::denied_by_policy;
    case ApprovalOutcome::no_transport:       return DenialReason::no_transport;
    case ApprovalOutcome::denied_by_approval: return DenialReason::denied_by_approval;
    case ApprovalOutcome::approved:           break;  // 不会走到（调用点已判 approved）
  }
  return DenialReason::denied_by_approval;
}

// C₁.2 迁移：构造函数从 LlamaAdapter* 改为 ILLMProvider*
// Stage 4 Task 20: 此构造函数保留为 shim，内部创建默认 MarkdownParser 并委托给主构造函数
// Phase 1 Sprint 1b (S1b.T3): 透传 bus 参数（默认 nullptr 走原有静默路径）
// P1.T4 (2026-06-18): ToolRegistry& → IToolRegistry& (依赖倒置)
NodeExecutor::NodeExecutor(IToolRegistry& tool_registry, ILLMProvider* llm_provider,
                           IInteractionBus* bus)
    : NodeExecutor(tool_registry, llm_provider,
                   std::make_unique<MarkdownParser>(), bus) {
    // llm_provider_ 可能为 nullptr，NodeExecutor 需要处理这种情况
}

// delegate constructor — 完整 5 参数
// Phase 1 Sprint 1b (S1b.T3): 接收 bus 参数（非 owning），存为 bus_ 成员
// P1.T4: ToolRegistry& → IToolRegistry&
NodeExecutor::NodeExecutor(IToolRegistry& tool_registry, ILLMProvider* llm_provider,
                            std::unique_ptr<IParser> parser, IInteractionBus* bus)
    : tool_registry_(tool_registry), llm_provider_(llm_provider),
      parser_(std::move(parser)), bus_(bus), session_(nullptr) {}


Context NodeExecutor::execute_node(Node* node, const Context& ctx, BudgetChecker budget_checker,
                                   std::stop_token token) {
    Context context_with_resources = ctx;

    check_permissions(node->permissions, node->path);

    switch (node->type) {
        case NodeType::START:
            return execute_start(dynamic_cast<const StartNode*>(node), context_with_resources);
        case NodeType::END:
            return execute_end(dynamic_cast<const EndNode*>(node), context_with_resources);
        case NodeType::ASSIGN:
            return execute_assign(dynamic_cast<const AssignNode*>(node), context_with_resources);
        case NodeType::DSL_CALL:
            return execute_dsl_node(dynamic_cast<const DSLNode*>(node), context_with_resources, token);
        case NodeType::TOOL_CALL:
            return execute_tool_call(dynamic_cast<const ToolCallNode*>(node), context_with_resources);
        case NodeType::RESOURCE:
            return execute_resource(dynamic_cast<const ResourceNode*>(node), context_with_resources);
        case NodeType::FORK:
        case NodeType::JOIN:
            throw std::logic_error("ForkNode/JoinNode reached NodeExecutor - scheduler routing bug");
        case NodeType::GENERATE_SUBGRAPH:
            return execute_generate_subgraph(dynamic_cast<const GenerateSubgraphNode*>(node), context_with_resources);
        case NodeType::ASSERT:
            return execute_assert(dynamic_cast<const AssertNode*>(node), context_with_resources);
        case NodeType::YIELD:
            return execute_yield(dynamic_cast<const YieldNode*>(node), context_with_resources, budget_checker, token);
        default:
            throw std::runtime_error("Unknown node type during execution: " + std::to_string(static_cast<int>(node->type)));
    }
}

void NodeExecutor::check_permissions(const std::vector<std::string>& perms, const NodePath& node_path) {
    // 简单实现：检查是否有权限要求，如果有，假设都需要（实际应用中需更细粒度）
    for (const auto& perm : perms) {
        // Example: "tool: web_search"
        if (perm.substr(0, 5) == "tool:") {
            std::string tool_name = perm.substr(6); // Extract name after "tool: "
            if (!tool_registry_.has_tool(tool_name)) {
                // ADR-0097 D2/D5：生成图自签的 `permissions` **不构成授权** ——
                // 声明指向未注册的工具 ⇒ 拒绝（授权只读注册表元数据 + 父策略）。
                // - 子引擎路径：typed 拒绝 + 审计（错误码单点映射 ⇒ ToolNotRegistered）。
                // - 宿主路径：保持既有行为（裸 std::runtime_error；error_code=nullopt）。
                if (subengine_ctx_) {
                    // 自签声明指向未注册工具 ⇒ 不构成授权（T14：denied_by_tool_face / PermissionDenied）
                    deny_tool_call(tool_name, node_path, DenialReason::denied_by_tool_face,
                                   "Permission denied: Tool '" + tool_name + "' not available for node: " + node_path);
                } else {
                    throw std::runtime_error("Permission denied: Tool '" + tool_name + "' not available for node: " + node_path);
                }
            }
        }
        // Add more permission checks as needed (network, file, etc.)
    }
    // 例如，检查 perms 中是否包含 "network" 或 "tool: web_search" 等
    // 这里只是示例，实际权限检查逻辑会更复杂
}

Context NodeExecutor::execute_start(const StartNode* node, const Context& ctx) {
    // Start 节点通常不修改上下文，直接返回
    return ctx;
}

Context NodeExecutor::execute_end(const EndNode* node, const Context& ctx) {
    // End 节点通常不修改上下文，直接返回
    // 其终止逻辑由 TopoScheduler 处理
    return ctx;
}

Context NodeExecutor::execute_assign(const AssignNode* node, const Context& ctx) {
    Context new_context = ctx;
    for (const auto& [key, template_str] : node->assign) {
        try {
            std::string rendered_value = InjaTemplateRenderer::render(template_str, ctx);
            new_context[key] = rendered_value; // 赋值到新的上下文
        } catch (const inja::RenderError& e) {
            throw std::runtime_error("Template rendering failed for key '" + key + "': " + std::string(e.what()));
        }
    }
    return new_context;
}

Context NodeExecutor::execute_dsl_node(const DSLNode* node, const Context& ctx, std::stop_token token) {
    Context new_context = ctx;

    // ADR-0072 D1 阶段 B: stream 分支 (V1 切片回放, per Oracle B3 诚实化语义)
    // 触发条件: metadata["stream"] 严格 JSON bool true AND stream_sink_ 已注入
    bool stream_requested = node->metadata.is_object() &&
        node->metadata.contains("stream") &&
        node->metadata["stream"].is_boolean() &&
        node->metadata["stream"].get<bool>();

    if (stream_requested && stream_sink_ == nullptr) {
        LOG_WARN("stream:true ignored: no sink registered for node: " << node->path);
    }

    if (stream_requested && stream_sink_ != nullptr && !node->output_keys.empty()) {
        // 2026-12-11（工作项 ③）：真流式路径。
        // ⚠️ 「能否真流式」看**注册表是否实现流式扩展** + **该 LLM 工具是否支持** ⇒
        //    二者任一为否 ⇒ 走既有回放路径（**行为不变**）。
        auto* streaming_registry = as_streaming_registry(tool_registry_);
        const bool can_stream_live = streaming_registry != nullptr &&
                                     streaming_registry->supports_llm_streaming(node->llm_tool_name);
        if (!can_stream_live) {
            // ===== 既有回放路径（V1：完成后切片）=====
            // V1: 内联同步路径 (避免新增 execute_dsl_node_sync 重复声明)
            // 走完后切片 key 输出值至 sink, 然后 close(nullopt) 标记 EOF
            if (ctx.contains(node->output_keys[0])) {
                new_context[node->output_keys[0]] = ctx[node->output_keys[0]];
            } else {
                std::string rendered_prompt = InjaTemplateRenderer::render(node->prompt_template, ctx);
                nlohmann::json result = tool_registry_.call_llm_tool(
                    node->llm_tool_name, rendered_prompt, node->llm_params);
                if (!result.value("success", false)) {
                    throw std::runtime_error("LLM generation failed: " +
                        result.value("error", "Unknown error"));
                }
                // F1 V2 fix (same as main path): check before get<string>() to
                // handle null/non-string + whitespace-only (V2 adds whitespace coverage).
                const auto& text_value = result["text"];
                bool is_empty_response = false;
                if (text_value.is_null()) {
                    is_empty_response = true;
                } else if (text_value.is_string()) {
                    std::string s = text_value.get<std::string>();
                    is_empty_response = s.empty() || std::all_of(s.begin(), s.end(),
                        [](unsigned char c){ return std::isspace(c); });
                }
                if (is_empty_response) {
                    throw std::runtime_error(
                        "LLM call returned null/empty/whitespace response for node '" +
                        node->path + "' output_key '" + node->output_keys[0] + "' "
                        "(stream path). Check provider model availability or response format.");
                }
                new_context[node->output_keys[0]] = text_value.get<std::string>();
            }
            // 切片输出值推送至 sink
            std::string text = new_context[node->output_keys[0]].dump();
            // 2026-12-10（stream-redaction-gate，design D4.1）：`dsl_call` 回放**也**过闸。
            // ⚠️ 该路径外发的是 **LLM 工具**的文本输出，而 LLM 工具经 `register_llm_tool` 注册、
            //    不携带 `ToolMetadata` ⇒ **无法判定敏感性** ⇒ 这里**不适用**「敏感 ⇒ 不产流」
            //    （否则所有 `stream: true` 的 LLM 流式会被整体抑制），只适用「有 redactor ⇒ 基础扫描」。
            RedactionContext rc{node->llm_tool_name, false, SensitivityBasis::kExplicitFalse};
            // Phase 2.3：按 UTF-8 码点边界切片（固定字节数会切断 CJK/emoji ⇒ 乱码）。
            for (auto& chunk : agenticdsl::utf8_chunks(text, kStreamChunkSize)) {
                std::string piece = std::move(chunk);
                if (stream_redactor_ != nullptr && !stream_redactor_->redact(piece, rc)) {
                    continue;  // 拒绝 ⇒ 该块不出现
                }
                stream_sink_->push(std::move(piece));
            }
            // ADR D5 的 R2：`dsl_call` 回放结束后交还 redactor carry（无 counters ⇒ 不计闸口计数）
            flush_redactor_carry(stream_redactor_, rc,
                                 [this](std::string c) { stream_sink_->push(std::move(c)); });
            stream_sink_->close(std::nullopt);
            return new_context;
        }

        // ===== 真流式路径（Q1① / Q3① / Q4① / Q5）=====

        // Q4①：同一 sink **同时只允许一个活动流** ⇒ 并行流式节点串行化
        //（消除「两条长流交错 + 先结束者 close() 让后一节点后续 push 失效」）
        {
            std::unique_lock<std::mutex> gate_lock(stream_gate_mu_);
            stream_gate_cv_.wait(gate_lock, [this] { return !stream_active_; });
            stream_active_ = true;
        }
        struct StreamGateGuard {
            NodeExecutor* self;
            ~StreamGateGuard() {
                {
                    std::lock_guard<std::mutex> lock(self->stream_gate_mu_);
                    self->stream_active_ = false;
                }
                self->stream_gate_cv_.notify_one();
            }
        } stream_gate_guard{this};

        const std::string rendered_prompt = InjaTemplateRenderer::render(node->prompt_template, ctx);

        // Q3①：sink 继续收 **JSON 字符串编码** ⇒ 增量分片须能拼回合法 JSON 字符串
        JsonStringStreamEncoder encoder;
        std::string pending_ws;    // Q5：前导纯空白**暂存**（不外发）
        std::string full;          // 终态全文（**原始**，未脱敏 —— 与回放路径一致）
        bool released = false;     // 是否已释放过内容
        bool pushed_any = false;   // 是否已推出过字节（决定首块引号与末块引号）

        RedactionContext rc{node->llm_tool_name, false, SensitivityBasis::kExplicitFalse};
        auto push_encoded = [&](std::string encoded) {
            if (encoded.empty()) return;
            if (!pushed_any) {
                encoded = JsonStringStreamEncoder::prefix() + encoded;   // 首块：起始引号
                pushed_any = true;
            }
            stream_sink_->push(std::move(encoded));
        };
        auto emit_raw = [&](const std::string& raw) {
            if (raw.empty()) return;
            std::string payload = raw;
            if (stream_redactor_ != nullptr) {
                // 过闸（与回放路径同口径）：拒绝 ⇒ 该块不出现
                if (!stream_redactor_->redact(payload, rc)) return;
            }
            push_encoded(encoder.feed(payload));
        };
        auto on_chunk = [&](std::string raw) {
            if (!released) {
                const bool all_ws = !raw.empty() && std::all_of(raw.begin(), raw.end(),
                    [](unsigned char c){ return std::isspace(c); });
                if (all_ws) {
                    pending_ws += raw;   // Q5：前导纯空白先暂存
                    return;
                }
                released = true;
                emit_raw(pending_ws);    // 按原顺序释放暂存的空白
                pending_ws.clear();
            }
            full += raw;               // 终态累加**原始**文本
            emit_raw(raw);
        };

        const LlmStreamOutcome outcome = streaming_registry->call_llm_tool_stream(
            node->llm_tool_name, rendered_prompt, node->llm_params, on_chunk);

        if (!outcome.ok) {
            // Q5：失败 / 取消 ⇒ **已发部分保留**（不可撤回），但**不**推结束引号（内容不完整），
            //     用 `close(err)` 收尾 ⇒ 消费方 drain 后可由 `error()` 区分失败。
            // ADR D5 的 R3：取消/失败**也必须**先交出 redactor carry（否则取消分支会静默跳过 tail）。
            flush_redactor_carry(stream_redactor_, rc,
                                 [&](std::string c) { push_encoded(std::move(c)); });
            const LLMError::Code code = outcome.cancelled ? LLMError::Code::Cancelled
                                                           : LLMError::Code::Unknown;
            stream_sink_->close(LLMError(code, outcome.error.empty()
                                                    ? "LLM streaming failed" : outcome.error));
            throw std::runtime_error("LLM generation failed: " +
                (outcome.error.empty() ? std::string("Unknown error") : outcome.error));
        }

        // Q5：整份纯空白 ⇒ **零 chunk 外发** + 错误关闭（此时 pending_ws 从未释放 ⇒ 没外发过字节）
        const bool blank = full.empty() || std::all_of(full.begin(), full.end(),
            [](unsigned char c){ return std::isspace(c); });
        if (blank) {
            // ADR D5 的 R3：空白失败同属「终态失败」⇒ 同样交出 carry（默认实现无 tail，不破坏 Q5 的零外发）
            flush_redactor_carry(stream_redactor_, rc,
                                 [&](std::string c) { push_encoded(std::move(c)); });
            stream_sink_->close(LLMError(LLMError::Code::Unknown,
                "LLM call returned null/empty/whitespace response (stream path)"));
            throw std::runtime_error(
                "LLM call returned null/empty/whitespace response for node '" +
                node->path + "' output_key '" + node->output_keys[0] + "' "
                "(stream path). Check provider model availability or response format.");
        }

        // 成功：提交终态（**原始**文本，与回放路径一致）
        new_context[node->output_keys[0]] = full;
        // 收尾：flush 编码器 carry（UTF-8 残缺尾部）+ 结束引号
        {
            const std::string tail = encoder.finish();
            if (!tail.empty()) {
                std::string payload = tail;
                if (stream_redactor_ != nullptr) {
                    if (!stream_redactor_->redact(payload, rc)) {
                        stream_sink_->close(LLMError(LLMError::Code::Unknown, "redactor rejected tail"));
                        throw std::runtime_error("LLM streaming failed: redactor rejected tail");
                    }
                }
                push_encoded(payload);
            }
        }
        // ADR D5 的 R3（成功路径）：编码器尾帧之后、结束引号之前交还 redactor carry
        // （R4 = 编码器尾帧本身**不**走 `on_stream_end`，它是编码器 carry 不是 redactor carry）
        flush_redactor_carry(stream_redactor_, rc,
                             [&](std::string c) { push_encoded(std::move(c)); });
        if (pushed_any) {
            stream_sink_->push(JsonStringStreamEncoder::suffix());   // 末块：结束引号
        }
        stream_sink_->close(std::nullopt);
        return new_context;
    }

    if (node->output_keys.empty()) {
        throw std::runtime_error("DSLNode has no output_keys: " + node->path);
    }
    const std::string& key = node->output_keys[0];

    // If context already supplies a value for this output_key, treat it as a mock and skip LLM call
    if (ctx.contains(key)) {
        new_context[key] = ctx[key];
        return new_context;
    }

    // Phase 1 Sprint 1b (S1b.T3): 入口推送 dsl.call.started 事件 (REQ-BUS-003 Scenario)
    if (bus_) {
        bus_->emit(agenticdsl::EventBuilder("dsl.call.started")
            .args(nlohmann::json{
                {"node_path", node->path},
                {"llm_tool_name", node->llm_tool_name}
            })
            .meta(nlohmann::json{{"prompt", ""}})
            .build());  // 实际 prompt 在渲染后再次推送更准确；started 仅透出元信息
    }

    std::string rendered_prompt;
    try {
        // Render prompt template
        rendered_prompt = InjaTemplateRenderer::render(node->prompt_template, ctx);

        // Call LLM via ToolRegistry
        nlohmann::json result = tool_registry_.call_llm_tool(node->llm_tool_name, rendered_prompt, node->llm_params);

        // Check result
        if (!result.value("success", false)) {
            throw std::runtime_error("LLM generation failed: " + result.value("error", "Unknown error"));
        }

        // F1 V2 fix (per openspec/changes/2026-09-30-fix-chatsession-empty-llm-response):
        // 检查 result["text"] 在 get<string>() 之前, 避免 nlohmann::json::type_error.302
        // 在赋值行提前抛 (null / non-string 类型). 覆盖 3 类空响应:
        //   1. null JSON 值 (V2 新覆盖)
        //   2. empty string (F1 保留, regression guard)
        //   3. whitespace-only string "   \n\t  " (V2 新覆盖, 真正 silent pass)
        const auto& text_value = result["text"];
        bool is_empty_response = false;
        if (text_value.is_null()) {
            is_empty_response = true;
        } else if (text_value.is_string()) {
            std::string s = text_value.get<std::string>();
            is_empty_response = s.empty() || std::all_of(s.begin(), s.end(),
                [](unsigned char c){ return std::isspace(c); });
        }
        if (is_empty_response) {
            throw std::runtime_error(
                "LLM call returned null/empty/whitespace response for node '" +
                node->path + "' output_key '" + key + "'. "
                "Check provider model availability, prompt template, or response format.");
        }
        new_context[key] = text_value.get<std::string>();

        // Phase 1 Sprint 1b (S1b.T3): 成功退出时推送 dsl.call.completed 事件
        if (bus_) {
            bus_->emit(agenticdsl::EventBuilder("dsl.call.completed")
                .args(nlohmann::json{
                    {"node_path", node->path},
                    {"output_key", key}
                })
                .meta(nlohmann::json{{"text", new_context[key]}})
                .build());
        }

    } catch (const inja::RenderError& e) {
        throw std::runtime_error("Prompt template rendering failed for node '" + node->path + "': " + std::string(e.what()));
    }

    return new_context;
}

Context NodeExecutor::execute_tool_call(const ToolCallNode* node, const Context& ctx) {
    // ADR-0072 D1 阶段 B: stream 分支 (V1 切片回放, per Oracle B3 诚实化语义)
    bool stream_requested = node->metadata.is_object() &&
        node->metadata.contains("stream") &&
        node->metadata["stream"].is_boolean() &&
        node->metadata["stream"].get<bool>();

    if (stream_requested && stream_sink_ == nullptr) {
        LOG_WARN("stream:true ignored: no sink registered for node: " << node->path);
    }

    if (stream_requested && stream_sink_ != nullptr) {
        // V1: 内联同步路径, 完成后切片 tool_result.data 至 sink
        std::unordered_map<std::string, std::string> rendered_args;
        for (const auto& [key, tmpl] : node->arguments) {
            rendered_args[key] = InjaTemplateRenderer::render(tmpl, ctx);
        }
        std::string rendered_tool_name = InjaTemplateRenderer::render(node->tool_name, ctx);
        // ADR-0097 V1 T11：工具面声明校验优先于注册存在性。
        if (subengine_ctx_ && subengine_ctx_->tool_face != ToolFaceMode::isolated) {
            deny_tool_call(rendered_tool_name, node->path, DenialReason::tool_face_not_enabled,
                           "Tool '" + rendered_tool_name +
                               "' rejected: tool face is not enabled in this release");
        }
        if (!tool_registry_.has_tool(rendered_tool_name)) {
            // ADR-0097 D3：未注册 ⇒ 审计记录（not_registered）+ typed 异常
            deny_tool_call(rendered_tool_name, node->path, DenialReason::not_registered,
                           "Tool '" + rendered_tool_name + "' not registered for node: " + node->path);
        }
        // 2026-12-09：优先把工具**执行中的增量**直接推给 sink（真流式）；
        // 生产者不产出增量（工具未接 `stream_chunk`）时回退 V1 完成后切片回放。
        std::size_t streamed_chunks = 0;
        auto on_chunk = [this, &streamed_chunks](std::string chunk) {
            if (stream_sink_) {
                stream_sink_->push(std::move(chunk));
                ++streamed_chunks;
            }
        };
        auto gate_counters = std::make_shared<StreamGateCounters>();
        auto [tool_result, new_context] = dispatch_to_tool(
            rendered_tool_name, node->path, rendered_args, {}, std::move(on_chunk), gate_counters);
        new_context = ctx;
        if (!tool_result.ok && !handle_tool_errors(node, tool_result)) {
            return new_context;
        }
        process_output_keys(new_context, node->output_keys, tool_result.data);
        // ⚠️ 回退门控（design D4，**不要**退回 `streamed_chunks == 0`）：
        //   `suppressed` = 敏感工具 + 无 redactor 被闸口整体抑制 ⇒ 此时回放会把**终态原文**
        //   重新送给 sink（等于闸口制造了泄漏）；
        //   `offered > 0` = 工具确实提供过增量（哪怕全被拒）⇒ 回放终态同样绕过闸口的决定。
        // ⇒ 只有「工具从未提供过增量」才是合法的回放前提。
        const bool may_replay = (gate_counters->offered.load() == 0) &&
                                (!gate_counters->suppressed.load());
        if (streamed_chunks == 0 && may_replay) {
            // V1 回退：切片 tool_result.data.dump() 推送至 sink（**逐块过闸**）
            std::string text = tool_result.data.dump();
            RedactionContext rc{rendered_tool_name, true, SensitivityBasis::kUndeclared};
            // Phase 2.3：按 UTF-8 码点边界切片（固定字节数会切断 CJK/emoji ⇒ 乱码）。
            for (auto& chunk : agenticdsl::utf8_chunks(text, kStreamChunkSize)) {
                std::string piece = std::move(chunk);
                if (stream_redactor_ != nullptr) {
                    if (!stream_redactor_->redact(piece, rc)) {
                        gate_counters->rejected.fetch_add(1);
                        continue;  // 拒绝 ⇒ 该块不出现
                    }
                }
                gate_counters->emitted.fetch_add(1);
                stream_sink_->push(std::move(piece));
            }
            // ADR D5 的 R5：V1 回放结束后交还 redactor carry（计入本调用的闸口计数）
            flush_redactor_carry(stream_redactor_, rc,
                                 [this](std::string c) { stream_sink_->push(std::move(c)); },
                                 gate_counters.get());
        }
        stream_sink_->close(std::nullopt);
        return new_context;
    }

    // 渲染参数
    std::unordered_map<std::string, std::string> rendered_args;
    for (const auto& [key, tmpl] : node->arguments) {
        rendered_args[key] = InjaTemplateRenderer::render(tmpl, ctx);
    }

    std::string rendered_tool_name = InjaTemplateRenderer::render(node->tool_name, ctx);
    // ADR-0097 V1 T11：工具面声明校验优先于注册存在性。
    if (subengine_ctx_ && subengine_ctx_->tool_face != ToolFaceMode::isolated) {
        deny_tool_call(rendered_tool_name, node->path, DenialReason::tool_face_not_enabled,
                       "Tool '" + rendered_tool_name +
                           "' rejected: tool face is not enabled in this release");
    }
    // 1.4a hidden 闸口（DSL act 路径）：与 harness 路径同语义 —— kHidden 工具对模型面不可用，
    // 报「未注册」而非「被隐藏」（避免模型借错误信息枚举 hidden 工具）。
    bool model_hidden = false;
    for (const auto& [n, meta] : tool_registry_.list_metadata()) {
        if (n == rendered_tool_name && meta.exposure == ToolExposure::kHidden) {
            model_hidden = true;
            break;
        }
    }
    if (model_hidden || !tool_registry_.has_tool(rendered_tool_name)) {
        // ADR-0097 D3：未注册 / hidden ⇒ 审计记录（not_registered）+ typed 异常
        deny_tool_call(rendered_tool_name, node->path, DenialReason::not_registered,
                       "Tool '" + rendered_tool_name + "' not registered for node: " + node->path);
    }

auto [tool_result, new_context] = dispatch_to_tool(rendered_tool_name, node->path, rendered_args);
    new_context = ctx;
    if (!tool_result.ok && !handle_tool_errors(node, tool_result)) {
        return new_context;  // Skip: 不处理 output_keys, 不 bus emit
    }
    process_output_keys(new_context, node->output_keys, tool_result.data);

    if (bus_) {
        // tool.completed 携带 ToolResult 整包（含 latency_ms/trace_id/error_code 等 optional 字段）
        // ADR-0068 §决策 7: operation-result event 通过 EventBuilder 接管 7 字段全透传
        // (promote-event-builder-fulltoolresult-support 2026-08-03 V2 扩展)
        bus_->emit(EventBuilder("tool.completed", tool_result).build());
    }

    return new_context;
}

Context NodeExecutor::execute_resource(const ResourceNode* node, const Context& ctx) {
    /*
    // 创建 Resource 对象并注册
    Resource resource;
    resource.path = node->path;
    resource.resource_type = node->resource_type;
    resource.uri = node->uri;
    resource.scope = node->scope;
    resource.metadata = node->metadata; // Use node's metadata

    ResourceManager::instance().register_resource(resource);
        */

    // Resource 节点通常不修改上下文，直接返回
    return ctx;
}

Context NodeExecutor::execute_assert(const AssertNode* node, const Context& ctx) {
    // Render the condition expression using the current context
    std::string rendered_condition_str;
    try {
        rendered_condition_str = InjaTemplateRenderer::render(node->condition, ctx);
    } catch (const inja::InjaError& e) {
        throw std::runtime_error("Assert condition template rendering failed for node '" + node->path + "': " + std::string(e.message));
    }

    // Convert rendered result to boolean
    // Inja renders to string, so we check string value
    bool condition_result = false;
    if (rendered_condition_str == "true") {
        condition_result = true;
    } else if (rendered_condition_str == "false") {
        condition_result = false;
    } else {
        // If the rendered result is not explicitly "true" or "false",
        // try to interpret it as a number (0 is false, non-zero is true)
        try {
            double num_val = std::stod(rendered_condition_str);
            condition_result = (num_val != 0.0);
    } catch (...) {
            // If it's not a number either, treat as false or throw error
            // Let's throw an error for non-boolean results
            throw std::runtime_error("Assert condition did not evaluate to a boolean value ('true'/'false' or number): " + rendered_condition_str);
        }
    }

    if (!condition_result) {
        // Condition failed
        if (node->on_failure.has_value()) {
            // This requires the scheduler to handle jumps.
            // For now, throw an error indicating the jump path.
            // The scheduler will catch this and handle the jump.
            throw std::runtime_error("Assert failed. Jumping to: " + node->on_failure.value());
        } else {
            // No jump path, just fail the execution
            throw std::runtime_error("Assert failed at node: " + node->path);
        }
    }
    // Condition passed, context remains unchanged
    return ctx;
}

Context NodeExecutor::execute_generate_subgraph(const GenerateSubgraphNode* node, const Context& ctx) {
    Context new_context = ctx;
    // ADR-0096 D4（run-ledger-subengine-wiring）：attempt 0 的 llm_call 预约由
    // ExecutionSession::execute_node 完成（挂账本即已 open）；任一早退/异常路径若仍 open
    // ⇒ 在 catch 里 release（已 submit 后必须 disarm，不得误 release）。
    bool ledger_admission_open = run_ledger_ != nullptr;
    try {
        if (!ctx.contains("__rendered_prompt__")) {
            throw std::runtime_error("Missing __rendered_prompt__ in context for GenerateSubgraphNode");
        }
        const std::string rendered_prompt = ctx.at("__rendered_prompt__").get<std::string>();

        // Phase 3（on_invalid）：仅「解析/格式错误」允许把错误回喂模型重试 1 次（默认 fail = 不重试）。
        // 签名违规（on_signature_violation）、注册失败（重复路径）、provider 错误不重试。
        const bool allow_retry = (node->on_invalid == "retry");
        const int max_attempts = allow_retry ? 2 : 1;
        std::string retry_feedback;
        std::vector<std::string> dynamic_paths; // Collect paths of generated graphs

        for (int attempt = 0;; ++attempt) {
            if (attempt > 0) {
                // 每次重试都是一次新的 LLM 调用 ⇒ 必须计入 max_llm_calls
                if (llm_call_consumer_ && !llm_call_consumer_()) {
                    throw std::runtime_error(
                        "Budget exceeded: LLM call limit reached (generate_subgraph retry)");
                }
                // 重试准入成功（挂账本时 consumer 走 ledger->admit）⇒ 新开一笔未结算预约
                if (run_ledger_ && llm_call_consumer_) ledger_admission_open = true;
            }
            const std::string prompt =
                retry_feedback.empty()
                    ? rendered_prompt
                    : rendered_prompt + "\n\nYour previous reply was invalid: " + retry_feedback +
                          "\nReturn only corrected AgenticDSL `/dynamic/...` block(s).";

            // 2. Call LLM（C₁.2: 使用 ILLMProvider 接口，std::expected<T,E> 风格）
            std::string generated_dsl;
            if (llm_provider_) {
                GenerationRequest req;
                req.prompt = prompt;
                // ⚠️ NOT redundant: LLMParams = LLMConfig 别名, 默认 model = "gpt-4o-mini"
                // (非空). 若不清空, CloudLLMAdapter::build_request_body L164
                // (req.params.model.empty() ? config_.model : req.params.model)
                // 会拿默认 "gpt-4o-mini" 遮蔽 adapter 构造时 factory 设置的真实 model
                // (如 deepseek-v4-flash) → deepseek server 拒绝
                // ("you passed gpt-4o-mini"). 站点无 model 概念, 清空让 adapter fallback.
                // 实测: real-llm-core-coverage Phase A A.2 测试中加此行后 PASS.
                // 详见 openspec/changes/fix-generation-request-model-default/.
                req.params.model.clear();
                // ADR-0096 D4（run-ledger-subengine-wiring）：每次真实 provider 响应入账
                //（attempt 0 的 admit 在 ExecutionSession::execute_node；重试由 llm_call_consumer_
                //  → ledger->admit 覆盖）。issue_call_id + submit（幂等）；失败响应释放预约。
                auto result = llm_provider_->generate(req, {});
                if (!result.has_value()) {
                    // 未取得响应 ⇒ 视为 admit→submit 间早退：由下方 catch 统一 release
                    throw std::runtime_error("LLM provider error: " + result.error().message);
                }
                if (run_ledger_) {
                    const std::string call_id = run_ledger_->issue_call_id();
                    run_ledger_->submit(call_id, ledger_usage_from_generation(result.value()));
                    ledger_admission_open = false;
                }
                generated_dsl = std::move(result.value().text);
            } else {
                throw std::runtime_error("LLM provider not available for generate_subgraph");
            }

            // 3. Parse LLM output for `### AgenticDSL '/dynamic/...'` blocks
            // Stage 4 Task 20: 通过 IParser 抽象调用；IParser::parse 返回单 ParsedGraph，包装为 vector 以兼容下游 for-range
            // 注意：ParsedGraph 禁止拷贝（仅可移动），故不能使用 initializer_list 构造；改用 push_back 走移动路径
            std::vector<ParsedGraph> new_graphs;
            try {
                auto* md_parser = dynamic_cast<MarkdownParser*>(parser_.get());
                if (md_parser) {
                    new_graphs = md_parser->parse_from_string(generated_dsl);
                } else {
                    new_graphs.push_back(parser_->parse(generated_dsl));
                }
            } catch (const std::exception& e) {
                // 解析异常属于「解析错误」⇒ 可重试（此时尚未注册任何动态图）
                if (attempt + 1 < max_attempts) {
                    retry_feedback = std::string(e.what());
                    continue;
                }
                throw;
            }

            dynamic_paths.clear();
            for (auto& graph : new_graphs) {
                if (graph.path.rfind("/dynamic/", 0) == 0) { // Ensure it's dynamic
                    // 4. Validate signature if present (T4 signature-validation-real-impl)
                    if (graph.signature.has_value()) {
                        using agenticdsl::executor::SignatureMode;
                        using agenticdsl::executor::SignatureValidator;
                        SignatureMode mode = SignatureMode::Strict;
                        if (node->signature_validation == "warn") mode = SignatureMode::Warn;
                        else if (node->signature_validation == "ignore") mode = SignatureMode::Ignore;

                        SignatureValidator validator(mode);
                        try {
                            validator.parse_signature_ast(graph.signature.value());
                        } catch (const std::exception& e) {
                            // 2026-12-18：on_signature_violation 现在真的跳转（此前抛 "not yet supported"）。
                            // 跳转由 TopoScheduler::process_jump 消费消息里的 "Jumping to:" 标记（与 assert
                            // 跳转同一契约，topo_scheduler.cpp:1063-1067）⇒ 这里只负责把目标写进消息；
                            // 队列清空 / 被放弃分支短路 / 失败节点出边释放统一由 process_jump 处理。
                            if (node->on_signature_violation.has_value()) {
                                throw std::runtime_error("Signature violation: " + std::string(e.what())
                                    + " Jumping to: " + node->on_signature_violation.value());
                            }
                            throw std::runtime_error("GenerateSubGraphNode execution failed: " + std::string(e.what()));
                        }
                    }
                    dynamic_paths.push_back(graph.path);
                    if (append_graphs_callback_) {
                        // 保存 path：graph 会被 move 进 to_register，move 后 path 已空（日志会打空串）
                        const std::string reg_path = graph.path;
                        try {
                            std::vector<agenticdsl::ParsedGraph> to_register;
                            to_register.push_back(std::move(graph));
                            append_graphs_callback_(std::move(to_register));
                        } catch (const std::exception& cb_err) {
                            // D5（dsl-generator-loop-hardening）：注册失败（如重复路径）必须让节点失败，
                            // 不能只 LOG 后继续 —— 否则用户看到的是下游误导性的 "Unmet dependencies"。
                            LOG_ERROR("GenerateSubGraphNode: append_graphs_callback_ threw for graph '"
                                      << reg_path << "': " << cb_err.what());
                            throw;
                        }
                    } else {
                        LOG_WARN("GenerateSubGraphNode: append_graphs_callback_ not set, graph '"
                                 << graph.path << "' dropped (call ExecutionSession::set_append_graphs_callback first)");
                    }
                }
            }

            // A2（dsl-generator-loop-hardening）：区分「模型主动停止」与「格式错误」。
            // parser 对缺 `graph_type: subgraph` 的块是**静默跳过**的（markdown_parser.cpp 的
            // `if (json_doc["graph_type"] == "subgraph")` 守卫），结果就是「跑完了但什么也没注册」。
            // 判据：响应里出现了 `### AgenticDSL` 块却产不出任何 `/dynamic/**` 图 ⇒ 格式错误，回错给模型；
            // 响应里完全没有 DSL 块 ⇒ 视为模型主动停止（no-op，沿用旧行为）。
            if (dynamic_paths.empty() && generated_dsl.find("### AgenticDSL") != std::string::npos) {
                const std::string format_error =
                    "Generated DSL contains AgenticDSL block(s) but no `/dynamic/...` subgraph was "
                    "registered (each block must declare `graph_type: subgraph` and a `/dynamic/<id>` "
                    "path; blocks without graph_type are silently skipped by the parser)";
                if (attempt + 1 < max_attempts) {
                    retry_feedback = format_error;
                    continue;
                }
                throw std::runtime_error(format_error);
            }
            break;
        }

        // 6. Store generated graph path(s) in context
        if (!node->output_keys.empty()) {
            if (dynamic_paths.size() == 1) {
                new_context[node->output_keys[0]] = dynamic_paths[0];
            } else {
                new_context[node->output_keys[0]] = dynamic_paths; // Store as array if multiple
            }
        }

        // 7. Snapshot trigger happens in ExecutionSession::execute_node, not here.

    } catch (const std::exception & e) {
        if (run_ledger_ && ledger_admission_open) {
            run_ledger_->release("llm_call", subengine_budget_);
            ledger_admission_open = false;
        }
        throw std::runtime_error("GenerateSubgraphNode execution failed: " + std::string(e.what()));
    }
    return new_context;
}

// Sprint 17 C.2: execute_tool_call helper methods

std::pair<ToolResult, Context> NodeExecutor::dispatch_to_tool(
    const std::string& tool_name, const std::string& node_path,
    const std::unordered_map<std::string, std::string>& args,
    std::stop_token token,
    std::function<void(std::string)> stream_chunk,
    std::shared_ptr<StreamGateCounters> counters) {
  // ADR-0097 D1：工具面判定（非 `isolated` ⇒ **确定性拒绝**，不静默回落）。
  // 本轮只有 `isolated` 可用；`restricted` / `inherit` 声明即拒（ADR-0097 D4：本轮不开放转发）。
  if (subengine_ctx_ && subengine_ctx_->tool_face != ToolFaceMode::isolated) {
    deny_tool_call(tool_name, node_path, DenialReason::tool_face_not_enabled,
                   "Tool '" + tool_name + "' rejected: tool face is not enabled in this release");
  }
  // ADR-0092 D1.2 / B2：元数据 MUST 来自注册表，**不得**在调用点现造。
  // 现造会丢掉 `approval` / `exposure` / `domain` ⇒ 策略看到的是一个「无审批声明」的工具。
  ToolMetadata meta;
  bool found_meta = false;
  for (const auto& [n, m] : tool_registry_.list_metadata()) {
    if (n == tool_name) {
      meta = m;
      found_meta = true;
      break;
    }
  }
  if (!found_meta) {
    // 查不到 ⇒ 拒绝（D1.2 字面口径，不设旁路）。
    // ADR-0097 D3/V1 T6：已注册但元数据缺失 ⇒ missing_metadata（PermissionDenied）；
    // 宿主路径保持既有语义（裸 std::runtime_error）。
    if (subengine_ctx_) {
      deny_tool_call(tool_name, node_path, DenialReason::missing_metadata,
                     "Tool '" + tool_name +
                         "' has no registry metadata (refusing to execute) at node: " +
                         node_path);
    }
    throw std::runtime_error("Tool '" + tool_name +
                             "' has no registry metadata (refusing to execute) at node: " +
                             node_path);
  }

  // ADR-0097 D1（工具面 isolated 白名单）：已注册但不在允许集合内 ⇒ denied_by_tool_face。
  if (subengine_ctx_ && !subengine_ctx_->allowed_tools.empty() &&
      subengine_ctx_->allowed_tools.find(tool_name) == subengine_ctx_->allowed_tools.end()) {
    deny_tool_call(tool_name, node_path, DenialReason::denied_by_tool_face,
                   "Tool '" + tool_name +
                       "' is registered but not allowed by tool face at node: " + node_path);
  }

  // ADR-0097 V1 T24：审批等待前已收到取消 ⇒ Cancelled（不是 PermissionDenied）。
  if (subengine_ctx_ && token.stop_requested()) {
    deny_tool_call(tool_name, node_path, DenialReason::cancelled,
                   "Tool '" + tool_name + "' cancelled before approval at node: " + node_path);
  }

  // 危险命令守卫（2026-12-18）：执行回路是**所有**工具调用的汇聚点 ⇒ 判据放在这里。
  // 为什么不能只靠 ToolCoordinator：DSLEngine 默认 `tool_coordinator_ == nullptr`
  //   ⇒ 走下面的 approval_handler_ 分支直接进 registry，**不经过** BusinessRules
  //   ⇒ 守卫在生产路径上根本不存在（实测 `rm -rf` 被原样执行）。
  // 键名清单见 `DangerousPatterns::kCommandArgKeys`（"command" / "cmd"）——
  //   不得在调用点另写键名判断（历史上只认 "cmd"，真实 shell/exec 的 "command" 被漏掉）。
  if (meta.category == ToolCategory::Execute) {
    nlohmann::json args_json = nlohmann::json::object();
    for (const auto& [k, v] : args) args_json[k] = v;
    if (auto dangerous_cmd = policy::DangerousPatterns::find_dangerous_command(args_json)) {
      nlohmann::json m;
      m["validation_stage"] = "business_rules";
      m["reason"] = "dangerous_pattern_detected";
      m["matched_pattern"] = policy::DangerousPatterns::first_match(*dangerous_cmd);
      return {ToolResult::error(ErrorCode::InvalidParams,
                                "dangerous pattern detected for tool: " + tool_name,
                                std::move(m)),
              Context{}};
    }
  }

  // ADR-0097 V3 T17–T19：同一 `tool_call_id`（调用点）重复进入审批只问一次、只审计一次。
  // E3.5 AC-2（2026-12-25）：并发同 key 的原子占位 —— 首个线程置 `in_flight`（锁外调审批），
  // 其余线程等 cv 读同一结论（有界等待；等不到 ⇒ fail-closed，不得重复询问）。
  // ⚠️ 位置在危险命令守卫之后：守卫的早退不得留下悬空的 `in_flight`。
  bool skip_approval = false;
  if (subengine_ctx_) {
    std::unique_lock<std::mutex> lock(subengine_memo_mu_);
    auto& memo = subengine_memo_[node_path];
    if (!memo.decided && memo.in_flight) {
      subengine_memo_cv_.wait_for(lock, std::chrono::seconds(5),
                                  [&memo] { return memo.decided; });
      if (!memo.decided) {
        throw ToolCallDeniedError(
            "Tool '" + tool_name + "' approval decision timeout at node: " + node_path,
            DenialReason::no_transport);
      }
    }
    if (memo.decided) {
      if (memo.denied) {
        throw ToolCallDeniedError(
            "Tool '" + tool_name + "' denied (cached decision: " +
                denial_reason_to_string(memo.reason) + ") at node: " + node_path,
            memo.reason);
      }
      skip_approval = true;
    } else {
      memo.in_flight = true;  // 本线程负责询问审批（锁外调用）
    }
  }

  ToolCallContext tool_ctx;
  tool_ctx.call_count_this_session = tool_call_count_++;
  tool_ctx.target_path = node_path;
  // ADR-0096 D4（run-ledger-subengine-wiring）：挂账本时把 ledger 透传给工具调用
  // （ToolCallContext.run_ledger 消费点；未挂账本 ⇒ nullptr ⇒ 旧语义逐字不变）。
  tool_ctx.run_ledger = run_ledger_;
  // 调用方层级 = **L2 workflow 编排层**（ADR-0004 五层模型）：DSL 引擎本身就是 workflow 层。
  // ⚠️ MUST NOT 留空 —— `ToolCoordinator::execute` 的第一步是 `parse_layer(ctx.caller_layer)`
  //    （`layer_profile.cpp:32`），空串抛 `std::invalid_argument` ⇒ 被 catch 成
  //    `ErrorCode::Unknown` **在审批判定之前**返回 ⇒ 工具根本不会被执行。
  // 取值与全仓另外 5 处构造 `ToolCallContext` 的调用点同口径（commands ×3 / rpc_handler /
  // CoordinatorBackend 默认参数，都是 `"workflow"`）。
  // ⚠️ MUST NOT 改成 "thinking"（L3 只许 ReadOnly ⇒ 会挡住合法的 DSL 写文件类 tool_call），
  //    也 MUST NOT 为此去放松 `parse_layer`（那会把「忘填」与「显式填 workflow」混为一谈，
  //    并丢掉 fail-closed）。见 openspec/changes/2026-12-08-fix-node-executor-caller-layer/。
  tool_ctx.caller_layer = "workflow";

  // 2026-12-09：把调用方的增量回调带进 context（coordinator 会包裹它来发 update 事件）
  tool_ctx.stream_chunk = std::move(stream_chunk);
  // 2026-12-10（stream-redaction-gate）：把闸口与 per-call 计数带进 context。
  // 计数必须在这里建（调用方建 / 闸口写 / 调用方读）—— 否则回放决策看不到 offered/suppressed。
  tool_ctx.stream_redactor = stream_redactor_;
  // 计数由**调用方**建（回放决策在帧外读它）；未传则自建（旧调用点行为不变）
  tool_ctx.stream_counters = counters ? std::move(counters) : std::make_shared<StreamGateCounters>();

  // ADR-0099 D2/D3/D5/D6/D7：父审批传播载荷（per-invocation 复制，沿嵌套链传递）。
  // - 子引擎：来自契约注入时记录的 `SubEngineRuntimeContext`（两轴仅显式注入时填充）
  //   与 `origin` 的 depth/chain 结构元数据（不受门控）；
  // - 宿主：来自引擎 provenance 决定的 `parent_approval_`（两轴都未显式注入 ⇒ 全空）。
  if (subengine_ctx_) {
    tool_ctx.parent_approval.policy_explicit = subengine_ctx_->policy_explicit;
    tool_ctx.parent_approval.transport_explicit = subengine_ctx_->transport_explicit;
    if (subengine_ctx_->policy_explicit) {
      tool_ctx.parent_approval.policy = subengine_ctx_->propagation_policy;
    }
    if (subengine_ctx_->transport_explicit) {
      tool_ctx.parent_approval.transport = subengine_ctx_->propagation_transport;
      tool_ctx.parent_approval.deadline = subengine_ctx_->approval_deadline;
    }
    tool_ctx.parent_approval.depth = subengine_ctx_->origin.depth;
    tool_ctx.parent_approval.chain = subengine_ctx_->origin.chain;
  } else {
    tool_ctx.parent_approval = parent_approval_;
  }

  ToolResult tool_result;
  const auto t0 = std::chrono::steady_clock::now();

  // Pi #38：链 ID 传播 —— 若当前线程已在某条工具调用链内（harness / 上层工具 / 子引擎），
  // 本节点的调用继承同一 chain id。顶层 DSL 执行没有链 ⇒ 保持空（不凭空造链）。
  const std::string parent_chain = agenticdsl::tool_chain::current_id();
  agenticdsl::tool_chain::Scope chain_scope(parent_chain);

  if (tool_coordinator_) {
    if (approval_handler_) {
      LOG_WARN("both tool_coordinator_ and approval_handler_ are set, preferring tool_coordinator_");
    }
    tool_result = tool_coordinator_->execute(meta, tool_ctx, args, token);
  } else if (approval_handler_) {
    ToolPreview preview;
    preview.command_line = tool_name;
    nlohmann::json preview_args = nlohmann::json::object();
    for (const auto& [k, v] : args) {
      preview.command_line += " " + k + "=" + v;
      preview_args[k] = v;
    }
    preview.arguments_json = preview_args.dump();
    preview.risk_summary = "Tool: " + tool_name + " at " + node_path;

    // ADR-0098 D2：审批结论以**结构化 outcome** 为准；执行器只消费 outcome，MUST NOT 重算 policy
    //（避免出现 ADR-0092 D6 禁止的第三处判据）。
    const ApprovalOutcome approval_outcome = skip_approval
        ? ApprovalOutcome::approved
        : approval_handler_->process_request(meta, tool_ctx, preview);
    if (approval_outcome != ApprovalOutcome::approved) {
      // ADR-0097 D3 / ADR-0098 D2：拒绝原因归类 ——
      // **子引擎既有三格判定序逐字不变**（deny_without_parent_policy ⇒ no_transport；
      // !has_transport ⇒ no_transport；!has_policy ⇒ no_policy）；三格都不命中时
      // 才用 outcome 单点映射（denied_by_policy / no_transport / denied_by_approval）。
      // 宿主直接路径完全按 outcome 映射。
      DenialReason reason = DenialReason::denied_by_approval;
      if (subengine_ctx_) {
        if (subengine_ctx_->approval_mode == SubEngineApprovalMode::deny_without_parent_policy) {
          reason = DenialReason::no_transport;
        } else if (!subengine_ctx_->has_transport) {
          reason = DenialReason::no_transport;
        } else if (!subengine_ctx_->has_policy) {
          reason = DenialReason::no_policy;
        } else {
          reason = reason_from_approval_outcome(approval_outcome);
        }
      } else {
        reason = reason_from_approval_outcome(approval_outcome);
      }
      deny_tool_call(tool_name, node_path, reason,
                     "Tool '" + tool_name + "' denied by execution policy at node: " + node_path);
    }
    if (subengine_ctx_) {
      {
        std::lock_guard<std::mutex> lock(subengine_memo_mu_);
        auto& memo = subengine_memo_[node_path];
        memo.decided = true;
        memo.denied = false;
        memo.in_flight = false;   // E3.5 AC-2：唤醒等待同一调用点的线程
      }
      subengine_memo_cv_.notify_all();
      // ADR-0097 D3：审计写失败 ⇒ 危险操作**执行前** fail-closed（不得「无审计也执行」）。
      // 执行前写 `executed` 记录 ⇒ sink 失败时不调用工具。
      if (!audit_tool_call(tool_name, "executed", node_path)) {
        LOG_WARN("ADR-0097: audit sink write failed before execution of tool '" << tool_name
                 << "' ⇒ fail-closed (拒绝执行)");
        throw ToolCallDeniedError(
            "Tool '" + tool_name + "' rejected: audit record could not be written (fail-closed)",
            DenialReason::audit_write_failed);
      }
    }

    nlohmann::json raw_result = tool_registry_.call_tool_with_context(tool_name, args, tool_ctx);
    tool_result = (raw_result.is_object() && raw_result.contains("ok") && raw_result["ok"].is_boolean())
        ? ToolResult::from_json(raw_result) : ToolResult::success(raw_result);
  } else {
    // ADR-0092 D6 / B7：无 coordinator 且无 approval_handler ⇒ 按 D6 的**默认策略**判定。
    // ⚠️ 必须走 `IExecutionPolicy`（`FailClosedReadonlyPolicy`），MUST NOT 在此另写 if/else 判据
    //    （D6 的硬约束：避免出现第三处审批判据）。
    // 该 handler 的 callback 恒拒绝 ⇒ 「需审批」的工具在这里一律 fail-closed。
    static const auto kFallbackPolicy = std::make_shared<FailClosedReadonlyPolicy>();
    ApprovalHandler fallback_handler(kFallbackPolicy, /*callback=*/ApprovalCallback{},
                                    /*default_timeout_ms=*/0);

    ToolPreview preview;
    preview.command_line = tool_name;
    preview.risk_summary = "Tool: " + tool_name + " at " + node_path;
    // ADR-0098 D2：fallback 路径（无 coordinator 且无 approval_handler）按 outcome 判定；
    // 该 handler 的 callback 恒空 ⇒ 需审批 ⇒ `no_transport`（fail-closed）。
    if (fallback_handler.process_request(meta, tool_ctx, preview) != ApprovalOutcome::approved) {
      // ADR-0097 D3：无审批通道 ⇒ no_transport（fail-closed）
      deny_tool_call(tool_name, node_path, DenialReason::no_transport,
                     "Tool '" + tool_name +
                     "' denied by ADR-0092 D6 (no approval channel) at node: " +
                     node_path);
    }

    nlohmann::json raw_result = tool_registry_.call_tool_with_context(tool_name, args, tool_ctx);
    tool_result = (raw_result.is_object() && raw_result.contains("ok") && raw_result["ok"].is_boolean())
        ? ToolResult::from_json(raw_result) : ToolResult::success(raw_result);
  }

  const auto t1 = std::chrono::steady_clock::now();
  tool_result.latency_ms = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());

  auto trace_it = args.find("trace_id");
  if (trace_it != args.end()) {
    tool_result.trace_id = trace_it->second;
  }

  // Pi #38：链 ID 落到结果（仅当确实处于某条链内）。
  if (!parent_chain.empty() && !tool_result.chain_id.has_value()) {
    tool_result.chain_id = parent_chain;
  }

  // Pi #37：用量向父链累加 —— 模型/子调用把 token 用量写进当前作用域（tool_chain::add_usage），
  // 这里把它读回结果（父级的 ToolResult.usage 因此包含嵌套调用）。
  //
  // ADR-0096 D4：这是**工具链**聚合（tool 自报的 tokens_in/out），**不是** provider 响应
  // 的用量 ⇒ 它**不进** run 级单账本（账本只收 provider 响应），也**不得**与账本读数相加
  // 当作 run 总用量（design §D4「投影只读、禁止互相相加」）。
  const auto chain_usage = chain_scope.accumulated();
  if (!chain_usage.empty()) {
    if (tool_result.usage) {
      tool_result.usage->tokens_in += chain_usage.tokens_in;
      tool_result.usage->tokens_out += chain_usage.tokens_out;
    } else {
      tool_result.usage = ToolUsage{chain_usage.tokens_in, chain_usage.tokens_out};
    }
  }

  return {std::move(tool_result), Context{}};
}

// ============================================================================
// ADR-0097 D3（E3）：子引擎审计 + 拒绝出口
// ============================================================================

// 审计记录（拒绝 / 执行两个出口都写）。
// - **不依赖** ToolCoordinator / bus（子引擎无 coordinator + 无 bus ⇒ 事件一条都不发）；
// - 字段缺失时记 `unavailable`（**不得**伪造）；未注入契约时**不写**（宿主路径行为不变）。
bool NodeExecutor::audit_tool_call(const std::string& tool_name, const char* policy_result,
                                   const std::string& call_site_id) {
  if (!subengine_ctx_ || !subengine_ctx_->audit_sink) {
    return true;  // 未注入契约 ⇒ 无审计面（宿主路径；行为不变）
  }
  // E3.5 AC-2：同一调用点的审计去重原子化（并发安全）——
  // `audit_done` ⇒ 已写；`audit_failed` ⇒ 已有线程写失败 ⇒ 同判 fail-closed（不重写）；
  // `audit_in_flight` ⇒ 等待其结论；否则本线程占位写记录（锁外调用 record）。
  if (!call_site_id.empty()) {
    std::unique_lock<std::mutex> lock(subengine_memo_mu_);
    auto& memo = subengine_memo_[call_site_id];
    if (memo.audit_done) return true;
    if (memo.audit_failed) return false;
    if (memo.audit_in_flight) {
      subengine_memo_cv_.wait_for(
          lock, std::chrono::seconds(5),
          [&memo] { return memo.audit_done || memo.audit_failed; });
      if (memo.audit_done) return true;
      if (memo.audit_failed) return false;
      return false;  // 等不到 ⇒ fail-closed（不重复写记录）
    }
    memo.audit_in_flight = true;
  }
  SubEngineAuditRecord record;
  // ADR-0099 D6：`caller_source` 携带完整传播链（含深度）；未设置链时回退旧两段形态
  //（既有测试 / 手工构造 `apply_subengine_contract` 的路径保持逐字节不变）。
  if (!subengine_ctx_->origin.chain.empty()) {
    record.caller_source = subengine_ctx_->origin.chain;
  } else {
    record.caller_source = subengine_ctx_->origin.parent_tool;
    if (!subengine_ctx_->origin.subengine_kind.empty()) {
      record.caller_source += ":" + subengine_ctx_->origin.subengine_kind;
    }
  }
  record.tool = tool_name;
  record.policy_result = policy_result ? policy_result : "unknown";
  record.trace_id = subengine_ctx_->origin.run_scope_id.empty()
                        ? std::string("unavailable")
                        : subengine_ctx_->origin.run_scope_id;
  record.tool_call_id = call_site_id.empty() ? std::string("unavailable") : call_site_id;
  const bool ok = subengine_ctx_->audit_sink->record(record);
  if (!call_site_id.empty()) {
    {
      std::lock_guard<std::mutex> lock(subengine_memo_mu_);
      auto& memo = subengine_memo_[call_site_id];
      memo.audit_in_flight = false;
      if (ok) {
        memo.audit_done = true;
      } else {
        memo.audit_failed = true;
      }
    }
    subengine_memo_cv_.notify_all();
  }
  return ok;
}

// 拒绝出口：先写审计，再抛 typed 异常（错误码由单点映射决定）。
// ⚠️ 审计写失败 ⇒ 危险操作 **fail-closed**（不得「无审计也执行」）。
// ⚠️ **宿主路径（未注入契约）**（ADR-0098 D2）：拒绝改抛 typed `ToolCallDeniedError`
//    ⇒ `ExecutionSession` 的 `dynamic_cast<const ToolCallDeniedError*>` 能分类
//    ⇒ 引擎层 `ExecutionResult.error_code == PermissionDenied`（ADR-0023 v1.1 canonical 码）。
//    - not_registered 仍抛 ToolNotRegisteredError（execution_session 分类不变）。
//    - 其余一律 typed（**不再抛裸 std::runtime_error** ⇒ error_code 不再是 nullopt；
//      副作用：`is_retryable` 由「可重试」翻为「不可重试」⇒ 依赖可重试的断言须迁移）。
void NodeExecutor::deny_tool_call(const std::string& tool_name, const std::string& node_path,
                                  DenialReason reason, const std::string& message) {
  if (!subengine_ctx_) {
    if (reason == DenialReason::not_registered) {
      throw ToolNotRegisteredError(message);
    }
    throw ToolCallDeniedError(message, reason);  // ADR-0098 D2：宿主路径也 typed
  }
  // E3.5 AC-2：先写审计（去重原子化），再发布结论并唤醒等待同一调用点的线程 ——
  // 保证协调线程读到的 `reason` 已是最终值（含 audit_write_failed）。
  const bool audit_ok = audit_tool_call(tool_name, denial_reason_to_string(reason), node_path);
  if (!audit_ok) {
    LOG_WARN("ADR-0097: audit sink write failed for tool '" << tool_name
             << "' (reason=" << denial_reason_to_string(reason)
             << ") ⇒ fail-closed (拒绝执行)");
    {
      std::lock_guard<std::mutex> lock(subengine_memo_mu_);
      auto& memo = subengine_memo_[node_path];
      memo.decided = true;
      memo.denied = true;
      memo.reason = DenialReason::audit_write_failed;
      memo.in_flight = false;
    }
    subengine_memo_cv_.notify_all();
    throw ToolCallDeniedError(message, DenialReason::audit_write_failed);
  }
  {
    std::lock_guard<std::mutex> lock(subengine_memo_mu_);
    auto& memo = subengine_memo_[node_path];
    memo.decided = true;
    memo.denied = true;
    memo.reason = reason;
    memo.in_flight = false;
  }
  subengine_memo_cv_.notify_all();
  throw ToolCallDeniedError(message, reason);
}

bool NodeExecutor::handle_tool_errors(const ToolCallNode* node, const ToolResult& result) {
  // ADR-0023 v1.1 V1：wire 优先（meta.error_code 权威）→ typed fallback。
  std::string wire;
  if (auto it = result.meta.find("error_code"); it != result.meta.end() && it->is_string()) {
    wire = it->get<std::string>();
  }
  if (wire.empty() && result.error_code.has_value()) {
    wire = ::agenticdsl::detail::error_code_to_string(*result.error_code);
  }
  if (wire.empty()) {
    wire = "Unknown";
  }
  const ErrorCode code = ::agenticdsl::detail::string_to_error_code(wire);
  const std::string err_msg = result.meta.value("error_message", std::string{});

  auto emit_failed = [&]() {
    if (bus_) {
      // execution.failed 携带 ok=false 的 ToolResult (含 error_code/latency_ms/trace_id)
      // ADR-0068 §决策 7: operation-result event 通过 EventBuilder 接管 7 字段全透传
      // (promote-event-builder-fulltoolresult-support 2026-08-03 V2 扩展)
      // ADR-0023 v1.1 V1：先构造再覆写 meta.error_code（防 ToolResult::error 用枚举串覆盖扩展码）
      auto tr = ToolResult::error(code, err_msg,
                      {{"node_path", node->path}, {"tool_name", node->tool_name}});
      tr.meta["error_code"] = wire;
      bus_->emit(EventBuilder("execution.failed", std::move(tr)).build());
    }
  };

  switch (code) {
    case ErrorCode::Retry:
      emit_failed();
      throw std::runtime_error("[RETRY] Tool '" + node->tool_name + "': " + err_msg);
    case ErrorCode::Abort:
      emit_failed();
      throw std::runtime_error("[ABORT] Tool '" + node->tool_name + "': " + err_msg);
    case ErrorCode::Skip:
      return false;  // 无需额外处理
    default:
      emit_failed();
      throw ToolFailureWireError("Tool '" + node->tool_name + "' failed: " + err_msg, wire);
  }
}

void NodeExecutor::process_output_keys(Context& new_context,
                                        const std::vector<std::string>& output_keys,
                                        const nlohmann::json& data) {
  if (output_keys.empty()) return;
  if (output_keys.size() == 1) {
    new_context[output_keys[0]] = data;
  } else if (data.is_object()) {
    for (const auto& key : output_keys) {
      if (data.contains(key)) new_context[key] = data[key];
    }
  } else {
    new_context[output_keys[0]] = data;
  }
}

// C12 Phase 5 Stage 1 Step 2 §3: YIELD/STREAM 节点执行 (NEXT/CONTINUE/STOP 三模式)
// 设计依据: IP-001 §Step 2 + Oracle Q3 决议 + spec.md `yield-execution-mode-support`
// 注意: pending_yield_ 状态由 ExecutionSession::execute_node 调用方维护 (避免 executor→scheduler 链接循环)
Context NodeExecutor::execute_yield(const YieldNode* node, const Context& ctx, BudgetChecker budget_checker,
                                    std::stop_token token) {
    Context new_context = ctx;

    std::string rendered;
    try {
        rendered = InjaTemplateRenderer::render(node->yield_value, ctx);
    } catch (const inja::RenderError& e) {
        throw std::runtime_error("YieldNode yield_value template rendering failed for node '" +
                                 node->path + "': " + std::string(e.what()));
    }

    if (llm_provider_ == nullptr) {
        return ctx;  // 静默跳过 (避免无 LLM provider 时崩溃, 保持向后兼容)
    }

    YieldStreamBridge bridge{token};  // P1: 透传外部 token 至 pull_single/pull_loop (YieldStreamBridge::pull_xxx → stream.next(stop_token_) → mock next() 检测 stop_requested)

    switch (node->mode) {
        case YieldMode::STOP: {
            new_context["__yield_mode__"] = "STOP";
            new_context["__yield_stop_path__"] = node->stop_path;
            break;
        }
        case YieldMode::NEXT:
        case YieldMode::CONTINUE: {
            GenerationRequest req;
            req.prompt = std::move(rendered);
            // ⚠️ NOT redundant: LLMParams = LLMConfig 别名, 默认 model = "gpt-4o-mini"
            // (非空). 若不清空, CloudLLMAdapter L164 会拿默认遮蔽 factory 配置的真实
            // model → server 拒绝. 站点无 model 概念, 清空让 adapter fallback.
            // 详见 openspec/changes/fix-generation-request-model-default/.
            req.params.model.clear();
            // fix-yield-node-token-passthrough ship 后: token 透传至 generate_stream,
            // 外部 cancel 可中断流式 LLM 调用 (Wave 1 #1 commit 5dc4569 标注的 GAP 修复).
            auto stream = llm_provider_->generate_stream(req, token);
            if (!stream) {
                new_context["__yield_error__"] = "null_stream";
                return new_context;
            }

            if (node->mode == YieldMode::NEXT) {
                auto token = bridge.pull_single(*stream);
                new_context["__yield__"] = token.value_or(std::string{});
                new_context["__yield_mode__"] = "NEXT";
                new_context["__yield_node_path__"] = node->path;
            } else {
                try {
                    auto tokens = bridge.pull_loop(*stream, budget_checker, 10000);
                    std::string concatenated;
                    for (const auto& t : tokens) concatenated += t;
                    new_context["__yield__"] = concatenated;
                } catch (const BudgetExceededException& e) {
                    std::string concatenated;
                    for (const auto& t : e.consumed_tokens) concatenated += t;
                    new_context["__yield__"] = concatenated;
                    new_context["__yield_budget_exceeded__"] = true;
                    throw;
                }
                new_context["__yield_mode__"] = "CONTINUE";
            }
            break;
        }
    }

    return new_context;
}

} // namespace agenticdsl
