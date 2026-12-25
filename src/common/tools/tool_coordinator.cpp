// src/common/tools/tool_coordinator.cpp
// 功能描述：ToolCoordinator 实现 (layer check + approval + audit log + RAII nesting guard)
// 作者：AgenticDSL Phase3 / Sprint 14 C4 ship + Phase 6 W1 escalation triggers
// 最后修改日期：2026-07-15
#include "common/tools/tool_coordinator.h"
#include "agenticdsl/contract/i_stream_redactor.h"  // 2026-12-10: 规则集常量

#include <atomic>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>

#include "agenticdsl/contract/event_builder.h"
#include "agenticdsl/policy/path_policy.h"
#include "agenticdsl/tools/tool_coordinator_seed.h"
#include "agenticdsl/tools/tool_schema_validator.h"
#include "common/policy/dangerous_patterns.h"
#include "common/policy/layer_profile.h"
#include "nlohmann/json.hpp"

namespace agenticdsl {

namespace {

// ──── thread_local nesting state (ADR-0051 §5.5) ─────────────────────────
// 已知限制 (v1): thread_local 变量绑定到 DomainWorkerPool 的 jthread worker
// 线程 (ADR-0020, Sprint 3)。跨线程 cycle (e.g. G1 on Worker A → G3 on Worker B
// → G1 on Worker A) 不可检测。这是 v1 接受限制, 记录在 ADR-0051 §不变量中。
static thread_local int tls_nesting_depth = 0;
static thread_local std::vector<std::string> tls_active_call_stack;

std::string format_call_stack() {
  std::string r;
  for (size_t i = 0; i < tls_active_call_stack.size(); i++) {
    if (i > 0) r += " → ";
    r += tls_active_call_stack[i];
  }
  return r;
}

// ISO 8601 timestamp helper
std::string now_iso8601() {
  auto now = std::chrono::system_clock::now();
  auto time_t_now = std::chrono::system_clock::to_time_t(now);
  std::tm tm_buf{};
  gmtime_r(&time_t_now, &tm_buf);
  std::ostringstream oss;
  oss << std::put_time(&tm_buf, "%Y-%m-%dT%H:%M:%SZ");
  return oss.str();
}

// request_id 生成器 (与 ApprovalHandler 内部生成器一致, 简单递增)
std::string generate_request_id() {
  static std::atomic<std::uint64_t> counter{0};
  auto now = std::chrono::steady_clock::now().time_since_epoch().count();
  return "tc-" + std::to_string(now) + "-" + std::to_string(counter++);
}

// 构建 audit event meta (去重模板)
nlohmann::json audit_meta(const std::string& event,
                           const std::string& request_id,
                           const std::string& tool_name,
                           const std::string& category,
                           const std::string& caller_layer,
                           const std::string& session_id) {
  return {
    {"event", event},
    {"request_id", request_id},
    {"tool_name", tool_name},
    {"category", category},
    {"caller_layer", caller_layer},
    {"session_id", session_id},
    {"timestamp_iso8601", now_iso8601()}
  };
}

// 发射 tool.execution.start / tool.execution.end 生命周期事件
// (ADR-0068 §决策 3: 5 个幻影主题中 2 个由 ToolCoordinator 真实发射)
//
// ADR-0091 §二.7.1 (V5 事件配对): payload 增 `tool_call_id` = provider 给的 `ToolCall.id`。
// ⚠️ 它**不是** `request_id`（下面生成的 `tc-<ts>-<n>`）—— 两者不同源，用 request_id 冒充
// 会让本事件流与 `harness.turn.end` 的 `tool_results[].tool_call_id` 无法互相配对。
// 并行批次下跨调用的**发射顺序**不再是契约，配对只按 tool_call_id（同条 start/end 同值）。
void emit_tool_execution_event(const std::shared_ptr<IInteractionBus>& bus,
                               const std::string& topic,
                               const std::string& tool_name,
                               const std::string& layer,
                               const std::string& request_id,
                               const std::string& session_id,
                               const std::string& tool_call_id,
                               bool ok,
                               std::int64_t duration_ms,
                               const std::optional<std::string>& error_code = std::nullopt,
                               const std::optional<nlohmann::json>& streams = std::nullopt) {
  if (!bus) return;
  nlohmann::json args = {
      {"tool", tool_name},
      {"layer", layer},
      {"ok", ok},
      {"duration_ms", duration_ms}};
  if (error_code) args["error_code"] = *error_code;
  // 2026-12-10（stream-redaction-gate，design D8.1）：流状态摘要（可选）。
  // ⚠️ 与 `ok`/`error_code` 分开表达；无闸口活动时**省略键**（既有载荷不变）。
  if (streams.has_value()) args["stream"] = *streams;
  // 只在调用方给了配对键时写（DSL / loop_agent 路径不提供 ⇒ 键缺席，而非空串）
  if (!tool_call_id.empty()) args["tool_call_id"] = tool_call_id;
  // 2026-12-10（工作项 ①）：`session_id` 与 agent 回路统一 —— **空则省略键**
  // （键缺席 ≠ 空串；与 agent 回路同语义）。
  nlohmann::json meta = {{"request_id", request_id}};
  if (!session_id.empty()) meta["session_id"] = session_id;
  bus->emit(EventBuilder(topic).args(args).meta(meta).build());
}

// ──── ADR-0073 D3: 4 步 pipeline helpers ────────────────────────────────

std::string stage_name(ToolCoordinator::ValidationStage stage) {
  using S = ToolCoordinator::ValidationStage;
  switch (stage) {
    case S::SchemaValidate: return "schema_validate";
    case S::Coercion:       return "coercion";
    case S::RequiredField:  return "required_field";
    case S::BusinessRules:  return "business_rules";
  }
  return "unknown";
}

// schema "type" 值 vs json 实例类型 (与 tool_schema_validator.cpp 同一套语义)
bool json_type_matches(const std::string& expected, const nlohmann::json& v) {
  if (expected == "object") return v.is_object();
  if (expected == "array") return v.is_array();
  if (expected == "string") return v.is_string();
  if (expected == "integer") return v.is_number_integer() || v.is_number_unsigned();
  if (expected == "number") return v.is_number();
  if (expected == "boolean") return v.is_boolean();
  if (expected == "null") return v.is_null();
  return true;  // 未知 type 名称 → 不约束 (schema 作者责任)
}

// args 指纹: std::hash hex (确定性, 仅用于审计关联; 项目无 vendored SHA-256
// 且本 change 禁止引入新外部依赖, 故不实现密码学哈希)
std::string args_fingerprint(const nlohmann::json& args) {
  std::ostringstream oss;
  oss << std::hex << std::hash<std::string>{}(args.dump());
  return oss.str();
}

}  // namespace

// ============================================================================
// 嵌套守卫的跨代际播种（ADR-0091 §二.7.2 末条 / V5 并行工具执行）
// ============================================================================

CoordinatorTlsSeed capture_coordinator_tls_seed() {
  CoordinatorTlsSeed seed;
  seed.nesting_depth = tls_nesting_depth;
  seed.active_call_stack = tls_active_call_stack;
  return seed;
}

void apply_coordinator_tls_seed(const CoordinatorTlsSeed& seed) {
  tls_nesting_depth = seed.nesting_depth;
  tls_active_call_stack = seed.active_call_stack;
}

CoordinatorTlsSeedScope::CoordinatorTlsSeedScope(CoordinatorTlsSeed seed)
    : restore_(capture_coordinator_tls_seed()) {
  apply_coordinator_tls_seed(seed);
}

CoordinatorTlsSeedScope::~CoordinatorTlsSeedScope() {
  apply_coordinator_tls_seed(restore_);
}

// ============================================================================
// ToolCoordinatorNestingGuard 实现 (ADR-0051 §Decision 5)
// ============================================================================

ToolCoordinatorNestingGuard::ToolCoordinatorNestingGuard(
    const std::string& tool_name,
    const std::shared_ptr<IInteractionBus>& bus)
    : name_(tool_name) {
  // ----- cycle check FIRST (more specific than depth, per ADR-0051 §Decision 6) -----
  auto it = std::find(tls_active_call_stack.begin(),
                      tls_active_call_stack.end(), name_);
  if (it != tls_active_call_stack.end()) {
    if (bus) {
      nlohmann::json payload;
      nlohmann::json stack = nlohmann::json::array();
      for (auto& s : tls_active_call_stack) stack.push_back(s);
      payload["call_stack"] = stack;
      payload["caller"] = *it;
      payload["callee"] = name_;
      payload["thread_id"] =
          std::hash<std::thread::id>{}(std::this_thread::get_id());
      payload["nesting_depth"] = tls_nesting_depth;
      payload["timestamp"] = now_iso8601();
      bus->emit(agenticdsl::EventBuilder("tool.coordinator.cycle_detected")
          .args(nlohmann::json{
              {"caller", *it},
              {"callee", name_},
              {"nesting_depth", tls_nesting_depth}
          })
          .meta(nlohmann::json{
              {"call_stack", std::move(stack)},
              {"thread_id", std::hash<std::thread::id>{}(std::this_thread::get_id())},
              {"timestamp", now_iso8601()}
          })
          .build());
    }
    throw std::runtime_error(
        "ToolCoordinator cycle detected: " + name_ +
        " already in call_stack | stack: " + format_call_stack());
  }

  // ----- depth check -----
  if (tls_nesting_depth >= 2) {
    throw std::runtime_error(
        "ToolCoordinator nesting depth > 2 (depth=" +
        std::to_string(tls_nesting_depth + 1) + "): " + name_ +
        " | call_stack: " + format_call_stack());
  }

  // ----- push state (检查通过后才修改) -----
  tls_nesting_depth++;
  tls_active_call_stack.push_back(name_);
}

ToolCoordinatorNestingGuard::~ToolCoordinatorNestingGuard() {
  // 清理: 从 call stack 弹出, 递减深度
  if (!tls_active_call_stack.empty() &&
      tls_active_call_stack.back() == name_) {
    tls_active_call_stack.pop_back();
  }
  if (tls_nesting_depth > 0) tls_nesting_depth--;
}

// Helper to convert ToolMetadata to JSON string for ToolPreview.metadata_json
std::string ToolCoordinator::metadata_to_json(const ToolMetadata& meta) {
  nlohmann::json j;
  j["name"] = meta.name;
  j["category"] = static_cast<int>(meta.category);
  j["min_layer"] = static_cast<int>(meta.min_layer);
  nlohmann::json layers = nlohmann::json::array();
  for (auto& l : meta.allowed_layers) layers.push_back(static_cast<int>(l));
  j["allowed_layers"] = layers;
  j["cost_estimate"] = meta.cost_estimate;
  j["timeout_ms"] = meta.timeout_ms;
  j["approval"]["requires_approval_in_plan"] = meta.approval.requires_approval_in_plan;
  j["approval"]["requires_approval_in_agent"] = meta.approval.requires_approval_in_agent;
  j["approval"]["requires_approval_in_yolo"] = meta.approval.requires_approval_in_yolo;
  return j.dump();
}

ToolCoordinator::ToolCoordinator(IToolRegistry& registry,
                                 std::shared_ptr<IExecutionPolicy> policy,
                                 ApprovalCallback callback,
                                 std::shared_ptr<IInteractionBus> bus,
                                 int default_timeout_ms)
    : registry_(registry),
      policy_(std::move(policy)),
      approval_handler_(std::make_unique<ApprovalHandler>(
          policy_, std::move(callback), default_timeout_ms)),
      bus_(std::move(bus)) {}

// ============================================================================
// ADR-0073 D3: 4 步 sanitization pipeline 实现
// ============================================================================
//
// 与 plan 原文的偏差 (Batch 2 实施时确认的项目实际):
//  - ValidationMode 实际为 Strict/Warn/Ignore (非 Strict/Coerce/Off):
//    Strict = 类型不匹配即拒绝; Warn = 自动类型转换并 stderr 警告; Ignore = 跳过.
//  - ToolCategory 无 Dangerous 枚举值 → 业务规则锚定 ToolCategory::Execute
//    (shell/exec 类工具的自然分类).
//  - meta.input_schema 为 std::optional<nlohmann::json>, has_value()==false
//    表示 V2 legacy 工具: 跳过 step 1-3, step 4 业务规则仍然生效.
//  - ErrorCode::InvalidParams 为本 change 新增枚举值 (JSON-RPC -32602).

ErrorCode ToolCoordinator::map_stage_to_error(ValidationStage stage) {
  // 4 步全部映射到 InvalidParams 语义 (JSON-RPC -32602)
  (void)stage;
  return ErrorCode::InvalidParams;
}

int ToolCoordinator::map_to_jsonrpc(ErrorCode code) {
  switch (code) {
    case ErrorCode::InvalidParams: return -32602;
    case ErrorCode::Unknown:
    default:                       return -32603;
  }
}

bool ToolCoordinator::check_type(const nlohmann::json& schema,
                                 const std::string& key,
                                 const nlohmann::json& val) {
  if (!schema.is_object()) return true;
  auto props_it = schema.find("properties");
  if (props_it == schema.end() || !props_it->is_object()) return true;
  auto field_it = props_it->find(key);
  if (field_it == props_it->end() || !field_it->is_object()) return true;
  auto type_it = field_it->find("type");
  if (type_it == field_it->end()) return true;
  if (type_it->is_string()) {
    return json_type_matches(type_it->get<std::string>(), val);
  }
  if (type_it->is_array()) {
    for (const auto& t : *type_it) {
      if (t.is_string() && json_type_matches(t.get<std::string>(), val)) return true;
    }
    return false;
  }
  return true;
}

std::vector<std::string> ToolCoordinator::get_required_fields(
    const nlohmann::json& schema) {
  std::vector<std::string> out;
  if (!schema.is_object()) return out;
  auto it = schema.find("required");
  if (it == schema.end() || !it->is_array()) return out;
  for (const auto& f : *it) {
    if (f.is_string()) out.push_back(f.get<std::string>());
  }
  return out;
}

ToolCoordinator::CoerceResult ToolCoordinator::coerce_args(const nlohmann::json& schema,
                                                        const nlohmann::json& args) {
  CoerceResult out;
  out.coerced = args;
  if (!schema.is_object()) return out;
  auto props_it = schema.find("properties");
  if (props_it == schema.end() || !props_it->is_object()) return out;
  for (auto& [key, val] : out.coerced.items()) {
    auto field_it = props_it->find(key);
    if (field_it == props_it->end() || !field_it->is_object()) continue;
    auto type_it = field_it->find("type");
    if (type_it == field_it->end() || !type_it->is_string()) continue;
    const std::string expected = type_it->get<std::string>();
    if (!val.is_string()) continue;  // 仅从 string 源做转换 (map 入参全为 string)
    const std::string s = val.get<std::string>();
    try {
      if (expected == "integer") {
        size_t pos = 0;
        long long v = std::stoll(s, &pos);
        if (pos == s.size()) val = v;
        else out.failures.push_back({key, s, expected});
      } else if (expected == "number") {
        size_t pos = 0;
        double v = std::stod(s, &pos);
        if (pos == s.size()) val = v;
        else out.failures.push_back({key, s, expected});
      } else if (expected == "boolean") {
        if (s == "true") val = true;
        else if (s == "false") val = false;
        else out.failures.push_back({key, s, expected});
      }
    } catch (const std::exception&) {
      out.failures.push_back({key, s, expected});
    }
  }
  return out;
}

void ToolCoordinator::emit_audit_denied(ValidationStage stage,
                                        const std::string& tool_name,
                                        const std::string& reason,
                                        const ToolCallContext& ctx) {
  if (!bus_) return;
  const std::string request_id = generate_request_id();
  nlohmann::json meta = audit_meta(
      "tool.audit.denied", request_id, tool_name,
      "validation", "coordinator", ctx.session_id);
  if (!ctx.trace_id.empty()) meta["trace_id"] = ctx.trace_id;
  bus_->emit(EventBuilder("tool.audit.denied",
      ToolResult::error(map_stage_to_error(stage), reason, std::move(meta)))
      .args(nlohmann::json{
          {"tool", tool_name},
          {"reason", reason},
          {"validation_stage", stage_name(stage)}})
      .build());
}

namespace {

/// #35 / ADR-0091 §二.2.4：`tool.execution.end` 的**唯一发射点**。
///
/// 背景：`execute()` 有 13 处 return，其中 11 处（校验拒绝 / 审批拒绝 / 层拒绝 / 异常）在
/// `tool.execution.start` 之后直接返回，**不发 end** ⇒ 审计链断裂、模型侧看不到「这次调用怎么结束的」。
/// 用 RAII 守卫而不是在每处 return 前手写发射：退出路径（含异常与新增分支）**天然全覆盖**，
/// 且不会漏改。
///
/// 约定：构造即开始计时；正常结束调 `mark_end(ok, error_code)`（守卫置 done，dtor 不再发）；
/// 任何提前返回 ⇒ dtor 以 `ok=false, error_code="Unknown"` 补发（ADR-0023 v1.1：
/// 失败事件不固定 `tool.error`/`nullopt`；具体码由 finish() 在返回前传入）。
class ExecutionEndGuard {
 public:
  ExecutionEndGuard(std::shared_ptr<IInteractionBus> bus, std::string tool_name,
                    std::string caller_layer, std::string request_id,
                    std::string session_id, std::string tool_call_id,
                    const StreamGateCounters* streams = nullptr)
      : bus_(std::move(bus)),
        tool_name_(std::move(tool_name)),
        caller_layer_(std::move(caller_layer)),
        request_id_(std::move(request_id)),
        session_id_(std::move(session_id)),
        tool_call_id_(std::move(tool_call_id)),
        streams_(streams),
        start_(std::chrono::steady_clock::now()) {}

  ~ExecutionEndGuard() {
    if (done_) return;
    emit_(false, std::string("Unknown"));
  }

  void mark_end(bool ok, std::optional<std::string> error_code) {
    if (done_) return;
    done_ = true;
    emit_(ok, ok ? std::nullopt : (error_code ? error_code : std::optional<std::string>("Unknown")));
  }

 private:
  void emit_(bool ok, std::optional<std::string> error_code) {
    const auto duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - start_)
                                 .count();
    // 2026-12-10（stream-redaction-gate，design D8.1）：把流状态摘要交给统一发射 helper。
    // 省略条件：无闸口活动（offered == 0 && !suppressed）⇒ 不加键（既有载荷不变）。
    std::optional<nlohmann::json> streams;
    if (streams_ != nullptr && (streams_->offered.load() > 0 || streams_->suppressed.load())) {
      streams = nlohmann::json{{"emitted", streams_->emitted.load()},
                               {"rejected", streams_->rejected.load()},
                               {"suppressed", streams_->suppressed.load()},
                               {"ruleset", agenticdsl::kStreamRulesetMinimalCredential}};
    }
    emit_tool_execution_event(bus_, "tool.execution.end", tool_name_, caller_layer_,
                              request_id_, session_id_, tool_call_id_, ok,
                              static_cast<std::int64_t>(duration_ms), error_code, streams);
  }

  std::shared_ptr<IInteractionBus> bus_;
  std::string tool_name_;
  std::string caller_layer_;
  std::string request_id_;
  std::string session_id_;
  /// ADR-0091 §二.7.1：与 start 事件同值的配对键（provider 的 `ToolCall.id`）。
  std::string tool_call_id_;
  const StreamGateCounters* streams_;  // 可空
  std::chrono::steady_clock::time_point start_;
  bool done_ = false;
};

}  // namespace

ToolResult ToolCoordinator::execute(
    const ToolMetadata& meta,
    const ToolCallContext& ctx,
    const std::unordered_map<std::string, std::string>& args,
    std::stop_token token) {
  const std::string tool_name = meta.name;

  // Step 0: RAII nesting guard (ADR-0051 §Decision 5)
  //         检测 depth>2 / cycle → HARD KILL (throw)
  ToolCoordinatorNestingGuard nesting_guard(tool_name, bus_);

  // Phase B Step 3: 收到取消请求时提前返回并发射 audit denied 事件
  // ADR-0072 D4.2（change 2026-12-12-adr0072-post-hook-stream-impl）：
  //   ① 错误码 `Cancelled`（不再用 `PermissionDenied` 冒充）；
  //   ② `tool.execution.start` / `end` **成对发射**（ADR-0091 §二.2.4「每个调用都有终态事件」）。
  // ⚠️ 本路径的 `start` 在 pre-hooks **之前**发射，args 为**原始值**（未生效）——
  //    取消意味着不进入处理；该例外已写入 ADR-0069 §5 的订正注记。
  if (token.stop_requested()) {
    const std::string cancel_request_id = generate_request_id();
    emit_tool_execution_event(bus_, "tool.execution.start", tool_name,
                              ctx.caller_layer, cancel_request_id, ctx.session_id,
                              ctx.tool_call_id, /*ok=*/true, 0);
    if (bus_) {
      nlohmann::json denied_meta = audit_meta(
          "tool.audit.denied", cancel_request_id, tool_name,
          to_string(meta.category), ctx.caller_layer, ctx.session_id);
      bus_->emit(EventBuilder("tool.audit.denied",
          ToolResult::error(ErrorCode::Cancelled, "cancelled", std::move(denied_meta)))
          .args(nlohmann::json{{"tool", tool_name}, {"reason", "cancelled"}})
          .build());
    }
    emit_tool_execution_event(bus_, "tool.execution.end", tool_name,
                              ctx.caller_layer, cancel_request_id, ctx.session_id,
                              ctx.tool_call_id, /*ok=*/false, 0,
                              std::optional<std::string>("Cancelled"));
    return ToolResult::error(ErrorCode::Cancelled, "cancelled");
  }

  const std::string request_id = generate_request_id();
  const auto start = std::chrono::steady_clock::now();

  const std::string cat_str = to_string(meta.category);

  std::unordered_map<std::string, std::string> effective_args = args;
  std::vector<std::string> hook_warnings;

  // ===== Step A: pre-hooks (ADR-0069) =====
  if (hook_registry_) {
    PreHookResult pre = hook_registry_->apply_pre_hooks(
        meta, ctx, effective_args, hook_warnings);

    if (pre.action == PreHookResult::Deny) {
      if (bus_) {
        nlohmann::json denied_meta = audit_meta(
            "tool.audit.denied", request_id, tool_name,
            cat_str, ctx.caller_layer, ctx.session_id);
        denied_meta["reason"] = pre.deny_reason;
        if (!hook_warnings.empty()) denied_meta["hook_warnings"] = hook_warnings;
        bus_->emit(EventBuilder("tool.audit.denied",
            ToolResult::error(ErrorCode::PermissionDenied,
                pre.deny_reason, std::move(denied_meta)))
            .build());
      }
      return ToolResult::error(ErrorCode::PermissionDenied, pre.deny_reason);
    }

    if (pre.action == PreHookResult::ModifyArgs) {
      effective_args = std::move(pre.modified_args);
    }
  }

  // 发射 tool.execution.start (ADR-0068 §决策 3) + 建立 end 守卫。
  //
  // ⚠️ 位置：**在 4 步校验之前**（2026-11-30 调整）。ADR-0091 §二.2.4 的契约是
  //   「**每个**工具调用都有终态事件 `tool.execution.end`」（未知/非法参数也要发），
  //   而 §五 V9 明确要求「1 成功 + 1 未知 + 1 非法参数 ⇒ 3 条 end 全发」。
  //   校验拒绝的调用也是「定论调用」⇒ 必须 start+end 成对出现（此前只发 tool.audit.denied，
  //   在 V9 的判据下会少一条 end）。
  //   语义因此明确为「start = 本次调用已被受理进入处理」，不是「即将调用工具」。
  emit_tool_execution_event(bus_, "tool.execution.start", tool_name,
                            ctx.caller_layer, request_id, ctx.session_id,
                            ctx.tool_call_id, true, 0);
  // #35：`tool.execution.end` 的唯一发射点 —— 从此起**任何**退出路径（校验/layer/审批拒绝、
  // 工具抛异常、正常返回）都保证有 end，且与上面的 start 严格配对。
  ExecutionEndGuard end_guard(bus_, tool_name, ctx.caller_layer, request_id,
                              ctx.session_id, ctx.tool_call_id, ctx.stream_counters.get());

  // ADR-0023 v1.1：失败返回前归一化错误信封，并让 tool.execution.end 携带具体 wire code
  // （不再固定 nullopt；提前返回 / 校验拒绝 / 审批拒绝 / 工具失败全覆盖）。
  auto finish = [&](ToolResult result) -> ToolResult {
    agenticdsl::detail::ensure_error_envelope(result);
    std::optional<std::string> wire;
    if (!result.ok) {
      wire = agenticdsl::detail::json_nonempty_string(result.meta, "error_code");
      if (!wire.has_value()) wire = std::string("Unknown");
    }
    end_guard.mark_end(result.ok, wire);
    return result;
  };

  // ===== ADR-0073 D3: 4 步 sanitization pipeline =====
  // 插入点: pre-hooks 之后、start 之后（拒绝对也会 start+end，见上）。
  // V2 legacy (input_schema 无值): 跳过 step 1-3, step 4 业务规则仍然生效.
  {
    nlohmann::json args_json = nlohmann::json::object();
    for (const auto& [k, v] : effective_args) args_json[k] = v;

    if (meta.input_schema.has_value()) {
      const nlohmann::json& schema = *meta.input_schema;

      // Step 1: SchemaValidate — 结构级校验.
      // 延后类包含 "value not in enum" 让 Warn 模式 coercion 后重试 enum 校验
      nlohmann::json deferred = nlohmann::json::array();
      {
        tools::ToolSchemaValidator validator(schema.dump());
        auto vr = validator.validate(args_json);
        if (!vr.ok) {
          nlohmann::json fatal = nlohmann::json::array();
          for (const auto& err : vr.errors) {
            const std::string msg = err.value("message", "");
            if (msg.rfind("type mismatch", 0) == 0 ||
                msg == "required field missing" ||
                msg == "value not in enum") {
              deferred.push_back(err);
            } else {
              fatal.push_back(err);
            }
          }
          if (!fatal.empty()) {
            nlohmann::json m;
            m["validation_stage"] = stage_name(ValidationStage::SchemaValidate);
            m["errors"] = std::move(fatal);
            emit_audit_denied(ValidationStage::SchemaValidate, tool_name,
                              "schema validation failed", ctx);
            return finish(ToolResult::error(ErrorCode::InvalidParams,
                                            "schema validation failed for tool: " + tool_name,
                                            std::move(m)));
          }
        }
      }

      // Step 2: Coercion — Strict 拒绝类型不匹配 / Warn 自动转换 / Ignore 跳过
      if (meta.validation_mode == ToolMetadata::ValidationMode::Strict) {
        for (auto& [key, val] : args_json.items()) {
          if (!check_type(schema, key, val)) {
            nlohmann::json m;
            m["validation_stage"] = stage_name(ValidationStage::Coercion);
            m["field_path"] = key;
            emit_audit_denied(ValidationStage::Coercion, tool_name,
                              "strict type check failed on field: " + key, ctx);
            return finish(ToolResult::error(ErrorCode::InvalidParams,
                                            "type mismatch on field '" + key + "' for tool: " + tool_name,
                                            std::move(m)));
          }
        }
      } else if (meta.validation_mode == ToolMetadata::ValidationMode::Warn) {
        CoerceResult cr = coerce_args(schema, args_json);
        if (!cr.failures.empty()) {
          nlohmann::json failures_arr = nlohmann::json::array();
          for (const auto& f : cr.failures) {
            std::fprintf(stderr,
                "[ToolCoordinator] coercion failed for field '%s': cannot convert \"%s\" to %s (tool='%s')\n",
                f.field_path.c_str(), f.original_value.c_str(),
                f.target_type.c_str(), tool_name.c_str());
            failures_arr.push_back({
                {"field_path", f.field_path},
                {"target_type", f.target_type}});
          }
          nlohmann::json m;
          m["validation_stage"] = stage_name(ValidationStage::Coercion);
          m["reason"] = "coercion_failed";
          m["failures"] = std::move(failures_arr);
          emit_audit_denied(ValidationStage::Coercion, tool_name,
                            "coercion_failed", ctx);
          return finish(ToolResult::error(ErrorCode::InvalidParams,
                                          "coercion failed for tool: " + tool_name,
                                          std::move(m)));
        }
        if (cr.coerced != args_json) {
          std::fprintf(stderr,
              "[tool_coordinator] Warn mode: coerced args for tool '%s'\n",
              tool_name.c_str());
          args_json = std::move(cr.coerced);
        }
        // P1#3 fix: coercion 后重跑 schema 校验,避免 strict 模式误杀合法 enum
        if (!deferred.empty()) {
          tools::ToolSchemaValidator validator(schema.dump());
          auto post_vr = validator.validate(args_json);
          if (!post_vr.ok) {
            nlohmann::json m;
            m["validation_stage"] = stage_name(ValidationStage::SchemaValidate);
            m["post_coercion"] = true;
            m["errors"] = std::move(post_vr.errors);
            emit_audit_denied(ValidationStage::SchemaValidate, tool_name,
                              "schema validation failed after coercion", ctx);
            return finish(ToolResult::error(ErrorCode::InvalidParams,
                                            "schema validation failed after coercion for tool: " + tool_name,
                                            std::move(m)));
          }
        }
      }
      // Ignore: 跳过 step 2 (deferred 仍然有效,后续 step 3 required + step 4 business rules 继续跑)

      // Step 3: RequiredField — schema.required[] 全部存在
      for (const auto& field : get_required_fields(schema)) {
        if (!args_json.contains(field)) {
          nlohmann::json m;
          m["validation_stage"] = stage_name(ValidationStage::RequiredField);
          m["field_path"] = field;
          emit_audit_denied(ValidationStage::RequiredField, tool_name,
                            "required field missing: " + field, ctx);
          return finish(ToolResult::error(ErrorCode::InvalidParams,
                                          "required field '" + field + "' missing for tool: " + tool_name,
                                          std::move(m)));
        }
      }
    }

    // Step 4: BusinessRules — Execute 类工具强制危险模式 + 路径策略检查
    // (锚定 Execute: ToolCategory 无 Dangerous 枚举值, 见上方偏差说明)
    if (meta.category == ToolCategory::Execute) {
      if (meta.input_schema.has_value() &&
          meta.input_schema->contains("properties") &&
          (*meta.input_schema)["properties"].contains("path") &&
          args_json.contains("path") && args_json["path"].is_string()) {
        PathPolicy path_policy;
        auto check = path_policy.check(args_json["path"].get<std::string>());
        if (!check.allowed) {
          nlohmann::json m;
          m["validation_stage"] = stage_name(ValidationStage::BusinessRules);
          m["reason"] = "path_policy_violation";
          m["args_hash"] = args_fingerprint(args_json);
          emit_audit_denied(ValidationStage::BusinessRules, tool_name,
                            "path policy violation: " + check.reason, ctx);
          return finish(ToolResult::error(ErrorCode::InvalidParams,
                                          "path policy violation for tool: " + tool_name,
                                          std::move(m)));
        }
      }
      if (auto dangerous_cmd = policy::DangerousPatterns::find_dangerous_command(args_json)) {
        nlohmann::json m;
        m["validation_stage"] = stage_name(ValidationStage::BusinessRules);
        m["reason"] = "dangerous_pattern_detected";
        m["matched_pattern"] = policy::DangerousPatterns::first_match(*dangerous_cmd);
        m["args_hash"] = args_fingerprint(args_json);
        // 不记录 raw cmd (defense-in-depth, 审计日志不落敏感命令)
        emit_audit_denied(ValidationStage::BusinessRules, tool_name,
                          "dangerous pattern detected: " +
                              policy::DangerousPatterns::first_match(*dangerous_cmd),
                          ctx);
        return finish(ToolResult::error(ErrorCode::InvalidParams,
                                        "dangerous pattern detected for tool: " + tool_name,
                                        std::move(m)));
      }
    }

    // 校验通过: 将 (可能被 Warn 模式转换过的) args 写回 string map
    for (auto& [k, v] : args_json.items()) {
      effective_args[k] = v.is_string() ? v.get<std::string>() : v.dump();
    }
  }

  // ===== Step 1: Layer check (ADR-0004 §8 矩阵 via layer_profile.h) =====
  try {
    LayerProfile caller_layer = parse_layer(ctx.caller_layer);
    if (!check_layer_permission(caller_layer, meta.category)) {
      if (bus_) {
        // ADR-0068 §决策 7: operation-result event (ok=false + PermissionDenied) 通过 EventBuilder
        // (promote-event-builder-fulltoolresult-support 2026-08-03 V2 扩展)
        bus_->emit(EventBuilder("tool.audit.denied",
            ToolResult::error(ErrorCode::PermissionDenied,
                "Layer '" + ctx.caller_layer + "' cannot call category '" +
                    cat_str + "'",
                audit_meta("tool.audit.denied", request_id, tool_name,
                           cat_str, ctx.caller_layer, ctx.session_id)))
            .build());
      }
      return finish(ToolResult::error(
          ErrorCode::PermissionDenied,
          "Layer permission denied: '" + ctx.caller_layer +
              "' cannot call category '" + cat_str + "'"));
    }
  } catch (const std::invalid_argument& e) {
    return finish(ToolResult::error(ErrorCode::Unknown, e.what()));
  }

  // ===== Step 2: Approval check (委托 ApprovalHandler) =====
  // 审批人必须看到真实参数（ADR-AF-006-U2 / issue #28）: effective_args 已含 pre-hook
  // 修改与 coercion 后的值。审计日志仍走 args_hash / 参数键，不落 raw args。
  nlohmann::json preview_args = nlohmann::json::object();
  for (const auto& [k, v] : effective_args) preview_args[k] = v;
  const std::string args_json_str = preview_args.dump();
  ToolPreview preview;
  preview.command_line =
      effective_args.empty() ? meta.name : meta.name + " " + args_json_str;
  preview.arguments_json = args_json_str;
  preview.risk_summary = "Tool category: " + cat_str;
  preview.metadata_json = metadata_to_json(meta);  // C6: Attach metadata JSON for TUI approval display

  // ADR-0098 D2：审批结论以结构化 outcome 为准（approved ⇒ 放行）。
  if (approval_handler_->process_request(meta, ctx, preview) != ApprovalOutcome::approved) {
    if (bus_) {
      bus_->emit(EventBuilder("tool.audit.denied",
          ToolResult::error(ErrorCode::PermissionDenied,
              "Approval denied by policy",
              audit_meta("tool.audit.denied", request_id, tool_name,
                         cat_str, ctx.caller_layer, ctx.session_id)))
          .build());
    }
    return finish(ToolResult::error(ErrorCode::PermissionDenied,
                                    "Approval denied by policy for tool: " + meta.name));
  }

  // ===== Step 3: emit tool.audit.invoked =====
  if (bus_) {
    nlohmann::json invoked_meta = audit_meta(
        "tool.audit.invoked", request_id, tool_name,
        cat_str, ctx.caller_layer, ctx.session_id);
    invoked_meta["args_keys_count"] = std::to_string(effective_args.size());
    bus_->emit(agenticdsl::EventBuilder("tool.audit.invoked")
        .args(nlohmann::json{
            {"tool_name", tool_name},
            {"category", cat_str}
        })
        .meta(std::move(invoked_meta))
        .build());
  }

  // ===== Step 4: 实际调用 registry (返回 nlohmann::json) =====
  // 2026-12-09（change tool-execution-update-streaming）：工具执行中的增量 → `tool.execution.update`，
  // 由**与 start/end 同源**的执行侧单点发射。调用方可能已经给了 stream_chunk
  // （DSL `stream: true` 的 sink）⇒ 这里**包裹**它而不是覆盖。
  ToolCallContext effective_ctx = ctx;
  if (bus_) {
    auto outer = ctx.stream_chunk;
    auto seq = std::make_shared<std::uint64_t>(0);
    std::shared_ptr<IInteractionBus> bus = bus_;
    const std::string tool_call_id = ctx.tool_call_id;
    const std::string session_id = ctx.session_id;
    effective_ctx.stream_chunk = [bus, tool_name, request_id, session_id, tool_call_id, seq,
                                  outer = std::move(outer)](std::string chunk) {
      nlohmann::json args = {
          {"tool", tool_name},
          {"chunk", chunk},
          {"seq", (*seq)++}};
      // 配对键与 start/end 同口径：空 ⇒ 键缺席（DSL / loop_agent 路径）
      if (!tool_call_id.empty()) args["tool_call_id"] = tool_call_id;
      bus->emit(EventBuilder("tool.execution.update")
                    .args(std::move(args))
                    .meta(nlohmann::json{{"request_id", request_id},
                                         {"session_id", session_id}})
                    .build());
      if (outer) outer(std::move(chunk));
    };
  }
  nlohmann::json raw_result =
      registry_.call_tool_with_context(meta.name, effective_args, effective_ctx);

  // 将 json 结果转换为 ToolResult 信封
  // ToolRegistry 约定: error 时返回 {"error": "..."}
  // SecureToolRegistry 约定: error 时返回 {"success": false, ...}
  // ADR-0023 v1.1 D2/D3：lossless wire code 优先（meta.error_code > error_code >
  // error.code > data.error_code），不得把结构化码洗成 Unknown。
  ToolResult result;
  if (agenticdsl::detail::raw_json_is_failure(raw_result)) {
    const auto extracted = agenticdsl::detail::extract_error_fields(raw_result);
    agenticdsl::detail::apply_extracted_error(result, extracted);
    if (result.meta.value("error_message", std::string{}).empty()) {
      result.meta["error_message"] =
          extracted.message.empty() ? "Unknown error" : extracted.message;
    }
  } else {
    result = ToolResult::success(std::move(raw_result));
    agenticdsl::detail::ensure_error_envelope(result);
  }

  // ===== Step E: post-hooks (ADR-0069) =====
  if (hook_registry_) {
    result = hook_registry_->apply_post_hooks(
        meta, ctx, std::move(result), hook_warnings);

    if (!result.ok) {
      if (bus_) {
        nlohmann::json denied_meta = audit_meta(
            "tool.audit.denied", request_id, tool_name,
            cat_str, ctx.caller_layer, ctx.session_id);
        std::string reason = result.meta.contains("error_message")
            ? result.meta["error_message"].get<std::string>()
            : "post-hook fail-closed";
        denied_meta["reason"] = reason;
        if (!hook_warnings.empty()) denied_meta["hook_warnings"] = hook_warnings;
        ToolResult denied = ToolResult::error(
            result.error_code.value_or(ErrorCode::Unknown), reason, std::move(denied_meta));
        if (auto wire = agenticdsl::detail::json_nonempty_string(result.meta, "error_code")) {
          denied.meta["error_code"] = *wire;
          denied.error_code = agenticdsl::detail::string_to_error_code(*wire);
        }
        bus_->emit(EventBuilder("tool.audit.denied", std::move(denied)).build());
      }
      return finish(std::move(result));
    }
  }

  agenticdsl::detail::ensure_error_envelope(result);

  // ===== Step 5: emit tool.audit.completed =====
  const auto end = std::chrono::steady_clock::now();
  const auto duration_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();

  if (bus_) {
    nlohmann::json completed_meta = audit_meta(
        "tool.audit.completed", request_id, tool_name,
        cat_str, ctx.caller_layer, ctx.session_id);
    completed_meta["duration_ms"] = std::to_string(duration_ms);
    completed_meta["ok"] = result.ok ? "true" : "false";
    std::string wire_code;
    if (!result.ok) {
      wire_code = agenticdsl::detail::json_nonempty_string(result.meta, "error_code")
                      .value_or("Unknown");
    }
    completed_meta["error_code"] = wire_code;
    if (!hook_warnings.empty()) completed_meta["hook_warnings"] = hook_warnings;
    bus_->emit(agenticdsl::EventBuilder("tool.audit.completed")
        .args(nlohmann::json{
            {"tool_name", tool_name},
            {"category", cat_str},
            {"ok", result.ok ? std::string{"true"} : std::string{"false"}},
            {"duration_ms", std::to_string(duration_ms)},
            {"error_code", wire_code}
        })
        .meta(std::move(completed_meta))
        .build());
  }

  // 发射 tool.execution.end（唯一发射点 = end_guard；见守卫注释）
  return finish(std::move(result));
}

}  // namespace agenticdsl