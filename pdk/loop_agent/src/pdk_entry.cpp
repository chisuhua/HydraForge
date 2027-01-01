// PDK Plugin entry — AgenticDSL v1 API (hydraforge namespace for PluginInfo, agenticdsl for IToolRegistry)
// 关联: openspec/changes/2026-07-17-pdk-chat-demo-buildable/
// C1 (loop-agent-tools): +4 工具 + ProviderLLMTool 提取为文件级 static class

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <chrono>
#include <mutex>
#include <atomic>
#include <algorithm>
#include <cctype>

#include <nlohmann/json.hpp>

#include "common/log/log.h"
#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/iinteraction_bus.h>
#include <agenticdsl/contract/itool_registry.h>
#include <agenticdsl/plugin/plugin_info.h>
#include <agenticdsl/types/layered_context.h>
#include <core/engine.h>
#include "core/types/tool_result.h"  // ADR-0094 D3: ErrorCode / error_code_to_string
#include "core/types/tool_denial.h"          // ADR-0097 D3：错误码单点映射
#include "common/policy/subengine_contract.h"// ADR-0097 D1/D3：子引擎契约（内部头）
#include "agenticdsl/tools/tool_specs.h"
#include "agenticdsl/tools/tool_declarations.h"
#include "agenticdsl/tools/free_text_tool_call.h"  // ADR-0091 §二.4: free_text 解析（与 harness 共用）
#include "common/llm/run_scope_provider.h"   // ADR-0096 D1/D2: run 级 provider 视图
#include "common/policy/execution_policy.h"  // ADR-0096 D2: ToolCallContext（cancel_token / provider resolver）
#include "common/runtime/run_ledger.h"       // ADR-0096 D4: run 级单账本（run-ledger-subengine-wiring）

// §4.0.4 chat-async-io-consumer-loop: use SHARED CancellationRegistry from hydraforge::pdk
// (was: file-static g_loop_registry; now: g_cancellation_registry global, same identity as ChatSession)
// pdk-chat-session-shim-cleanup: cancellation_globals now lives in PDK
#include <agenticdsl/pdk/cancellation_registry.h>
#include <agenticdsl/pdk/cancellation_globals.h>
#include <agenticdsl/pdk/agent_loops/loop_phases.h>  // ADR-0089 v1.3 D5: phase helper 复用

namespace fs = std::filesystem;

namespace {

// ============================================================
// ProviderLLMTool — 桥接父引擎 LLM provider 到子引擎
// 提取自 loop/run lambda 内部类（C1 重构为文件级 static，供 4 工具复用）
// ============================================================
// 2026-12-11（Q1①）：真流式 —— 额外实现**独立的** `ILLMToolStreaming` 接口
// （`ILLMTool` 的 vtable 一个槽位都不动 ⇒ 既有实现零影响）。
// ⚠️ 实现契约（见 `ILLMToolStreaming` 的注释）：
//   ① 请求构造**复用** `build_request`（不复制后漂移）；
//   ② 只在能保证**严格 append-only** 时才走流式；另加一道**累计型**防护
//      （见 `generate_stream_delta`）⇒ 遇到回传累计文本的实现时只发新增后缀。
// ADR-0096 D4（run-ledger-subengine-wiring）：GenerationResult → LedgerUsage
inline ::agenticdsl::LedgerUsage to_ledger_usage_from_generation(
    const ::agenticdsl::GenerationResult& r) {
    using ::agenticdsl::LedgerDim;
    using ::agenticdsl::Precision;
    ::agenticdsl::LedgerUsage out;
    const bool has_tokens = r.prompt_tokens > 0 || r.completion_tokens > 0;
    const Precision token_precision =
        has_tokens ? Precision::exact : Precision::unavailable;
    out.input_tokens =
        LedgerDim{static_cast<std::int64_t>(r.prompt_tokens), token_precision};
    out.output_tokens =
        LedgerDim{static_cast<std::int64_t>(r.completion_tokens), token_precision};
    out.cost_usd = LedgerDim{0, Precision::not_applicable};  // USD 维 → H3
    return out;
}

/// ADR-0096 D4（run-ledger-subengine-wiring）：`admit`→`submit` 之间早退/异常的兜底释放。
/// 约定：`submit` 成功后必须 `disarm()`（已结算不得 release）；未 disarm 析构 ⇒ release 未消费预约。
class LlmCallAdmitGuard {
 public:
    explicit LlmCallAdmitGuard(::agenticdsl::RunLedger* ledger) : ledger_(ledger) {}
    ~LlmCallAdmitGuard() {
        if (armed_ && ledger_) ledger_->release("llm_call");
    }
    LlmCallAdmitGuard(const LlmCallAdmitGuard&) = delete;
    LlmCallAdmitGuard& operator=(const LlmCallAdmitGuard&) = delete;
    void arm() { armed_ = true; }
    void disarm() { armed_ = false; }
 private:
    ::agenticdsl::RunLedger* ledger_;
    bool armed_ = false;
};

class ProviderLLMTool : public ::agenticdsl::ILLMTool,
                        public ::agenticdsl::ILLMToolStreaming {
 public:
    ProviderLLMTool(::agenticdsl::ILLMProvider& p, std::stop_token tok,
                    std::vector<::agenticdsl::ToolSpec> tools = {},
                    std::vector<::agenticdsl::ChatMessage> messages = {},
                    std::shared_ptr<::agenticdsl::RunLedger> run_ledger = {})
        : provider_(p),
          cancellation_token_(std::move(tok)),
          tools_(std::move(tools)),
          messages_(std::move(messages)),
          run_ledger_(std::move(run_ledger)) {}
    /// @brief 真流式：逐块交付 provider 的 **delta**（严格 append-only）
    ::agenticdsl::LlmStreamOutcome generate_stream_delta(
        const std::string& prompt,
        const ::agenticdsl::LLMParams& params,
        const std::function<void(std::string)>& on_chunk) override {
        ::agenticdsl::LlmStreamOutcome out;
        out.mode = ::agenticdsl::LlmDeliveryMode::kLiveDelta;
        auto req = build_request(prompt, params);
        // ADR-0096 D4（run-ledger-subengine-wiring）：流式路径同样入账
        LlmCallAdmitGuard admit_guard(run_ledger_.get());
        std::string ledger_call_id;
        bool admitted = false;
        if (run_ledger_) {
            ledger_call_id = run_ledger_->issue_call_id();
            const auto c = run_ledger_->admit("llm_call");
            if (c.hit) {
                out.ok = false;
                out.error = "RunLedger admit denied: " + c.scope + "/" + c.kind;
                out.mode = ::agenticdsl::LlmDeliveryMode::kOneShot;
                return out;
            }
            admitted = true;
            admit_guard.arm();
        }
        auto stream = provider_.generate_stream(req, cancellation_token_);
        if (!stream) {
            // 流未建立（未取得响应）⇒ admit→submit 间早退：guard 析构 release
            out.ok = false;
            out.error = "Provider does not provide a generation stream";
            out.mode = ::agenticdsl::LlmDeliveryMode::kOneShot;
            return out;
        }
        std::string full;
        while (stream->is_active()) {
            auto piece = stream->next(cancellation_token_);
            if (!piece.has_value()) break;   // 流结束
            if (piece->empty()) continue;
            std::string chunk = *piece;
            // **累计型 provider 防护**：若新块以「已交付全文」为前缀 ⇒ 它回传的是**累计文本**
            // ⇒ 只发新增后缀（否则调用方累加会得到重复全文）。
            // ⚠️ 该判定只在「确定是累计型」时生效（`full` 是新块的**前缀**）⇒
            //    不会误删「合法重复的正文」（重复正文不满足前缀关系）。
            if (!full.empty() && chunk.size() > full.size() &&
                chunk.compare(0, full.size(), full) == 0) {
                chunk = chunk.substr(full.size());
                if (chunk.empty()) continue;
            }
            if (on_chunk) on_chunk(chunk);
            full += chunk;
        }
        auto submit_unavailable = [&]() {
            if (!admitted) return;
            ::agenticdsl::LedgerUsage u;
            u.input_tokens = {0, ::agenticdsl::Precision::unavailable};
            u.output_tokens = {0, ::agenticdsl::Precision::unavailable};
            u.cost_usd = {0, ::agenticdsl::Precision::not_applicable};
            run_ledger_->submit(ledger_call_id, u);
            admit_guard.disarm();  // 已结算（即使 ok=false / cancelled）⇒ 不得再 release
        };
        if (cancellation_token_.stop_requested()) {
            // 取消是**可识别终态**：不能因为 error() 恰好为空就报成功
            // （ADR-0001「Cancelled 区分用户主动取消 vs 错误取消」）。
            submit_unavailable();
            out.ok = false;
            out.cancelled = true;
            out.error = "cancelled by caller";
            return out;
        }
        if (auto err = stream->error(); err.has_value()) {
            submit_unavailable();
            out.ok = false;
            out.error = err->message;
            out.cancelled = (err->code == ::agenticdsl::LLMError::Code::Cancelled);
            return out;
        }
        submit_unavailable();
        out.ok = true;
        out.tokens_generated = 0;   // provider 的 delta 流不逐块给 token 计数（精度 = unavailable）
        return out;
    }

    ::agenticdsl::LLMResult generate(
        const std::string& prompt,
        const ::agenticdsl::LLMParams& params) override {
        ::agenticdsl::LLMResult out;
        auto req = build_request(prompt, params);
        // ADR-0096 D4（run-ledger-subengine-wiring）：准入+结算；admit→submit 之间早退/异常须 release。
        LlmCallAdmitGuard admit_guard(run_ledger_.get());
        std::string ledger_call_id;
        bool admitted = false;
        if (run_ledger_) {
            ledger_call_id = run_ledger_->issue_call_id();
            const auto c = run_ledger_->admit("llm_call");
            if (c.hit) {
                out.success = false;
                out.error = "RunLedger admit denied: " + c.scope + "/" + c.kind;
                return out;
            }
            admitted = true;
            admit_guard.arm();
        }
        auto res = provider_.generate(req, cancellation_token_);
        if (res.has_value()) {
            // ADR-0096 D4：provider 已给响应 ⇒ 无论文本是否为空都先结算（AC-4：空文本 throw 前 token 仍入账）
            if (run_ledger_) {
                run_ledger_->submit(ledger_call_id, to_ledger_usage_from_generation(res.value()));
                admit_guard.disarm();
            }
            out.text = std::move(res.value().text);
            // F1 V2 fix (per openspec/changes/2026-09-30-fix-chatsession-empty-llm-response):
            // Extend empty-text check to whitespace-only (V2 new coverage).
            // Uses this->name() (ILLMTool::name() returns "loop-agent-provider-bridge").
            bool is_empty_text = out.text.empty() ||
                std::all_of(out.text.begin(), out.text.end(),
                    [](unsigned char c){ return std::isspace(c); });
            if (is_empty_text) {
                throw std::runtime_error(
                    "ProviderLLMTool: LLM returned empty/whitespace text. "
                    "Provider=" + this->name() +
                    ", model=" + req.params.model + ". "
                    "Check provider model availability or response format.");
            }
            out.success = true;
            out.tokens_generated = res.value().completion_tokens;
        } else {
            // 失败响应也入账（unavailable 维度）——与 harness :620 先于 !resp.ok 提交同口径
            if (admitted) {
                ::agenticdsl::LedgerUsage u;
                u.input_tokens = {0, ::agenticdsl::Precision::unavailable};
                u.output_tokens = {0, ::agenticdsl::Precision::unavailable};
                u.cost_usd = {0, ::agenticdsl::Precision::not_applicable};
                run_ledger_->submit(ledger_call_id, u);
                admit_guard.disarm();
            }
            out.success = false;
            out.error = res.error().message;
        }
        return out;
    }
    bool is_available() const override { return true; }
    std::string name() const override { return "loop-agent-provider-bridge"; }
 private:
    /// @brief 请求构造（**两条调用路径共用** ⇒ 语义不会漂移）
    /// ADR-0091 §二.1：把声明集与对话消息真正带进 provider 请求。
    ::agenticdsl::GenerationRequest build_request(
        const std::string& prompt, const ::agenticdsl::LLMParams& params) const {
        ::agenticdsl::GenerationRequest req(prompt);
        req.params = params;
        req.tools = tools_;
        req.messages = messages_;
        auto avail = provider_.available_models();
        if (!avail.empty()) {
            req.params.model = avail.front().name;
        }
        return req;
    }

    ::agenticdsl::ILLMProvider& provider_;
    std::stop_token cancellation_token_;
    std::vector<::agenticdsl::ToolSpec> tools_;
    std::vector<::agenticdsl::ChatMessage> messages_;
    std::shared_ptr<::agenticdsl::RunLedger> run_ledger_;
};

// ============================================================
// Helper: C0 契约三字段 (ok, success, error_code) 统一构造
// ============================================================
inline nlohmann::json ok_result(bool ok, const char* ec = nullptr,
                                const std::string& err = "") {
    nlohmann::json j;
    j["ok"] = ok;
    j["success"] = ok;
    j["error_code"] = ec ? nlohmann::json(std::string(ec)) : nlohmann::json(nullptr);
    if (!err.empty()) j["error"] = err;
    return j;
}

inline nlohmann::json error_result(const std::string& ec, const std::string& err) {
    return ok_result(false, ec.c_str(), err);
}

// ADR-0023 v1.1 V1：wire 优先（子引擎信封 meta.error_code → wire_error_code）→ typed fallback（ADR-0097 V2 保留）→ Unknown。
inline std::string child_result_error_code(const ::agenticdsl::ExecutionResult& r) {
    if (r.wire_error_code.has_value() && !r.wire_error_code->empty()) return *r.wire_error_code;
    if (r.error_code.has_value()) {
        return ::agenticdsl::detail::error_code_to_string(*r.error_code);
    }
    return "Unknown";
}

// Forward declaration: parse_react_decision 真实定义在 line 147, helper 在 line 99
// 需要 forward decl 才能在 lambda 内部引用 (C++ 编译顺序约束)
nlohmann::json parse_react_decision(const std::string& response);

// ============================================================
// ADR-0096 v1.1 amendment / E1.5: run scope 绑定（resolver + 取消 token）
//   - 不新增第二套 provider 上下文载体：ToolCallContext 字段不变；
//     child engine 的工具闭包捕获的是**同一个** resolver 函数对象（非裸指针权威）。
//   - scope_hit（= 有 llm_provider_resolver）⇒ 只调 resolver()，不读 TLS；
//     未命中（legacy 直调）⇒ 回落 tls_parent_provider。
// ============================================================
struct LoopScopeBinding {
    ::agenticdsl::LlmProviderResolver resolver{};
    std::stop_token token{};
    bool scope_hit = false;
    // ADR-0097 V4（E3.5 AC-3）：父侧可读的审计 sink（按 invocation 隔离；空 ⇒ 每次调用新建）
    std::shared_ptr<::agenticdsl::IAuditSink> audit_sink{};
    // ADR-0099 D2（2026-12-26）：父审批传播载荷（只读复制，不写回 ctx）
    ::agenticdsl::ParentApprovalPropagation parent_approval{};
    // ADR-0099 D6：审计 `tool_call_id` = node_path；`trace_id` = run_scope_id
    std::string node_path{};
    std::string run_scope_id{};
    // ADR-0096 D4（run-ledger-subengine-wiring）：run 级单账本（非拥有语义但共享控制块 ⇒
    // 生命周期 ≥ 子调用；空 ⇒ 未挂账本，旧语义逐字不变）
    std::shared_ptr<::agenticdsl::RunLedger> run_ledger{};
};

inline LoopScopeBinding binding_from_tool_context(
    const ::agenticdsl::ToolCallContext& ctx) {
    LoopScopeBinding b;
    b.resolver = ctx.llm_provider_resolver;
    b.token = ctx.cancel_token;
    b.scope_hit = static_cast<bool>(ctx.llm_provider_resolver);
    b.audit_sink = ctx.subengine_audit_sink;
    b.parent_approval = ctx.parent_approval;
    b.node_path = ctx.target_path;
    b.run_scope_id = ctx.trace_id;
    b.run_ledger = ctx.run_ledger;
    return b;
}

// Forward declaration: run_process_task 真实定义在 tls_parent_provider 之后
// (ADR-0089 v1.4 GAP-2/3 fix: 供 child engine 注册 loop/process_task 使用)
inline nlohmann::json run_process_task(
    const std::unordered_map<std::string, std::string>& args,
    const LoopScopeBinding& binding);

// Forward declaration: run_execute_plan 真实定义在 tls_parent_provider 之后
// (ADR-0089 v1.4 GAP-5 fix: 供 child engine 注册 loop/execute_plan 使用)
inline nlohmann::json run_execute_plan(
    const std::unordered_map<std::string, std::string>& args,
    const LoopScopeBinding& binding);

// ADR-0099 D5（2026-12-26）：嵌套深度编译期上限（根宿主 = 0；允许创建的子引擎深度 ≤ 4）。
// 深度 4 的引擎再调用 `loop/*` 创建下一层（所求 depth 5）⇒ 创建期拒绝 `max_nesting_depth`。
// 调整 N = 改 ADR-0099 的决策（更新 ADR / 另立 ADR）；不得 runtime 配置 / env 放宽。
constexpr int kMaxLoopSubengineDepth = 4;

// ADR-0097 D1/D3（E3）+ ADR-0099 D1/D2/D4/D5/D6/D7：子引擎契约注入（3 条创建路径共用）。
// - tool_face = isolated（唯一可用）；
// - approval_mode / policy / transport：按 ADR-0099 D1 的两轴真值表映射（默认不变）；
// - audit_sink = 进程内记录器（无 bus 不等于免审计；写失败 ⇒ 调用方 fail-closed）；
// - depth / chain：结构元数据（不受两轴门控；默认链同样受限）。
// 返回 false ⇒ 契约被拒（子引擎不得带病运行）；out_reason 回传拒绝原因（D1/D5）。
static bool apply_loop_subengine_contract(::agenticdsl::DSLEngine& child,
                                          const std::string& parent_tool,
                                          const std::string& subengine_kind,
                                          const LoopScopeBinding& binding,
                                          std::string* out_reason = nullptr) {
    const auto& pp = binding.parent_approval;
    const int new_depth = pp.depth + 1;
    // D6：完整传播链（含深度，如 `loop/run:run#1 -> loop/execute_plan:execute_plan#2`）
    std::string chain = pp.chain;
    if (!chain.empty()) chain += " -> ";
    chain += parent_tool + ":" + subengine_kind + "#" + std::to_string(new_depth);

    // ADR-0097 V4（E3.5 AC-3）：父侧提供 sink ⇒ 用它（父侧可读 records，按 invocation 隔离）；
    // 未提供 ⇒ 本调用新建（生命周期延到调用结束）。
    auto sink = binding.audit_sink
        ? binding.audit_sink
        : std::make_shared<::agenticdsl::InMemoryAuditSink>();
    // ADR-0099 D4/D5：创建期拒绝的审计记录（policy_result = reason）。
    auto audit_creation_reject = [&](const std::string& reason) {
        ::agenticdsl::SubEngineAuditRecord rec;
        rec.caller_source = chain;
        rec.tool = parent_tool;
        rec.policy_result = reason;
        rec.trace_id = binding.run_scope_id.empty()
            ? std::string("unavailable") : binding.run_scope_id;
        rec.tool_call_id = binding.node_path.empty()
            ? std::string("unavailable") : binding.node_path;
        sink->record(rec);  // 写失败 ⇒ 仍 fail-closed（返回 false，不创建子引擎）
    };

    // D5：先深度检查（`max_nesting_depth`），再 validate_subengine_contract（`no_policy` 等）。
    if (new_depth > kMaxLoopSubengineDepth) {
        if (out_reason) *out_reason = "max_nesting_depth";
        audit_creation_reject("max_nesting_depth");
        return false;
    }

    ::agenticdsl::SubEngineContract contract;
    contract.tool_face = ::agenticdsl::ToolFaceMode::isolated;
    contract.audit_sink = sink;
    contract.origin.parent_tool = parent_tool;
    contract.origin.subengine_kind = subengine_kind;
    contract.origin.run_scope_id = binding.run_scope_id;
    contract.origin.depth = new_depth;
    contract.origin.chain = chain;

    // D1 两轴真值表：两轴分轴独立 —— 任一轴缺失 ⇒ 该轴 fail-closed，另一轴不得补齐。
    const bool propagation_requested = pp.policy_explicit || pp.transport_explicit;
    if (!propagation_requested) {
        // 两轴都未显式注入（默认）⇒ 与现状逐字节一致
        contract.approval_mode =
            ::agenticdsl::SubEngineApprovalMode::deny_without_parent_policy;
        contract.policy = nullptr;
        contract.transport = nullptr;
    } else {
        contract.approval_mode =
            ::agenticdsl::SubEngineApprovalMode::inherit_parent_policy;
        // 只显式策略轴（transport 缺）⇒ 策略在、transport 空 ⇒ 需审批执行期 no_transport；
        // 只显式 transport 轴（策略缺）⇒ policy 空 ⇒ validate_subengine_contract ⇒ no_policy。
        contract.policy = pp.policy_explicit ? pp.policy : nullptr;
        contract.transport = pp.transport_explicit ? pp.transport : nullptr;
        // D7：deadline 仅当 transport 轴显式时传播
        if (pp.transport_explicit) contract.approval_deadline = pp.deadline;
    }

    std::string reason;
    if (!child.apply_subengine_contract(contract, &reason)) {
        if (out_reason) *out_reason = reason;
        if (reason == "no_policy" || reason == "max_nesting_depth") {
            audit_creation_reject(reason);
        }
        return false;
    }
    return true;
}

// ADR-0097 D4：子引擎默认 isolated —— 清理 ToolRegistry 构造时注册的 builtin
// （web_search / get_weather / calculate），只保留子引擎**显式**注册的工具。
// ⚠️ 不清理会导致「默认注册工具」在无审计/无父策略场景下仍可被子引擎调用。
static void clear_default_builtin_tools(::agenticdsl::IToolRegistry& reg) {
    for (const char* name : {"web_search", "get_weather", "calculate"}) {
        if (reg.has_tool(name)) {
            reg.unregister_tool_function(name);
        }
    }
}

// ============================================================
// Wave 2 P0: register_react_support_tools_for_child
//   Child DSLEngine created by from_markdown has empty ToolRegistry.
//   react.agent.md references loop/decide_react (decide node) and a
//   dynamic {{decision.action_tool}} (act node, typically 'finish').
//   We must register these to the child's registry so the DAG executes
//   past decide → act → observe → end without halting on missing tools.
// ============================================================
inline void register_react_support_tools_for_child(::agenticdsl::DSLEngine& child,
                                                   const LoopScopeBinding& binding) {
    // 1. loop/decide_react — 复用 file-static parse_react_decision (line 94)
    child.register_tool(
        "loop/decide_react",
        ::agenticdsl::ToolMetadata{
            .name = "loop/decide_react",
            .description = "Parse LLM response into ReAct decision (3-level fallback)",
            .domain = "loop",
            // ADR-0097：子引擎内部编排原语（显式注册的本地工具）⇒ 不得因无父审批而被 fail-closed 拦截。
            .category = ::agenticdsl::ToolCategory::ReadOnly,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{false, true, false, false},
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow}
        },
        [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
            auto it = args.find("response");
            if (it == args.end() || it->second.empty()) {
                return error_result("InvalidParams", "Missing 'response' argument");
            }
            return parse_react_decision(it->second);
        });

    // 2. finish — ReAct 终止动作, 返回 "Task complete" 让 react loop 走完 end 节点
    child.register_tool(
        "finish",
        ::agenticdsl::ToolMetadata{
            .name = "finish",
            .description = "Mark task complete (ReAct terminal action)",
            .domain = "loop",
            .category = ::agenticdsl::ToolCategory::ReadOnly,  // 非 dangerous (registry.cpp:103)
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{false, false, false, false},
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow}
        },
        [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
            std::string answer;
            if (auto it = args.find("answer"); it != args.end() && !it->second.empty()) {
                answer = it->second;
            } else if (auto it = args.find("input"); it != args.end() && !it->second.empty()) {
                answer = it->second;
            } else {
                answer = "Task complete";
            }
            nlohmann::json r;
            r["ok"] = true;
            r["success"] = true;
            r["error_code"] = nullptr;
            r["answer"] = answer;
            return r;
        });

    // 3. loop/process_task — fork_join.agent.md 的 task_a/b/c 节点依赖
    //    (ADR-0089 v1.4 GAP-2/3 fix: child engine 必须注册此工具,
    //    否则 DSL fork_join 路径执行必失败 "Tool not registered")
    //    ADR-0096 v1.1 amendment / E1.5：闭包捕获父 run 的同一 scope binding
    //    （resolver + cancel token）⇒ fork 分支内具 provider 权威与取消域。
    child.get_tool_registry().register_tool_function_contextual(
        "loop/process_task",
        ::agenticdsl::ToolMetadata{
            .name = "loop/process_task",
            .description = "Execute a single task via one bridged LLM call (child engine)",
            .domain = "loop",
            // ADR-0097：子引擎内部编排原语（显式注册的本地工具）⇒ 不得因无父审批而被 fail-closed 拦截。
            .category = ::agenticdsl::ToolCategory::ReadOnly,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{false, true, false, false},
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow},
            // 输出敏感性（2026-12-10 守卫判据 ①）：本工具经 contextual 注册但不产流（不安装 stream_chunk）⇒ false。
            .sensitive_output = false
        },
        [binding](const std::unordered_map<std::string, std::string>& args,
                  const ::agenticdsl::ToolCallContext&) -> nlohmann::json {
            return run_process_task(args, binding);
        });

    // 4. loop/execute_plan — plan_execute.agent.md 的 execute 节点依赖
    //    (ADR-0089 v1.4 GAP-5 fix: child engine 必须注册此工具,
    //    否则 DSL plan_execute 路径执行必失败 "Tool not registered")
    child.get_tool_registry().register_tool_function_contextual(
        "loop/execute_plan",
        ::agenticdsl::ToolMetadata{
            .name = "loop/execute_plan",
            .description = "Execute an AgenticDSL plan as a child engine synchronously (child engine)",
            .domain = "loop",
            // ADR-0097：子引擎内部编排原语（显式注册的本地工具）⇒ 不得因无父审批而被 fail-closed 拦截。
            .category = ::agenticdsl::ToolCategory::ReadOnly,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{false, true, false, false},
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow},
            // 输出敏感性（2026-12-10 守卫判据 ①）：本工具经 contextual 注册但不产流（不安装 stream_chunk）⇒ false。
            .sensitive_output = false
        },
        [binding](const std::unordered_map<std::string, std::string>& args,
                  const ::agenticdsl::ToolCallContext& call_ctx) -> nlohmann::json {
            // ADR-0099 D5/D6：子引擎内再调 loop/execute_plan 时，depth/chain 等传播载荷
            // 取自**调用期** ctx（创建期捕获的 binding.parent_approval 是上一层快照 ⇒
            // 沿用它会让多层同名 loop/* 的深度不增、传播链撞键）。
            LoopScopeBinding b = binding;
            if (!call_ctx.parent_approval.chain.empty() ||
                call_ctx.parent_approval.depth > 0) {
                b.parent_approval = call_ctx.parent_approval;
            }
            return run_execute_plan(args, b);
        });
}

// ============================================================
// Helper: 三级 fallback ReAct 决策解析器 (design D1)
// ============================================================
nlohmann::json parse_react_decision(const std::string& response) {
    // ADR-0091 §二.4：自由文本解析下沉为**公共单一实现** —— 插件与 harness turn 体
    // 共用同一份代码（不是两份拷贝）。
    //
    // 迁移背景：本函数原先自带一份三级 fallback 解析器（只存在于本插件的匿名 namespace）
    // ⇒ harness 路径拿不到它，而 §二.4 要求「能力表判定不支持时走自由文本 fallback」。
    // 迁移后语义与输出形状**逐字不变**（final / action_tool / action_args / response）。
    const auto parsed = ::agenticdsl::parse_free_text_tool_call(response);
    nlohmann::json out = ok_result(true);
    out["final"] = !parsed.is_tool_call;
    out["action_tool"] = parsed.tool_name;
    out["action_args"] = parsed.arguments;
    out["response"] = parsed.response;
    return out;
}

// ============================================================
// Helper: 提取 ```yaml fenced block 中的 DSL 内容
// 返回完整 markdown（含 ### AgenticDSL 前缀）
// ============================================================
std::string extract_agenticdsl_block(const std::string& plan) {
    // fork-join-dsl-migration BUG-3 fix: 容错接受 yaml/markdown/dsl/agenticdsl 任一 fence
    // (per Oracle 评估: 真实 LLM 输出 fence 标识不一, helper prompt 不强制 yaml).
    // regex 优先级: yaml > dsl/agenticdsl > markdown > 其它.
    static const std::vector<std::regex> fence_patterns = {
        std::regex(R"(```yaml\s*\n([\s\S]*?)\n```)", std::regex::ECMAScript),
        std::regex(R"(```dsl\s*\n([\s\S]*?)\n```)", std::regex::ECMAScript),
        std::regex(R"(```agenticdsl\s*\n([\s\S]*?)\n```)", std::regex::ECMAScript),
        std::regex(R"(```markdown\s*\n([\s\S]*?)\n```)", std::regex::ECMAScript),
    };
    for (const auto& fence_re : fence_patterns) {
        std::smatch m;
        if (std::regex_search(plan, m, fence_re)) {
            std::string yaml_content = m[1].str();
            // 重新包装为完整 markdown: 需要 ### AgenticDSL header + ```yaml fence
            return "### AgenticDSL `/main`\n```yaml\n" + yaml_content + "\n```\n";
        }
    }
    return "";
}

// loop-agent-dsl-execution: thread_local storage for parent engine's LLM provider
// Uses thread_local for per-thread isolation (multi-engine scenarios).
// nullptr = not set, mock fallback path.
static thread_local ::agenticdsl::ILLMProvider* tls_parent_provider = nullptr;

// ADR-0096 v1.1 amendment / E1.5: scope 命中 ⇒ resolver 是唯一权威（不回落 TLS）。
inline ::agenticdsl::ILLMProvider* resolve_loop_provider(const LoopScopeBinding& binding) {
    if (binding.scope_hit && binding.resolver) {
        return binding.resolver();
    }
    return tls_parent_provider;  // legacy 直调兜底
}


// C1: thread_local capture mode (0=None, 1=Training)
static thread_local std::atomic<int> tls_capture_mode{0};

// ADR-0068 附录 A 事件发射 helper (Decision 4/5): 未注入 bus 时静默跳过
inline nlohmann::json json_arg(const std::unordered_map<std::string, std::string>& args,
                                const std::string& key) {
    auto it = args.find(key);
    if (it == args.end()) return nlohmann::json();
    try {
        return nlohmann::json::parse(it->second);
    } catch (...) {
        return it->second;
    }
}

inline std::string str_arg(const std::unordered_map<std::string, std::string>& args,
                           const std::string& key, const std::string& default_val = "") {
    auto it = args.find(key);
    return (it != args.end()) ? it->second : default_val;
}
// ADR-0089 v1.4 GAP-2/3 fix: loop/process_task 抽为文件级函数, 供主 registry 与
// child engine 注册复用. fork_join.agent.md 的 task_a/b/c 节点依赖此工具, child
// engine 必须注册它, 否则 DSL fork_join 路径执行必失败 (Tool not registered).
inline nlohmann::json run_process_task(
    const std::unordered_map<std::string, std::string>& args,
    const LoopScopeBinding& binding) {
    std::string task_id = str_arg(args, "task_id");
    if (task_id.empty()) {
        return error_result("InvalidParams", "Missing 'task_id' argument");
    }
    std::string input = str_arg(args, "input");
    if (input.empty()) {
        return error_result("InvalidParams", "Missing 'input' argument");
    }
    ::agenticdsl::ILLMProvider* provider = resolve_loop_provider(binding);
    if (!provider) {
        if (binding.scope_hit) {
            return error_result("ProviderNotConfigured",
                "parent provider not configured in run scope");
        }
        return error_result("Unknown",
            "parent provider not set. Call loop/set_parent_provider first.");
    }
    std::string ledger_call_id;
    try {
        // ADR-0096 D4：admit→submit 间早退/异常由 guard 释放未消费预约（已 submit ⇒ disarm）
        LlmCallAdmitGuard admit_guard(binding.run_ledger.get());
        std::string prompt = "Task " + task_id + ": " + input;
        ::agenticdsl::GenerationRequest req(prompt);
        auto avail = provider->available_models();
        if (!avail.empty()) {
            req.params.model = avail.front().name;
        }
        if (binding.run_ledger) {
            ledger_call_id = binding.run_ledger->issue_call_id();
            const auto c = binding.run_ledger->admit("llm_call");
            if (c.hit) {
                return error_result("BudgetExhausted", "RunLedger admit denied: " + c.scope + "/" + c.kind);
            }
            admit_guard.arm();
        }
        auto res = provider->generate(req, binding.token);
        if (res.has_value()) {
            if (binding.run_ledger) {
                binding.run_ledger->submit(ledger_call_id, to_ledger_usage_from_generation(res.value()));
                admit_guard.disarm();
            }
            nlohmann::json out = ok_result(true);
            out["branch_id"] = task_id;
            out["result"] = std::move(res).value().text;
            return out;
        }
        if (binding.run_ledger) {
            ::agenticdsl::LedgerUsage u;
            u.input_tokens = {0, ::agenticdsl::Precision::unavailable};
            u.output_tokens = {0, ::agenticdsl::Precision::unavailable};
            u.cost_usd = {0, ::agenticdsl::Precision::not_applicable};
            binding.run_ledger->submit(ledger_call_id, u);
            admit_guard.disarm();
        }
        if (res.error().code == ::agenticdsl::LLMError::Code::Cancelled) {
            return error_result("Cancelled", "Cancelled: " + res.error().message);
        }
        return error_result("Unknown", res.error().message);
    } catch (const std::exception& e) {
        // guard 已在栈展开时 release（此处不得再 release，避免双扣）
        return error_result("Unknown", e.what());
    }
}

// ADR-0089 v1.4 GAP-5 fix: loop/execute_plan 抽为文件级函数, 供主 registry 与
// child engine 注册复用. plan_execute.agent.md 的 execute 节点依赖此工具, child
// engine 必须注册它, 否则 DSL plan_execute 路径执行必失败 (Tool not registered).
inline nlohmann::json run_execute_plan(
    const std::unordered_map<std::string, std::string>& args,
    const LoopScopeBinding& binding) {
    std::string plan = str_arg(args, "plan");
    if (plan.empty()) {
        return error_result("InvalidParams", "Missing 'plan' argument");
    }
    ::agenticdsl::ILLMProvider* provider = resolve_loop_provider(binding);
    if (!provider) {
        if (binding.scope_hit) {
            return error_result("ProviderNotConfigured",
                "parent provider not configured in run scope");
        }
        return error_result("Unknown",
            "parent provider not set. Call loop/set_parent_provider first.");
    }
    std::string agenticdsl_md = extract_agenticdsl_block(plan);
    if (agenticdsl_md.empty()) {
        return error_result("InvalidParams",
            "plan is not AgenticDSL markdown: no ```yaml AgenticDSL block found");
    }
    try {
        // ADR-0096 v1.1 amendment / E1.5：child engine 经父 run 的 RunScopeProvider
        // 取 provider + 继承取消 token（不新建 child scope）。
        auto scoped = std::make_shared<::agenticdsl::RunScopeProvider>(
            *provider, binding.token, binding.run_ledger);
        auto child = ::agenticdsl::DSLEngine::from_markdown(
            agenticdsl_md, *scoped);
        // ADR-0097 D1/D3/D4（E3）：子引擎契约 —— isolated + fail-closed + 审计 sink。
        // 缺策略/无 transport ⇒ 需审批调用 fail-closed；无 sink ⇒ 禁止带病创建。
        std::string contract_reason;
        if (!apply_loop_subengine_contract(*child, "loop/execute_plan", "execute_plan",
                                           binding, &contract_reason)) {
            // ADR-0099 D1/D5：授权 / 安全拒绝 ⇒ PermissionDenied + reason；其余保持 InvalidParams
            if (contract_reason == "no_policy" || contract_reason == "max_nesting_depth") {
                auto denied = error_result("PermissionDenied",
                    "subengine contract rejected: " + contract_reason);
                denied["reason"] = contract_reason;
                return denied;
            }
            return error_result("InvalidParams",
                "subengine contract injection failed (audit/policy contract invalid)");
        }
        // ADR-0097 D4：清理默认 builtin（web_search/get_weather/calculate），避免未审计暴露。
        clear_default_builtin_tools(child->get_tool_registry());
        child->register_llm_tool(
            "llama-default",
            std::make_unique<ProviderLLMTool>(
                *scoped, binding.token, std::vector<::agenticdsl::ToolSpec>{},
                std::vector<::agenticdsl::ChatMessage>{}, binding.run_ledger));
        register_react_support_tools_for_child(*child, binding);
        ::agenticdsl::LayeredContext ctx;
        std::string context_str = str_arg(args, "context");
        if (!context_str.empty()) {
            try {
                auto context_json = nlohmann::json::parse(context_str);
                ctx.working.merge_patch(context_json);
            } catch (const nlohmann::json::parse_error&) {
                return error_result("InvalidParams",
                    "context argument is not valid JSON");
            }
        }
        auto result = child->run(ctx, ::agenticdsl::ExecutionFlag::Autonomous);
        nlohmann::json output;
        output["ok"] = result.success;
        output["success"] = result.success;
        output["error_code"] = result.success
            ? nlohmann::json(nullptr)
            : nlohmann::json(child_result_error_code(result));
        if (!result.success && !result.message.empty()) {
            output["error"] = result.message;
        }
        output["results"] = result.final_context;
        output["total_steps"] = static_cast<int>(child->get_last_traces().size());
        return output;
    } catch (const std::exception& e) {
        return error_result("Unknown", e.what());
    }
}


inline int int_arg(const std::unordered_map<std::string, std::string>& args,
                   const std::string& key, int default_val = 0) {
    auto it = args.find(key);
    if (it == args.end()) return default_val;
    try { return std::stoi(it->second); } catch (...) { return default_val; }
}

// 找到 lib/loop/ 目录路径
fs::path find_loop_dir() {
    // 1. 环境变量
    const char* env_path = std::getenv("HYDRAFORGE_LOOP_DIR");
    if (env_path) return env_path;

    // 2. 当前工作目录相对路径 (CWD = tests/ 时向上找 ../../../lib/loop)
    fs::path cwd = fs::current_path();
    for (int depth = 0; depth < 5; ++depth) {
        fs::path candidate = cwd / "lib" / "loop";
        if (fs::exists(candidate)) return candidate;
        if (cwd == cwd.parent_path()) break;
        cwd = cwd.parent_path();
    }

    // 3. Fallback: 相对当前 CWD
    return fs::current_path() / "lib" / "loop";
}

std::string load_agent_file(const std::string& loop_type) {
    fs::path loop_dir = find_loop_dir();
    fs::path agent_file = loop_dir / (loop_type + ".agent.md");

    if (!fs::exists(agent_file)) {
        throw std::runtime_error(
            "Loop Agent file not found: " + agent_file.string()
        );
    }

    std::ifstream f(agent_file);
    if (!f.is_open()) {
        throw std::runtime_error(
            "Cannot open loop file: " + agent_file.string()
        );
    }
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}


// ============================================================
// ADR-0094（2026-12-19）：harness → meta-loop 桥接工具 loop/meta_loop
//   - 子引擎加载 lib/loop/meta_loop.agent.md（start → generate_subgraph → end）跑 Autonomous
//   - 显式通道仅 user_input(=prompt) 与 context(JSON 编码 string，必须 object)
//   - provider 缺失 fail-fast ProviderNotConfigured（禁止 loop/run 的 mock fallback）
//   - 失败真值表 / 返回字段按 docs/adr/adr-0094-meta-loop-harness-bridge.md D3
// ============================================================
inline nlohmann::json meta_loop_error(const char* ec, const std::string& err) {
    nlohmann::json j;
    j["ok"] = false;
    j["success"] = false;
    j["error_code"] = ec;
    j["error"] = err;
    j["terminated_by_budget"] = false;
    j["dynamic_paths"] = nlohmann::json::array();
    j["results"] = nlohmann::json::object();
    return j;
}

// D5 工具白名单：子引擎只保留带 input_schema 的 calculate（+ llama-default LLM 工具，
// 不在 list_metadata() 里）。剔除 DSLEngine 默认注册的 mock web_search / get_weather
// 以及 session.* —— 不转发宿主工具。
inline void apply_meta_loop_tool_whitelist(::agenticdsl::DSLEngine& child) {
    auto& reg = child.get_tool_registry();
    for (const char* name : {"web_search", "get_weather", "calculate",
                             "session.create", "session.destroy",
                             "session.set_var", "session.get_var"}) {
        if (reg.has_tool(name)) reg.unregister_tool_function(name);
    }
    ::agenticdsl::ToolMetadata calc_meta;
    calc_meta.name = "calculate";
    calc_meta.description = "Evaluate a op b (op is one of + - * /)";
    calc_meta.domain = "builtin";
    calc_meta.category = ::agenticdsl::ToolCategory::ReadOnly;
    calc_meta.min_layer = ::agenticdsl::LayerProfile::Workflow;
    calc_meta.approval = ::agenticdsl::ApprovalPolicy{true, true, false, false};
    calc_meta.input_schema = nlohmann::json{
        {"type", "object"},
        {"properties",
         {{"a", {{"type", "string"}}},
          {"b", {{"type", "string"}}},
          {"op", {{"type", "string"}, {"enum", nlohmann::json::array({"+", "-", "*", "/"})}}}}},
        {"required", nlohmann::json::array({"a", "b", "op"})}};
    child.register_tool(
        "calculate", calc_meta,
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
                const std::string& op = op_it->second;
                if (op == "/" && b == 0.0) return nlohmann::json{{"error", "Division by zero"}};
                double result = 0.0;
                if (op == "+") result = a + b;
                else if (op == "-") result = a - b;
                else if (op == "*") result = a * b;
                else if (op == "/") result = a / b;
                else return nlohmann::json{{"error", "Unsupported operator: " + op}};
                return nlohmann::json{{"result", result}};
            } catch (const std::exception&) {
                return nlohmann::json{{"error", "Invalid number format"}};
            }
        });
}

inline nlohmann::json run_meta_loop(
    const ::agenticdsl::ToolCallContext& tool_ctx,
    const std::unordered_map<std::string, std::string>& args) {
    // 校验顺序：参数 → provider → 建子引擎
    auto prompt_it = args.find("prompt");
    if (prompt_it == args.end() || prompt_it->second.empty()) {
        return meta_loop_error("InvalidParams", "Missing 'prompt' argument");
    }
    nlohmann::json context_json = nlohmann::json::object();
    auto ctx_it = args.find("context");
    if (ctx_it != args.end() && !ctx_it->second.empty()) {
        try {
            context_json = nlohmann::json::parse(ctx_it->second);
        } catch (const nlohmann::json::parse_error&) {
            return meta_loop_error("InvalidParams", "context argument is not valid JSON");
        }
        if (!context_json.is_object()) {
            return meta_loop_error("InvalidParams", "context argument must be a JSON object");
        }
    }
    // ADR-0096 D2：scope 命中 ⇒ scope 是唯一权威（TLS 不参与裁决）；
    //              scope 未命中 ⇒ 回落 legacy 直调装配入口（loop/set_parent_provider 的 TLS）。
    const LoopScopeBinding binding = binding_from_tool_context(tool_ctx);
    ::agenticdsl::ILLMProvider* provider = resolve_loop_provider(binding);
    if (provider == nullptr) {
        return meta_loop_error("ProviderNotConfigured",
            "parent provider not set. Call loop/set_parent_provider first.");
    }
    try {
        const std::string agent_content = load_agent_file("meta_loop");
        // ADR-0096 D1：把 run 的取消 token 注入 provider ⇒ 子引擎内的 generate_subgraph
        // （其自身传空 token）也落在同一取消域内。
        auto scoped = std::make_shared<::agenticdsl::RunScopeProvider>(
            *provider, binding.token, binding.run_ledger);
        auto child = ::agenticdsl::DSLEngine::from_markdown(agent_content, *scoped);
        // ADR-0097 D1/D3/D4（E3）：子引擎契约 —— isolated + fail-closed + 审计 sink。
        std::string contract_reason;
        if (!apply_loop_subengine_contract(*child, "loop/meta_loop", "meta_loop",
                                           binding, &contract_reason)) {
            // ADR-0099 D1/D5：授权 / 安全拒绝 ⇒ PermissionDenied + reason；其余保持 InvalidParams
            if (contract_reason == "no_policy" || contract_reason == "max_nesting_depth") {
                auto denied = meta_loop_error("PermissionDenied",
                    "subengine contract rejected: " + contract_reason);
                denied["reason"] = contract_reason;
                return denied;
            }
            return meta_loop_error("InvalidParams",
                "subengine contract injection failed (audit/policy contract invalid)");
        }
        child->register_llm_tool(
            "llama-default",
            std::make_unique<ProviderLLMTool>(*scoped, binding.token,
                                              std::vector<::agenticdsl::ToolSpec>{},
                                              std::vector<::agenticdsl::ChatMessage>{},
                                              binding.run_ledger));
        apply_meta_loop_tool_whitelist(*child);

        ::agenticdsl::LayeredContext ctx;
        for (auto it = context_json.begin(); it != context_json.end(); ++it) {
            ctx.working[it.key()] = it.value();
        }
        // prompt > context.user_input：显式 prompt 入参优先
        ctx.working["user_input"] = prompt_it->second;
        // 模板 {{ context }} 的规范化渲染来源（同 loop/run 的 context 变量语义）
        ctx.working["context"] = context_json.dump();

        auto result = child->run(ctx, ::agenticdsl::ExecutionFlag::Autonomous);

        nlohmann::json output;
        const bool terminated = result.terminated_by_budget;
        const bool ok = result.success && !terminated;
        output["ok"] = ok;
        output["success"] = result.success;
        output["terminated_by_budget"] = terminated;
        if (ok) {
            output["error_code"] = nullptr;
            // 成功路径**不得**输出字符串 `error` 键（否则 ToolCoordinator 会按错误处理）
        } else {
            std::string code;  // ADR-0023 v1.1 V1：terminated→BudgetExhausted；否则 child_result_error_code
            if (terminated) {
                code = "BudgetExhausted";
            } else {
                code = child_result_error_code(result);
            }
            output["error_code"] = code;
            output["error"] = result.message;
        }
        nlohmann::json results = nlohmann::json::object();
        if (auto pv = result.final_context.find("paths"); pv != result.final_context.end()) {
            results["paths"] = *pv;
        }
        output["results"] = results;
        nlohmann::json dynamic_paths = nlohmann::json::array();
        if (auto pv = result.final_context.find("paths"); pv != result.final_context.end()) {
            if (pv->is_string()) {
                dynamic_paths.push_back(pv->get<std::string>());
            } else if (pv->is_array()) {
                for (const auto& item : *pv) {
                    if (item.is_string()) dynamic_paths.push_back(item.get<std::string>());
                }
            }
        }
        output["dynamic_paths"] = dynamic_paths;
        return output;
    } catch (const std::exception& e) {
        return meta_loop_error("Unknown", e.what());
    }
}

}  // namespace

// loop-agent-dsl-execution: thread_local storage for parent engine's LLM provider
// (declared in anonymous namespace above for all tool lambdas to access)

// §4.0.4 chat-async-io-consumer-loop: REMOVED file-static g_loop_registry
// Now uses hydraforge::pdk::g_cancellation_registry (same identity as ChatSession)

// --- pdk_plugin_info ---
extern "C" const hydraforge::PluginInfo pdk_plugin_info = {
    hydraforge::CURRENT_ABI_VERSION,                                  // abi_version = 2
    "chat.loop",                                                      // name[64]
    0, 1, 0,                                                          // semver major.minor.patch
    "Loop Agent - React/PlanExecute/ForkJoin DSL executor",           // description[256]
    "react_loop,plan_execute_loop,fork_join_loop",                    // capabilities[512]
    ""                                                                // dependencies[256]
};

// --- pdk_register_tools ---
extern "C" void pdk_register_tools(::agenticdsl::IToolRegistry& registry) {
    // loop/set_parent_provider — 配置父引擎 LLM provider 引用
    // force_approval_always=true, allowed_layers={Workflow} (仅 hand-written DSL 可调用)
    registry.register_tool_function(
        "loop/set_parent_provider",
        ::agenticdsl::ToolMetadata{
            .name = "loop/set_parent_provider",
            .description = "Set parent engine LLM provider for loop agent DSL execution",
            .domain = "loop",
            .category = ::agenticdsl::ToolCategory::StateModify,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{
                .requires_approval_in_plan = false,
                .requires_approval_in_agent = true,
                .requires_approval_in_yolo = false,
                .force_approval_always = true
            },
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow}
        },
        [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
            auto it = args.find("provider_ptr");
            if (it == args.end() || it->second.empty()) {
                return {{"success", false}, {"ok", false},
                        {"error_code", "InvalidParams"}, {"error", "Missing provider_ptr argument"}};
            }
            try {
                auto* new_provider = reinterpret_cast<::agenticdsl::ILLMProvider*>(
                    std::stoull(it->second));
                if (!new_provider) {
                    return {{"success", false}, {"ok", false},
                            {"error_code", "InvalidParams"}, {"error", "Null provider_ptr"}};
                }
                if (tls_parent_provider && tls_parent_provider != new_provider) {
                    LOG_WARN("[loop_agent] WARNING: overwriting parent provider "
                             << tls_parent_provider << " → " << new_provider);
                }
                tls_parent_provider = new_provider;
                return {{"success", true}, {"ok", true}, {"error_code", nullptr}};
            } catch (const std::exception& e) {
                return {{"success", false}, {"ok", false},
                        {"error_code", "Unknown"},
                        {"error", std::string("Invalid provider_ptr: ") + e.what()}};
            }
        }
    );

    // ============================================================
    // loop/decide_react — 三级 ReAct 决策解析器 (C1)
    // ============================================================
    registry.register_tool_function(
        "loop/decide_react",
        ::agenticdsl::ToolMetadata{
            .name = "loop/decide_react",
            .description = "Parse LLM response into ReAct decision using 3-level fallback",
            .domain = "loop",
            .category = ::agenticdsl::ToolCategory::Execute,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{
                .requires_approval_in_plan = false,
                .requires_approval_in_agent = true,
                .requires_approval_in_yolo = false,
                .force_approval_always = false
            },
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow}
        },
        [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
            // 获取 response 参数
            auto it = args.find("response");
            if (it == args.end() || it->second.empty()) {
                return error_result("InvalidParams", "Missing 'response' argument");
            }
            const std::string& response = it->second;
            return parse_react_decision(response);
        }
    );

    // loop/execute_plan — 子图执行器 (C1, design D2)
    // ADR-0089 v1.4 GAP-5 fix: lambda 委托 run_execute_plan (单源, 与 child engine 注册复用)
    // ADR-0096 v1.1 amendment / E1.5：contextual 注册 ⇒ 从 ToolCallContext 取 scope binding。
    registry.register_tool_function_contextual(
        "loop/execute_plan",
        ::agenticdsl::ToolMetadata{
            .name = "loop/execute_plan",
            .description = "Execute an AgenticDSL plan as a child engine synchronously",
            .domain = "loop",
            .category = ::agenticdsl::ToolCategory::Execute,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{
                .requires_approval_in_plan = false,
                .requires_approval_in_agent = true,
                .requires_approval_in_yolo = false,
                .force_approval_always = false
            },
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow},
            // 输出敏感性（2026-12-10 守卫判据 ①）：本工具经 contextual 注册但不产流（不安装 stream_chunk）⇒ false。
            .sensitive_output = false
        },
         [](const std::unordered_map<std::string, std::string>& args,
             const ::agenticdsl::ToolCallContext& ctx) -> nlohmann::json {
             return run_execute_plan(args, binding_from_tool_context(ctx));
         }
     );

    // ============================================================
    // loop/meta_loop — ADR-0094: harness → meta-loop 桥接（单一入口）
    // ADR-0096 D2：注册为 contextual handler —— 从 ToolCallContext 取 run 级
    // provider 解析器 / 取消 token（scope 命中 ⇒ 唯一权威；scope 未命中 ⇒ TLS legacy 兜底）。
    // ⚠ 入参 schema 保持不变（仍只 prompt + context）。
    // ============================================================
    registry.register_tool_function_contextual(
        "loop/meta_loop",
        ::agenticdsl::ToolMetadata{
            .name = "loop/meta_loop",
            .description = "Run a single-shot meta-loop (generate_subgraph) in a child DSL engine",
            .domain = "loop",
            .category = ::agenticdsl::ToolCategory::Execute,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{
                .requires_approval_in_plan = false,
                .requires_approval_in_agent = true,
                .requires_approval_in_yolo = false,
                .force_approval_always = false
            },
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow},
            .input_schema = nlohmann::json{
                {"type", "object"},
                {"properties",
                 {{"prompt", {{"type", "string"}}},
                  {"context", {{"type", "string"}}}}},
                {"required", nlohmann::json::array({"prompt"})}},
            // 输出敏感性（2026-12-10 守卫判据 ①）：本工具经 contextual 注册但**不产流**
            // （不安装 stream_chunk）⇒ 输出不走增量外发面；显式声明 false。
            .sensitive_output = false
        },
        [](const std::unordered_map<std::string, std::string>& args,
           const ::agenticdsl::ToolCallContext& ctx) -> nlohmann::json {
            return run_meta_loop(ctx, args);
        });

    // ============================================================
    // loop/process_task — 单分支执行器 (C1, design D3)
    // ADR-0089 v1.4 GAP-2/3 fix: lambda 委托 run_process_task (单源, 与 child engine 注册复用)
    // ============================================================
    // ADR-0096 v1.1 amendment / E1.5：contextual 注册 ⇒ 从 ToolCallContext 取 scope binding。
    registry.register_tool_function_contextual(
        "loop/process_task",
        ::agenticdsl::ToolMetadata{
            .name = "loop/process_task",
            .description = "Execute a single task via one bridged LLM call",
            .domain = "loop",
            .category = ::agenticdsl::ToolCategory::Execute,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{
                .requires_approval_in_plan = false,
                .requires_approval_in_agent = true,
                .requires_approval_in_yolo = false,
                .force_approval_always = false
            },
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow},
            // 输出敏感性（2026-12-10 守卫判据 ①）：本工具经 contextual 注册但不产流（不安装 stream_chunk）⇒ false。
            .sensitive_output = false
        },
        [](const std::unordered_map<std::string, std::string>& args,
            const ::agenticdsl::ToolCallContext& ctx) -> nlohmann::json {
            return run_process_task(args, binding_from_tool_context(ctx));
        }
    );

    // ============================================================
    // loop/set_capture_mode — Data-RSI 采集开关 MVP stub (C1, design D4)
    // ============================================================
    registry.register_tool_function(
        "loop/set_capture_mode",
        ::agenticdsl::ToolMetadata{
            .name = "loop/set_capture_mode",
            .description = "Switch thread-local capture mode (None/Training)",
            .domain = "loop",
            .category = ::agenticdsl::ToolCategory::StateModify,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{
                .requires_approval_in_plan = false,
                .requires_approval_in_agent = true,
                .requires_approval_in_yolo = false,
                .force_approval_always = true
            },
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow}
        },
        [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
            std::string mode = str_arg(args, "mode");
            if (mode == "None") {
                tls_capture_mode.store(0, std::memory_order_relaxed);
                return ok_result(true);
            } else if (mode == "Training") {
                tls_capture_mode.store(1, std::memory_order_relaxed);
                return ok_result(true);
            } else {
                return error_result("InvalidParams",
                    "Invalid capture mode: '" + mode + "'. Must be 'None' or 'Training'.");
            }
        }
    );

    // ============================================================
    // loop/run — 注册 loop/run 工具 (C0 ship, C1 重构 ProviderLLMTool)
    // ============================================================
    registry.register_tool_function_contextual(
        "loop/run",
        ::agenticdsl::ToolMetadata{
            .name = "loop/run",
            .description = "Run an agent loop from a .agent.md file",
            .domain = "loop",
            .category = ::agenticdsl::ToolCategory::Execute,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{
                .requires_approval_in_plan = false,
                .requires_approval_in_agent = true,
                .requires_approval_in_yolo = false,
                .force_approval_always = false
            },
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow},
            // 输出敏感性（2026-12-10 守卫判据 ①）：本工具经 contextual 注册但不产流（不安装 stream_chunk）⇒ false。
            .sensitive_output = false
        },
        [&registry](const std::unordered_map<std::string, std::string>& args,
                    const ::agenticdsl::ToolCallContext& ctx) -> nlohmann::json {
            std::string loop_type = str_arg(args, "loop_type", "react");
            std::string user_prompt = str_arg(args, "prompt");

            // loop_type 合法性校验
            if (loop_type != "react" && loop_type != "plan_execute" && loop_type != "fork_join") {
                return {{"ok", false},
                        {"success", false},
                        {"error_code", "InvalidParams"},
                        {"error", "Invalid loop_type: '" + loop_type +
                         "'. Must be one of: react, plan_execute, fork_join"}};
            }

            // 可选 bus 注入
            ::agenticdsl::IInteractionBus* bus = nullptr;
            {
                auto bus_it = args.find("bus_ptr");
                if (bus_it != args.end() && !bus_it->second.empty()) {
                    bus = reinterpret_cast<::agenticdsl::IInteractionBus*>(
                        std::stoull(bus_it->second));
                }
            }
            std::string session_id = str_arg(args, "session_id");

            // §4.0.10 chat-async-io-consumer-loop: resolve from shared g_cancellation_registry
            std::string cancellation_id = str_arg(args, "cancellation_id");
            std::stop_token cancellation_token;
            if (!cancellation_id.empty() && hydraforge::pdk::g_cancellation_registry) {
                cancellation_token =
                    hydraforge::pdk::g_cancellation_registry->resolve_token(cancellation_id);
            }

            // ADR-0096 v1.1 amendment / E1.5：scope 命中 ⇒ resolver 唯一权威 + scope token；
            // legacy 直调（无 scope）保留 {TLS provider, cancellation_id token} 兜底。
            LoopScopeBinding binding = binding_from_tool_context(ctx);
            if (!binding.token.stop_possible() && cancellation_token.stop_possible()) {
                binding.token = cancellation_token;
            }
            ::agenticdsl::ILLMProvider* provider = resolve_loop_provider(binding);

            // L-C2a: no parent provider => explicit failure (no silent fake success).
            // Mock response is allowed only when caller explicitly opts in (mock_fallback=true,
            // e.g. ChatSession with provider="mock" in tests) and never reports fabricated usage.
            std::string mock_fallback_str = str_arg(args, "mock_fallback");
            bool mock_fallback_mode = (mock_fallback_str == "true");
            if (!provider && !mock_fallback_mode) {
                return {{"ok", false},
                        {"success", false},
                        {"error_code", "ProviderNotConfigured"},
                        {"error", "Parent LLM provider not set. Call loop/set_parent_provider first."},
                        {"response", ""},
                        {"steps", 0},
                        {"tokens_used", 0},
                        {"tokens_used_precision", "unavailable"},
                        {"cost_usd", 0.0},
                        {"cost_precision", "unavailable"},
                        {"usage_available", false}};
            }
            if (!provider || mock_fallback_mode) {
                nlohmann::json output;
                output["response"] =
                    "[loop_agent/" + loop_type + "] Processed: \"" + user_prompt + "\"\n\n"
                    "Mock fallback: explicit mock_fallback mode.";
                output["steps"] = 1;
                // ADR-0096 D4 / AC-E2-7：无 provider usage ⇒ 四态 unavailable（**不得**用 0 伪装）。
                output["tokens_used"] = 0;
                output["tokens_used_precision"] = "unavailable";
                output["cost_usd"] = 0.0;
                output["cost_precision"] = "unavailable";
                output["usage_available"] = false;
                output["success"] = true;
                output["ok"] = true;
                output["error_code"] = nullptr;

                return output;
            }

            // 收到取消请求时提前返回
            if (binding.token.stop_requested()) {
                nlohmann::json cancelled_result;
                cancelled_result["success"] = false;
                cancelled_result["ok"] = false;
                cancelled_result["error_code"] = "Cancelled";
                cancelled_result["error"] = "cancelled";
                cancelled_result["response"] = "";
                cancelled_result["steps"] = 0;
                cancelled_result["tokens_used"] = 0;
                cancelled_result["tokens_used_precision"] = "unavailable";
                cancelled_result["cost_usd"] = 0.0;
                cancelled_result["cost_precision"] = "unavailable";
                cancelled_result["usage_available"] = false;
                return cancelled_result;
            }

            // Real DSL execution path
            try {
                auto agent_content = load_agent_file(loop_type);

                // ADR-0096 v1.1 amendment / E1.5：child engine 经父 run 的 RunScopeProvider
                // 取 provider + 继承取消 token（不新建 child scope / 不经 TLS 权威）。
                auto scoped = std::make_shared<::agenticdsl::RunScopeProvider>(
                    *provider, binding.token, binding.run_ledger);
                auto child = ::agenticdsl::DSLEngine::from_markdown(
                    agent_content, *scoped);
                // ADR-0097 D1/D3/D4（E3）：子引擎契约 —— isolated + fail-closed + 审计 sink。
                std::string contract_reason;
                if (!apply_loop_subengine_contract(*child, "loop/run", "run",
                                                   binding, &contract_reason)) {
                    // ADR-0099 D1/D5：授权 / 安全拒绝 ⇒ PermissionDenied + reason；其余保持 InvalidParams
                    nlohmann::json denied = (contract_reason == "no_policy" ||
                                             contract_reason == "max_nesting_depth")
                        ? error_result("PermissionDenied",
                              "subengine contract rejected: " + contract_reason)
                        : error_result("InvalidParams",
                              "subengine contract injection failed (audit/policy contract invalid)");
                    if (contract_reason == "no_policy" ||
                        contract_reason == "max_nesting_depth") {
                        denied["reason"] = contract_reason;
                    }
                    denied["tokens_used"] = 0;
                    denied["tokens_used_precision"] = "unavailable";
                    return denied;
                }
                // ADR-0097 D4：清理默认 builtin（web_search/get_weather/calculate）。
                clear_default_builtin_tools(child->get_tool_registry());

                // ADR-0091 §二.6：把 registry 里的工具元数据组装成下发模型的声明集。
                // `tools` 参数是 JSON 数组（工具名）；空 = 全部已注册工具。
                std::vector<::agenticdsl::ToolSpec> tool_specs;
                {
                    std::vector<std::string> wanted;
                    std::string tools_json = str_arg(args, "tools");
                    if (!tools_json.empty()) {
                        try {
                            auto parsed = nlohmann::json::parse(tools_json);
                            if (parsed.is_array()) {
                                for (const auto& item : parsed) {
                                    if (item.is_string()) wanted.push_back(item.get<std::string>());
                                }
                            }
                        } catch (const nlohmann::json::parse_error&) {
                            // 非法 tools 参数：忽略并按「全部工具」处理（不静默崩）
                            wanted.clear();
                        }
                    }
                    // 声明集唯一入口（1.4a / ADR-0091 §2.5）：活动集 ∩ 暴露度策略。
                    // 缺失工具**显式回报**，由调用方决定报错还是降级 —— 此处保持 legacy 行为
                    // （strict=false + WARN），harness 路径（ADR-0090）走 strict=true 的显式错误语义。
                    auto decl = ::agenticdsl::build_tool_declarations(
                        registry, wanted, /*strict=*/false);
                    tool_specs = std::move(decl.declared);
                    // kDeferred 只进索引（1.4b 的按需激活入口）；kHidden 不外泄。
                    // legacy 路径本期不下发索引（agent 侧尚无激活通道），仅记录便于诊断。
                    if (!decl.deferred.empty() || !decl.hidden.empty()) {
                        LOG_WARN("loop/run: " << decl.deferred.size() << " deferred / "
                                 << decl.hidden.size()
                                 << " hidden tool(s) excluded from declaration set");
                    }
                    for (const auto& d : decl.degraded) {
                        LOG_WARN("loop/run: tool '" << d
                                 << "' has no input_schema; declaration degraded");
                    }
                    for (const auto& m : decl.missing) {
                        LOG_WARN("loop/run: requested tool '" << m
                                 << "' is not registered; omitted from declaration set");
                    }
                }

                // 对话消息（原生协议承载）：system + user + 历史
                std::vector<::agenticdsl::ChatMessage> messages;
                {
                    std::string sys = str_arg(args, "system_prompt");
                    if (!sys.empty()) {
                        messages.push_back(::agenticdsl::ChatMessage{"system", sys});
                    }
                    std::string history_json = str_arg(args, "history");
                    if (!history_json.empty()) {
                        try {
                            auto hist = nlohmann::json::parse(history_json);
                            if (hist.is_array()) {
                                for (const auto& m : hist) {
                                    if (!m.is_object()) continue;
                                    std::string role = m.value("role", "user");
                                    std::string content;
                                    if (m.contains("content")) {
                                        content = m["content"].is_string()
                                                      ? m["content"].get<std::string>()
                                                      : m["content"].dump();
                                    }
                                    messages.push_back(::agenticdsl::ChatMessage{role, content});
                                }
                            }
                        } catch (const nlohmann::json::parse_error&) {
                            LOG_WARN("loop/run: history argument is not valid JSON; ignored");
                        }
                    }
                    messages.push_back(::agenticdsl::ChatMessage{"user", user_prompt});
                }

                // 使用文件级 ProviderLLMTool (C1 重构) —— 带上声明集与消息
                child->register_llm_tool(
                    "llama-default",
                    std::make_unique<ProviderLLMTool>(*scoped,
                                                      binding.token,
                                                      tool_specs, messages,
                                                      binding.run_ledger));

                // Wave 2 P0 D4: 注册 react.agent.md 依赖的工具到 child engine
                // (loop/decide_react for decide node + finish for act terminal)
                register_react_support_tools_for_child(*child, binding);

                ::agenticdsl::LayeredContext ctx;
                ctx.working["user_input"] = user_prompt;
                ctx.working["system_prompt"] = str_arg(args, "system_prompt");
                ctx.working["history"] = str_arg(args, "history");
                // ADR-0089 v1.4 GAP-5 fix: plan_execute.agent.md plan 节点引用 {{context}}
                // (prompt_template "Context: {{context}}"), 此前 loop/run 未注入导致
                // "Template render error: variable 'context' not found" — DSL plan_execute
                // 路径从创建起即失败. 注入 context (默认空, 与 history 语义一致).
                ctx.working["context"] = str_arg(args, "context");
                ctx.working["step"] = 0;

                // Wave 2 P0 D4: Autonomous mode skips DSL_CALL pause, lets full
                // react loop (think → decide → act → observe → end) execute.
                auto result = child->run(ctx, ::agenticdsl::ExecutionFlag::Autonomous);

                nlohmann::json output;
                output["success"] = result.success;
                output["ok"] = result.success;
                output["error_code"] = result.success
                    ? nlohmann::json(nullptr)
                    : nlohmann::json(child_result_error_code(result));
                output["error"]   = result.success ? "" : result.message;
                std::string response_text;
                if (auto dv = result.final_context.find("decision");
                    dv != result.final_context.end() && dv->is_object()) {
                    auto rv = dv->find("response");
                    if (rv != dv->end() && rv->is_string() && !rv->get<std::string>().empty()) {
                        response_text = rv->get<std::string>();
                    }
                }
                if (response_text.empty()) {
                    for (const char* k : {"response", "output",
                                          "llm_response", "plan_response",
                                          "final_result"}) {
                        auto v = result.final_context.find(k);
                        if (v != result.final_context.end() && v->is_string() &&
                            !v->get<std::string>().empty()) {
                            response_text = v->get<std::string>();
                            break;
                        }
                    }
                }
                if (response_text.empty()) response_text = result.message;
                output["response"] = response_text;
                // Wave 2 P0 Oracle C1: 真实步数 (替代硬编码 1)
                output["steps"]  = static_cast<int>(child->get_last_traces().size());
                // ADR-0096 D4 / AC-E2-7：loop/run 尚不读 provider usage / CostTracker ⇒
                // 四态 unavailable（**不得**用 0 伪装已测用量）。
                output["tokens_used"] = 0;
                output["tokens_used_precision"] = "unavailable";
                output["cost_usd"]    = 0.0;
                output["cost_precision"] = "unavailable";
                output["usage_available"] = false;
                return output;
            } catch (const std::exception& e) {
                return {{"ok", false}, {"success", false}, {"error_code", "Unknown"},
                        {"error", e.what()},
                        {"response", ""}, {"steps", 0}, {"tokens_used", 0},
                        {"tokens_used_precision", "unavailable"},
                        {"cost_usd", 0.0}, {"cost_precision", "unavailable"},
                        {"usage_available", false}};
            }
        }
    );

    // ============================================================
    // loop/run_plan — Plan phase helper (ADR-0089 v1.3 D5, DSL 可选调用)
    // 单源: loop_phases::run_plan_phase. 不接收 bus_ptr, 不发射事件 (D6 bus 边界规则).
    // ============================================================
    registry.register_tool_function_contextual(
        "loop/run_plan",
        ::agenticdsl::ToolMetadata{
            .name = "loop/run_plan",
            .description = "Execute Plan phase: LLM generates plan DSL from context (single-source loop_phases helper)",
            .domain = "loop",
            .category = ::agenticdsl::ToolCategory::Execute,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{
                .requires_approval_in_plan = false,
                .requires_approval_in_agent = true,
                .requires_approval_in_yolo = false,
                .force_approval_always = false
            },
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow},
            // 输出敏感性（2026-12-10 守卫判据 ①）：本工具经 contextual 注册但**不产流**
            // （不安装 stream_chunk）⇒ 输出不走增量外发面；显式声明 false。
            .sensitive_output = false
        },
        [](const std::unordered_map<std::string, std::string>& args,
           const ::agenticdsl::ToolCallContext& tool_ctx) -> nlohmann::json {
            std::string goal = str_arg(args, "goal");
            if (goal.empty()) {
                return {{"ok", false}, {"success", false},
                        {"error_code", "InvalidParams"},
                        {"error", "Missing 'goal' argument"}};
            }
            if (!tls_parent_provider) {
                return {{"ok", false}, {"success", false},
                        {"error_code", "Unknown"},
                        {"error", "Parent LLM provider not set. Call loop/set_parent_provider first."}};
            }
            ::agenticdsl::LayeredContext ctx;
            ctx.working["user_input"] = goal;
            // ADR-0096 D4（run-ledger-subengine-wiring）：ledger 经 ToolCallContext 载体传入。
            const LoopScopeBinding binding = binding_from_tool_context(tool_ctx);
            auto plan_output = ::hydraforge::pdk::loop_phases::run_plan_phase(
                *tls_parent_provider, goal, ctx, std::stop_token{}, binding.run_ledger);
            if (!plan_output.has_value()) {
                return {{"ok", false}, {"success", false},
                        {"error_code", "Unknown"},
                        {"error", "Plan phase returned empty"}};
            }
            return {{"ok", true}, {"success", true},
                    {"error_code", nullptr},
                    {"plan", *plan_output}};
        }
    );

    // ============================================================
    // loop/run_verify — Verify phase helper (ADR-0089 v1.3 D5, DSL 可选调用)
    // 单源: loop_phases::run_verify_phase. 不接收 bus_ptr, 不发射事件 (D6 bus 边界规则).
    // ============================================================
    registry.register_tool_function_contextual(
        "loop/run_verify",
        ::agenticdsl::ToolMetadata{
            .name = "loop/run_verify",
            .description = "Execute Verify phase: LLM evaluates result data (single-source loop_phases helper)",
            .domain = "loop",
            .category = ::agenticdsl::ToolCategory::Execute,
            .min_layer = ::agenticdsl::LayerProfile::Workflow,
            .approval = ::agenticdsl::ApprovalPolicy{
                .requires_approval_in_plan = false,
                .requires_approval_in_agent = true,
                .requires_approval_in_yolo = false,
                .force_approval_always = false
            },
            .allowed_layers = {::agenticdsl::LayerProfile::Workflow},
            // 输出敏感性（2026-12-10 守卫判据 ①）：本工具经 contextual 注册但**不产流**
            // （不安装 stream_chunk）⇒ 输出不走增量外发面；显式声明 false。
            .sensitive_output = false
        },
        [](const std::unordered_map<std::string, std::string>& args,
           const ::agenticdsl::ToolCallContext& tool_ctx) -> nlohmann::json {
            std::string goal = str_arg(args, "goal");
            if (goal.empty()) {
                return {{"ok", false}, {"success", false},
                        {"error_code", "InvalidParams"},
                        {"error", "Missing 'goal' argument"}};
            }
            if (!tls_parent_provider) {
                return {{"ok", false}, {"success", false},
                        {"error_code", "Unknown"},
                        {"error", "Parent LLM provider not set. Call loop/set_parent_provider first."}};
            }
            nlohmann::json result_data = json_arg(args, "result_data");
            if (result_data.is_null()) {
                result_data = nlohmann::json::object();
            }
            // ADR-0096 D4（run-ledger-subengine-wiring）：ledger 经 ToolCallContext 载体传入。
            const LoopScopeBinding binding = binding_from_tool_context(tool_ctx);
            bool verified = ::hydraforge::pdk::loop_phases::run_verify_phase(
                *tls_parent_provider, goal, result_data, std::stop_token{}, binding.run_ledger);
            return {{"ok", true}, {"success", true},
                    {"error_code", nullptr},
                    {"verified", verified}};
        }
    );
}