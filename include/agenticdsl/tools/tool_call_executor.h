// include/agenticdsl/tools/tool_call_executor.h
// 原生工具调用的执行回路（ADR-0091 §二.2 / §二.3 / §二.4；harness turn 体的「工具执行」段）。
//
// 职责：把模型返回的 `tool_calls` 按**调用顺序**执行，产出：
//   1. 每个调用的 `ToolResult`（未知工具 / 抛异常都变成失败结果，**不向外抛**）；
//   2. `role:"tool"` 的回填消息（顺序 = 调用顺序，携带 tool_call_id）；
//   3. 可选：`tool.execution.start` / `tool.execution.end` 事件（**失败也发 end**）。
//
// 并行（ADR-0091 §二.3 / §五 V5，2026-12-03 落地）：同一批次里的多个调用默认在多个
// worker 线程上**并行**执行，但**回填顺序恒等于调用顺序**（每调用一个结果槽位，
// 与完成先后无关）。宿主的工具实现若共享可变状态 ⇒ 末尾参数 `parallel=false` 退回串行。
//
// 不做的事（刻意留给上层）：
//  - 参数 schema 校验的执行点归 ADR-0073 D3 / ToolCoordinator（本层只负责把执行结果
//    变成可回给模型的错误）；
//  - 「一次重试」的决策在 harness：本层只保证失败可诊断、可回填；
//  - hook 回调的**并发契约**：并行批次里 hook 会被并发调用 ⇒ 契约见
//    **ADR-0091 §二.7.2 H1–H7**（可重入 / 查找只读 / 卸载前置条件 / 共享状态自负责 /
//    顺序非契约），**不再**是「待定」。
#pragma once

#include "agenticdsl/contract/event_builder.h"
#include "agenticdsl/contract/iinteraction_bus.h"
#include "agenticdsl/contract/i_stream_redactor.h"  // 2026-12-10: 闸口常量 + 计数结构
#include "agenticdsl/contract/itool_registry.h"
#include "agenticdsl/contract/tool_approval.h"   // ToolApprovalGate（1.4b3）
#include "agenticdsl/tools/tool_execution_backend.h"   // 可替换执行后端（#34 接线点）
#include "agenticdsl/tools/tool_coordinator_seed.h"   // 嵌套守卫跨代际播种（ADR-0091 §二.7.2 / V5）
#include "agenticdsl/tools/tool_output_truncation.h"   // 输出截断契约（ADR-0091 §二.2.5 / #39）
#include "agenticdsl/tools/tool_chain.h"   // 链 ID 传播 + 嵌套用量累加（#37/#38）
#include "agenticdsl/tools/tool_specs.h"   // ChatMessage 经 llm_types 引入
#include "core/types/tool_result.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace agenticdsl {

struct ToolExecutionOutcome {
  ToolCall call;
  ToolResult result;
  bool ok() const { return result.ok; }
};

struct ToolExecutionBatch {
  std::vector<ToolExecutionOutcome> outcomes;
  /// 与 outcomes 一一对应的 `role:"tool"` 回填消息（顺序 = 调用顺序）。
  std::vector<ChatMessage> tool_messages;

  bool all_ok() const {
    for (const auto& o : outcomes) {
      if (!o.ok()) return false;
    }
    return true;
  }
};

/// ADR-0091 §二.7.3：执行回路的**协议标注**（值域二选一，**不得混用**）。
///
/// - `kNativeToolCall` ⇒ 原生 function calling 协议（provider 的 `tools` / `tool_calls`）。
/// - `kFreeText`       ⇒ 自由文本 fallback 协议（能力表判定 provider 不支持时）。
/// - `kUnset`          ⇒ **不适用**（默认）⇒ 结果**不带** `protocol` 键。
///   回路之外产生的 `ToolResult`（DSL / `loop_agent` 路径）走这个口径 ——
///   消费者 MUST 把**键缺席**读作「不适用」，**不是** native（ADR-0091 §二.7.3）。
enum class ToolCallProtocol {
  kUnset = 0,
  kNativeToolCall,
  kFreeText,
};

/// 标注键名（ADR-0091 §二.7.3：`ToolResult.meta["protocol"]`）。
inline constexpr const char* kToolProtocolKey = "protocol";

/// 标注取值（`kUnset` ⇒ 空串 = 不打标）。
inline const char* tool_call_protocol_value(ToolCallProtocol protocol) {
  switch (protocol) {
    case ToolCallProtocol::kNativeToolCall:
      return "native_tool_call";
    case ToolCallProtocol::kFreeText:
      return "free_text";
    case ToolCallProtocol::kUnset:
      break;
  }
  return "";
}

namespace detail {
inline void emit_tool_event(IInteractionBus* bus, const std::string& topic,
                            const std::string& session_id, const std::string& tool,
                            const std::string& tool_call_id, bool ok,
                            std::uint64_t duration_ms,
                            const std::optional<std::string>& error_code,
                            const ToolMetadata* annotations = nullptr,
                            const StreamGateCounters* streams = nullptr) {
  if (bus == nullptr) return;
  nlohmann::json args{{"tool", tool}, {"ok", ok}, {"duration_ms", duration_ms}};
  if (error_code.has_value()) {
    args["error_code"] = *error_code;  // ADR-0023 v1.1：事件携带具体 wire code（字符串）
  }
  // 2026-12-10（change 2026-12-10-tool-event-payload-unification，工作项 ①）：
  // `session_id` 的**唯一位置 = meta**（ADR-0068 §决策 4 的字面口径）—— agent 回路此前放在
  // args，与该决策**不一致**（ADR-0068 附录 A 登记为「归一前的已知偏差」）。
  // 缺省语义：**空则省略键**（键缺席 ≠ 空串：前者是「没有 session」）。
  std::optional<nlohmann::json> session_meta;
  if (!session_id.empty()) session_meta = nlohmann::json{{"session_id", session_id}};
  // ADR-0091 §二.7.1（V5 事件配对）：配对键 = provider 给的 `ToolCall.id`。
  // 回路自己发的事件（无后端 / 本地拒绝）同样带上 ⇒ 与 Coordinator 路径同一套配对键。
  if (!tool_call_id.empty()) args["tool_call_id"] = tool_call_id;
  // #43：注解进审计 payload（read_only / destructive / idempotent / open_world）。
  // 审计侧可据此筛「哪些破坏性调用发生过」，无需回查 registry。
  if (annotations != nullptr) {
    args["annotations"] = nlohmann::json{{"read_only", annotations->read_only},
                                         {"destructive", annotations->destructive},
                                         {"idempotent", annotations->idempotent},
                                         {"open_world", annotations->open_world}};
  }
  // 2026-12-10（stream-redaction-gate，design D8.1）：流状态摘要。
  // ⚠️ 与 `ok` / `error_code` **分开**表达：那两个只描述**工具结果**，不得为流语义篡改。
  // 省略条件（可判式）：无闸口活动（`offered == 0 && !suppressed`）⇒ 不加键（既有载荷不变）。
  if (streams != nullptr &&
      (streams->offered.load() > 0 || streams->suppressed.load())) {
    args["stream"] = nlohmann::json{
        {"emitted", streams->emitted.load()},
        {"rejected", streams->rejected.load()},
        {"suppressed", streams->suppressed.load()},
        {"ruleset", kStreamRulesetMinimalCredential},
    };
  }
  EventBuilder builder(topic);
  builder.args(std::move(args));
  // ⚠️ `EventBuilder::meta()` 返回**自身引用** ⇒ 不能 `builder = std::move(builder.meta(...))`
  //    （那是自赋值）。直接调用即可。
  if (session_meta.has_value()) builder.meta(std::move(*session_meta));
  bus->emit(builder.build());
}
}  // namespace detail

/// 把模型给的 `tool_calls[].arguments`（JSON 字符串）转换成工具期望的**扁平参数表**。
///
/// 工具的注册签名是 `ToolFunc = unordered_map<string,string>` 且按**扁平键**取值
/// （如 `fs/read` 读 `args["path"]`，见 `pdk/fs_tools/src/pdk_entry.cpp`），
/// 而模型发来的是一个 **JSON 对象**（`{"path":"a.txt"}`）。
///
/// 历史 bug（2026-11-30 真实 LLM 验收发现）：这里曾把整个 JSON 串塞进 `args["input"]`
/// ⇒ `fs/read` / `fs/write` / `shell/exec` 等**所有按具体参数取值的工具**都拿不到参数
/// （`fs/list` 因为 path 可缺省才「看起来成功」）。mock 测试没抓到是因为 stub 工具忽略参数。
///
/// 语义：
///   - 合法 JSON **对象** ⇒ 逐键展平（字符串原样；数字/布尔用 dump；嵌套对象/数组用 dump）；
///   - 合法 JSON **非对象**（如裸字符串）⇒ 退化为 `input`（兼容早期单值约定）；
///   - **非法 JSON** ⇒ 返回 false + 可读原因（协议路径固定 Strict：让模型看到可诊断错误，
///     而不是让工具收到一个畸形参数后报出误导性的业务错误）。
inline bool apply_tool_arguments(const std::string& raw_arguments,
                                 std::unordered_map<std::string, std::string>& args,
                                 std::string& parse_error) {
  args.clear();
  parse_error.clear();
  if (raw_arguments.empty()) return true;   // 无参数（合法）

  nlohmann::json parsed = nlohmann::json::parse(raw_arguments, nullptr, /*allow_exceptions=*/false);
  if (parsed.is_discarded()) {
    parse_error = "tool arguments is not valid JSON: " + raw_arguments.substr(0, 200);
    return false;
  }
  if (parsed.is_object()) {
    for (const auto& [key, value] : parsed.items()) {
      args[key] = value.is_string() ? value.get<std::string>() : value.dump();
    }
    return true;
  }
  args["input"] = parsed.is_string() ? parsed.get<std::string>() : parsed.dump();
  return true;
}

namespace detail {

/// 批次级**只读**输入（并行 worker 共享）。
///
/// ⚠️ 并行语义要求：`is_model_hidden` / `approval_gate` / `backend` 会被**多个 worker 同时调用**
/// ⇒ 调用方须保证它们可并发调用。本轮已核实的生产实现：registry 只读（`list_metadata()` 快照
/// 在 spawn 之前取完）、Coordinator 的每调用状态全为局部变量且审批回调自带串行化锁、
/// `InMemoryBus::emit` 自带 mutex。
struct BatchContext {
  IToolRegistry& registry;
  const std::unordered_map<std::string, ToolMetadata>& meta_by_name;
  const std::string& session_id;
  IInteractionBus* bus;
  const std::function<bool(const std::string&)>* is_model_hidden;
  const ToolApprovalGate* approval_gate;
  const ToolOutputLimit& output_limit;
  IToolExecutionBackend* backend;
  ToolCallProtocol protocol;
  /// 2026-12-10（stream-redaction-gate）：流式脱敏闸口（非拥有；nullptr ⇒ 敏感工具不产流）。
  /// ⚠️ 生产路径（AgentHarness / CoordinatorBackend）MUST 注入，否则 chat 主路径的
  ///    敏感工具（如 `shell/exec`）会被 fail-closed 静默抑制。
  IStreamRedactor* stream_redactor;
  /// 批次级审批互斥（**递归**）。
  ///
  /// 为什么回路自己也要锁：无后端路径的 `kModelOnly` 审批由本回路直接问 gate ⇒ 并行批次里
  /// 两个 worker 会**同时**弹审批（宿主提示 UI 打架 + 宿主自己的状态可能非线程安全）。
  /// 递归是必须的：同线程嵌套调用会重入本回路（普通 `std::mutex` 会自死锁）。
  ///
  /// 语义与 Coordinator 路径一致（`CoordinatorBackend::approval_mutex_`）：审批被**串行**给出。
  std::recursive_mutex* approval_mu;
  /// ADR-0096 D1/D2：run 级执行作用域（尾部默认参数 ⇒ 既有调用点零改动）。
  std::stop_token cancel_token;
  LlmProviderResolver llm_provider_resolver;
  /// ADR-0096 D4：本次 run 的**唯一权威用量账本**（只读投影面；共享控制块 ⇒ 生命周期
  /// ≥ 所有已 join 的子调用）。空 = 未挂账本（旧语义）。
  std::shared_ptr<RunLedger> run_ledger;
};

/// `tool.execution.end` 的 RAII 兜底（执行回路自己的发射点）。
///
/// 为什么需要：并行后 worker 里任何未捕获异常都会 `terminate` 整个进程；即使被外层捕获，
/// 「每条定论调用必有 start + end」（ADR-0091 §二.2.4）也会因中途抛异常而失守。
/// 本守卫在**所有**退出路径（含异常）补发 end，与 Coordinator 的 `ExecutionEndGuard` 同构。
/// 只有本回路真的发过 start（`enabled`）时才发 end ⇒ 与 start 严格配对。
class EndEmitGuard {
 public:
  EndEmitGuard(IInteractionBus* bus, bool enabled, const std::string& session_id,
               const std::string& tool, const std::string& tool_call_id,
               const StreamGateCounters* streams = nullptr)
      : bus_(bus),
        enabled_(enabled),
        session_id_(session_id),
        tool_(tool),
        tool_call_id_(tool_call_id),
        streams_(streams),
        started_(std::chrono::steady_clock::now()) {}

  ~EndEmitGuard() {
    if (!enabled_ || done_) return;
    emit_(false, std::string("Unknown"), elapsed_ms());
  }

  /// 正常收尾：`duration_ms` 取调用方已算好的延迟（保持与 `ToolResult::latency_ms` 一致）。
  void mark(bool ok, std::optional<std::string> error_code, std::uint64_t duration_ms) {
    if (!enabled_ || done_) return;
    done_ = true;
    emit_(ok, error_code, duration_ms);
  }

 private:
  std::uint64_t elapsed_ms() const {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started_)
            .count());
  }

  void emit_(bool ok, std::optional<std::string> error_code, std::uint64_t duration_ms) {
    emit_tool_event(bus_, "tool.execution.end", session_id_, tool_, tool_call_id_, ok,
                    duration_ms, ok ? std::nullopt : error_code, nullptr, streams_);
  }

  IInteractionBus* bus_;
  bool enabled_;
  std::string session_id_;
  std::string tool_;
  std::string tool_call_id_;
  const StreamGateCounters* streams_;  // 可空（无闸口活动 ⇒ 摘要省略）
  std::chrono::steady_clock::time_point started_;
  bool done_ = false;
};

/// 把协议标注写进结果（`kUnset` ⇒ 不写 ⇒ 键缺席）。
inline void apply_protocol_label(ToolResult& result, ToolCallProtocol protocol) {
  if (protocol == ToolCallProtocol::kUnset) return;
  result.meta[kToolProtocolKey] = tool_call_protocol_value(protocol);
}

/// 构造 `role:"tool"` 回填消息（内容 = 结果 JSON，含错误）。
/// ADR-0023 v1.1 D3：把权威 wire code（meta.error_code）与消息/数据一起投影给模型；
/// ok=true 不带失败码；失败但 meta 缺码时按 typed mirror / Unknown 补齐。
inline ChatMessage make_tool_message(const ToolCall& call, const ToolResult& result) {
  ChatMessage msg;
  msg.role = "tool";
  msg.tool_call_id = call.id;
  msg.tool_name = call.name;
  nlohmann::json meta = result.meta.is_object() ? result.meta : nlohmann::json::object();
  if (result.ok) {
    meta.erase("error_code");
    meta.erase("error_code_conflict");
    meta.erase("error_code_normalized");
  } else {
    std::string wire;
    if (auto w = json_nonempty_string(meta, "error_code")) wire = *w;
    if (wire.empty() && result.error_code.has_value()) {
      wire = error_code_to_string(*result.error_code);
    }
    if (wire.empty()) wire = "Unknown";
    meta["error_code"] = wire;
  }
  msg.content = nlohmann::json{{"ok", result.ok},
                               {"data", result.data},
                               {"meta", std::move(meta)}}
                    .dump();
  return msg;
}

/// 回路自身异常的兜底结果（worker 内不允许异常逃逸 ⇒ 否则 `std::terminate`）。
inline void fill_circuit_failure(const BatchContext& cx, const ToolCall& call,
                                 ToolExecutionOutcome& outcome, ChatMessage& msg,
                                 const std::string& reason) {
  outcome.call = call;
  outcome.result = ToolResult::error(ErrorCode::Unknown, reason);
  outcome.result.meta["error_code"] = "Unknown";
  outcome.result.meta["error_message"] = reason;
  apply_protocol_label(outcome.result, cx.protocol);
  msg = make_tool_message(call, outcome.result);
}

/// 执行**一次**调用，写进调用方给的槽位（并行时每个 index 槽位只被一个 worker 写）。
///
/// @param ordinal 本批次内的 1-based 序号（只用于截断落盘文件名，保证可排序）
inline void execute_one_call(const BatchContext& cx, const ToolCall& call, std::size_t ordinal,
                             ToolExecutionOutcome& outcome, ChatMessage& msg) {
  outcome.call = call;

  // #38 链作用域：顶层调用开一条链（`<session>:<tool_call_id>`）；同线程的嵌套调用
  // （工具内部再调用工具 / 子引擎）**继承**父链 ID，不另起一条链。
  // 并行 worker 由 `tool_chain::WorkerScope` 播种父链帧 ⇒ 这里的 `current_id()` 与串行时同义。
  const std::string inherited_chain = agenticdsl::tool_chain::current_id();
  const std::string chain =
      inherited_chain.empty()
          ? (cx.session_id.empty() ? call.id : cx.session_id + ":" + call.id)
          : inherited_chain;
  agenticdsl::tool_chain::Scope chain_scope(chain);

  // 该工具的元数据（取自批次快照 ⇒ 指针生命周期覆盖整个批次；未知工具为 nullptr）
  const ToolMetadata* tool_meta = nullptr;
  if (const auto it = cx.meta_by_name.find(call.name); it != cx.meta_by_name.end()) {
    tool_meta = &it->second;
  }
  // 审批门控（1.4b3）：`kModelOnly` 工具执行前必须过审批；未注入 gate ⇒ 默认拒绝。
  // 判定顺序 hidden → 未注册 → 审批 ⇒ hidden 工具不暴露「它需要审批」这一信息。
  bool approval_denied = false;
  // 注入后端时，`kModelOnly` 的审批由后端的执行策略承担（同一份 gate 会被适配成 ApprovalCallback）
  // ⇒ 这里不再重复调用 gate（否则同一个工具会被问两次）。
  if (cx.backend == nullptr && tool_meta != nullptr &&
      tool_meta->exposure == ToolExposure::kModelOnly) {
    // 审批在批次级互斥下**串行**给出（并行批次里不会两个 worker 同时弹审批）。
    std::lock_guard<std::recursive_mutex> approval_lock(*cx.approval_mu);
    approval_denied = !(cx.approval_gate != nullptr && *cx.approval_gate &&
                        (*cx.approval_gate)(call, *tool_meta));
  }

  const bool hidden =
      cx.is_model_hidden != nullptr && *cx.is_model_hidden && (*cx.is_model_hidden)(call.name);
  // 本地拒绝（hidden / 审批拒绝 / 未注册）的调用**不会**进入后端 ⇒ 事件必须由本回路发，
  // 否则「每条定论调用必有 end」（§五 V3/V9）在这些路径上失守。
  const bool local_reject = hidden || approval_denied || !cx.registry.has_tool(call.name);
  // 单点发射（ADR-0091 §二.2.4）：注入后端且**交给后端执行**时由后端发 start/end，这里不发。
  const bool emit_here = (cx.backend == nullptr) || local_reject;
  // #43：注解随 start 事件进审计 payload（未知工具则不带）
  if (emit_here) {
    detail::emit_tool_event(cx.bus, "tool.execution.start", cx.session_id, call.name,
                            call.id, true, 0, std::nullopt, tool_meta);
  }
  // ADR-0091 §二.2.4：从此刻起**任何**退出路径（含异常）都有 end，且与上面 start 严格配对。
  // 计数必须在 guard **之前**建：guard 的析构要发 end 摘要（读 counters）。
  // 生命周期安全：guard 与本 shared_ptr 同作用域，析构逆序 ⇒ guard 先走。
  auto early_counters = std::make_shared<StreamGateCounters>();
  EndEmitGuard end_guard(cx.bus, emit_here, cx.session_id, call.name, call.id,
                         early_counters.get());
  const auto started = std::chrono::steady_clock::now();

  if (local_reject) {
    outcome.result.ok = false;
    // ADR-0097 D3：拒绝原因 → 错误码走**单点映射**（`core/types/tool_denial.h`）——
    // 与 DSL/生成图路径同一判定 ⇒ 同场景同码（不再两处各自折叠）。
    const DenialReason denial_reason = approval_denied ? DenialReason::denied_by_approval
                                                        : DenialReason::not_registered;
    const ErrorCode denial_code = map_denial_to_error_code(denial_reason);
    outcome.result.error_code = denial_code;
    outcome.result.meta = nlohmann::json{
        {"error_code", error_code_to_string(denial_code)},
        {"error_message", approval_denied
                              ? "Tool '" + call.name + "' requires approval and was denied"
                              : "Tool '" + call.name + "' is not registered"}};
    outcome.result.data = nlohmann::json::object();
  } else if (cx.backend != nullptr) {
    // 注入后端：校验 / 审批 / 审计 / 事件全部由它负责（ADR-0091 §二.2.3/§二.2.4）
    try {
      // ADR-0096 D1/D2：run 级作用域经带 ctx 重载透传给后端（缺省实现委托旧 2 参 execute）
      ToolCallContext tool_ctx;
      tool_ctx.session_id = cx.session_id;
      tool_ctx.tool_call_id = call.id;
      tool_ctx.cancel_token = cx.cancel_token;
      tool_ctx.llm_provider_resolver = cx.llm_provider_resolver;
      tool_ctx.run_ledger = cx.run_ledger;
      outcome.result = cx.backend->execute(call, *tool_meta, &tool_ctx);
    } catch (const std::exception& e) {
      outcome.result.ok = false;
      outcome.result.error_code = ErrorCode::Unknown;
      outcome.result.meta = nlohmann::json{
          {"error_code", "Unknown"}, {"error_message", e.what()}};
      outcome.result.data = nlohmann::json::object();
    }
  } else {
    try {
      // 参数展平：模型给的是 JSON 对象，工具要的是扁平 string map（见 apply_tool_arguments）
      std::unordered_map<std::string, std::string> args;
      std::string arg_error;
      if (!agenticdsl::apply_tool_arguments(call.arguments, args, arg_error)) {
        // 协议路径固定 Strict（ADR-0091 §二.2.2/V2）：非法参数 ⇒ 可读错误回模型，不抛
        outcome.result.ok = false;
        outcome.result.error_code = ErrorCode::InvalidParams;
        outcome.result.meta = nlohmann::json{{"error_code", "InvalidParams"},
                                             {"error_message", arg_error}};
        outcome.result.data = nlohmann::json::object();
      } else {
        // 2026-12-09（change tool-execution-update-streaming）：工具执行中的增量 →
        // `tool.execution.update`。只在**本回路**负责发射时安装（注入后端时由后端发射，
        // 与 start/end 的 `emit_here` 判定同源 ⇒ 不会双发）。
        ToolCallContext tool_ctx;
        tool_ctx.session_id = cx.session_id;
        tool_ctx.tool_call_id = call.id;
        // ADR-0096 D1/D2：run 级作用域（取消域 + L1 provider 解析器）
        tool_ctx.cancel_token = cx.cancel_token;
        tool_ctx.llm_provider_resolver = cx.llm_provider_resolver;
        // ADR-0096 D4：run 级单账本（工具可读其只读投影；不得改写账本）
        tool_ctx.run_ledger = cx.run_ledger;
        // 2026-12-10（stream-redaction-gate）：闸口 + per-call 计数
        tool_ctx.stream_redactor = cx.stream_redactor;
        tool_ctx.stream_counters = early_counters;
        if (cx.bus != nullptr) {
          auto seq = std::make_shared<std::uint64_t>(0);
          IInteractionBus* bus = cx.bus;
          const std::string session_id = cx.session_id;
          const std::string tool_name = call.name;
          const std::string tool_call_id = call.id;
          tool_ctx.stream_chunk = [bus, session_id, tool_name, tool_call_id, seq](std::string chunk) {
            nlohmann::json args = {
                {"tool", tool_name},
                {"chunk", chunk},
                {"seq", (*seq)++}};
            if (!tool_call_id.empty()) args["tool_call_id"] = tool_call_id;
            // 2026-12-10（工作项 ①）：`session_id` 的**唯一位置 = meta**。
            // ⚠️ 这条 update 事件是**独立构造**的（不走 detail::emit_tool_event）⇒ 必须单独改，
            //    否则「三个事件同时归一」会漏掉 update。
            EventBuilder update_builder("tool.execution.update");
            update_builder.args(std::move(args));
            if (!session_id.empty()) {
              update_builder.meta(nlohmann::json{{"session_id", session_id}});
            }
            bus->emit(update_builder.build());
          };
        }
        auto json_result = cx.registry.call_tool_with_context(call.name, args, tool_ctx);
        // ToolRegistry::call_tool 失败时返回 {"error": "..."}（**不抛**）⇒
        // 不能只看 "ok" 键（缺失时 value() 默认 true 会把失败当成功）。
        // ADR-0023 v1.1 D2/D3：按 lossless wire code 优先级读取结构化错误，
        // 不得把已有的 ProviderNotConfigured / BudgetExhausted 等洗成 Unknown。
        const bool raw_failed = agenticdsl::detail::raw_json_is_failure(json_result);
        outcome.result.ok = !raw_failed;
        if (raw_failed) {
          const auto extracted = agenticdsl::detail::extract_error_fields(json_result);
          agenticdsl::detail::apply_extracted_error(outcome.result, extracted);
          if (outcome.result.meta.value("error_message", std::string{}).empty()) {
            outcome.result.meta["error_message"] =
                extracted.message.empty() ? "tool returned error" : extracted.message;
          }
        }
        // Pi #37：工具可在返回 JSON 里用 `usage` / `details` 键自带用量与结构化附加信息
        // （回填给模型的 `data` 仍整体保留 —— 不改消息形状，provider 的 tool 消息只接受字符串）。
        if (json_result.is_object()) {
          if (json_result.contains("usage")) {
            outcome.result.usage = ToolUsage{};
            const auto& u = json_result["usage"];
            if (u.is_object()) {
              outcome.result.usage->tokens_in =
                  u.value("tokens_in", u.value("prompt_tokens", 0));
              outcome.result.usage->tokens_out =
                  u.value("tokens_out", u.value("completion_tokens", 0));
            }
          }
          if (json_result.contains("details")) {
            outcome.result.details = json_result["details"];
          }
        }
        outcome.result.data = std::move(json_result);
      }
    } catch (const std::exception& e) {
      outcome.result.ok = false;
      outcome.result.error_code = ErrorCode::Unknown;
      outcome.result.meta = nlohmann::json{
          {"error_code", "Unknown"}, {"error_message", e.what()}};
      outcome.result.data = nlohmann::json::object();
    }
  }

  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - started)
                           .count();
  outcome.result.latency_ms = static_cast<std::uint64_t>(elapsed);

  // ADR-0023 v1.1：所有路径（backend / 本地拒绝 / raw JSON / 异常）在收尾统一归一化
  // 错误信封（失败必有 meta.error_code；成功清残留失败码）。
  agenticdsl::detail::ensure_error_envelope(outcome.result);

  // ADR-0091 §二.7.3：协议标注在**收尾处统一打标**（backend 返回后、截断前）
  // ⇒ 成功 / 失败 / 本地拒绝（hidden / 审批拒绝 / 未注册）**全覆盖**。
  // ⚠️ 只给成功路径打标 = 违反本条（失败结果同样要能被归因到协议）。
  // ⚠️ 只打一次（收尾处）—— 避免重标覆盖（metis 命中的风险）。
  apply_protocol_label(outcome.result, cx.protocol);

  // Pi #38：链 ID 落到结果（顶层 = 新链；嵌套/子引擎调用 = 继承的父链 ID）。
  if (!outcome.result.chain_id.has_value()) outcome.result.chain_id = chain;

  // Pi #37 / #38：用量合并 —— 自身（工具自报）先计入当前帧，再把「自身 + 已合并的子调用」
  // 写回结果；Scope 析构时同一份用量再合并进父帧 ⇒ 嵌套调用的用量向父级累加。
  if (outcome.result.usage) {
    agenticdsl::tool_chain::add_usage(outcome.result.usage->tokens_in,
                                      outcome.result.usage->tokens_out);
  }
  const auto chain_usage = chain_scope.accumulated();
  if (!chain_usage.empty()) {
    outcome.result.usage = ToolUsage{chain_usage.tokens_in, chain_usage.tokens_out};
  }
  if (emit_here) {
    std::optional<std::string> wire_code;
    if (!outcome.result.ok) {
      wire_code = agenticdsl::detail::json_nonempty_string(
          outcome.result.meta, "error_code");
      if (!wire_code.has_value()) wire_code = std::string("Unknown");
    }
    end_guard.mark(outcome.result.ok, wire_code,
                   static_cast<std::uint64_t>(elapsed));
  }

  // 回填消息：内容 = 结果 JSON（含错误），tool_call_id 原样带回（协议闭环）
  msg = make_tool_message(call, outcome.result);

  // #39 / ADR-0091 §二.2.5：输出截断（50KB / 2000 行先到者；可配 + 可落盘）。
  // 截断的是**回填给模型的文本**（原始 data 仍完整留在 outcome.result.data，供调用方审计）。
  const auto trunc = agenticdsl::truncate_tool_output(
      msg.content, cx.output_limit, ordinal, call.name, cx.session_id);
  if (trunc.truncated) {
    msg.content = trunc.text;
    // 结构化信息进 meta（模型看到的是标记行；调用方/审计看到的是字段）
    outcome.result.meta["truncated"] = true;
    outcome.result.meta["original_bytes"] = trunc.original_bytes;
    outcome.result.meta["original_lines"] = trunc.original_lines;
    outcome.result.meta["kept_bytes"] = trunc.kept_bytes;
    if (!trunc.dump_path.empty()) {
      outcome.result.meta["dump_path"] = trunc.dump_path;
    } else {
      outcome.result.meta["dump_skipped_reason"] = trunc.dump_skipped_reason;
    }
  }
}

/// 单调用执行 + 兜底（worker 内**不得**让异常逃逸：未捕获异常 ⇒ `std::terminate`）。
inline void execute_one_call_guarded(const BatchContext& cx, const ToolCall& call,
                                     std::size_t ordinal, ToolExecutionOutcome& outcome,
                                     ChatMessage& msg) {
  try {
    execute_one_call(cx, call, ordinal, outcome, msg);
  } catch (const std::exception& e) {
    fill_circuit_failure(cx, call, outcome, msg, e.what());
  } catch (...) {
    fill_circuit_failure(cx, call, outcome, msg,
                         "unknown exception in tool execution circuit");
  }
}

/// 并行 worker 数（1 ⇒ 串行）：
/// - `parallel=false` 或调用数 ≤ 1 ⇒ 1（与并行化之前逐字等价）；
/// - 否则 `min(调用数, clamp(hardware_concurrency, 2, 8))` —— 上界防「一个响应 50 个调用
///   就起 50 个线程」。`hardware_concurrency()` 返回 0（未定义）时退回 4。
inline int parallel_tool_workers(std::size_t n, bool parallel) {
  if (!parallel || n <= 1) return 1;
  const unsigned hw = std::thread::hardware_concurrency();
  const std::size_t cap = hw == 0 ? 4 : std::min<std::size_t>(static_cast<std::size_t>(hw), 8);
  return static_cast<int>(std::min(n, cap));
}

}  // namespace detail

/// @brief 按调用顺序执行 tool_calls，产出结果与回填消息。
///
/// 并行（ADR-0091 §二.3 / §五 V5）：同一响应里的多个调用默认在**多个 worker 线程**上并行执行，
/// 但**回填顺序恒等于调用顺序**（每个调用有固定的结果槽位，与完成先后无关）。
/// 串行 ⇒ 并行的语义等价性由三件事保证：
///  1. `tool_chain::WorkerScope` 播种父链帧（链 ID 继承 + 用量向父级累加，#37/#38）；
///  2. `CoordinatorTlsSeedScope` 播种父线程的嵌套守卫状态（跨代际深度预算 / cycle 检测，
///     ADR-0091 §二.7.2 末条）；
///  3. 事件按 `tool_call_id` 配对（§二.7.1）—— 并行下**跨调用发射顺序不再是契约**。
///
/// 失败语义（ADR-0091 §二.4）：
///  - 未注册的工具 ⇒ `ToolResult{ok=false, error_code=ToolNotRegistered}`，**不抛**；
///  - 工具执行抛异常 ⇒ `ok=false` + `error_code=Unknown`（或异常自带语义），**不抛**；
///  - 两种情况都会发 `tool.execution.end`，模型都能看到可读错误。
///
/// 审批缝（1.4b3 / `ToolExposure::kModelOnly`，签名见 `contract/tool_approval.h`）：
///   返回 true = 放行；false = 拒绝（`ErrorCode::PermissionDenied` + 可读 message + 仍发 end 事件）；
///   **未注入 ⇒ 默认拒绝**（安全默认）。
/// @param is_model_hidden 可选闸口：返回 true 的工具按「未注册」处理（1.4a / kHidden）。
///        错误码刻意与「未注册」相同 —— 模型不得借错误信息区分「被隐藏」与「不存在」，
///        否则 hidden 的语义（不可枚举）不成立。审计区分靠事件 payload 的内部字段。
/// @param protocol 协议标注（ADR-0091 §二.7.3）：在**收尾处统一打标**
///        （backend 返回后、截断前）⇒ 成功 / 失败 / 本地拒绝（hidden、审批拒绝、未注册）
///        **全覆盖**。`kUnset`（默认）⇒ 结果**不带** `protocol` 键（回路之外的 ToolResult）。
/// @param parallel 是否允许并行（默认允许）。宿主的工具实现若共享可变状态（非线程安全），
///        传 `false` 即回到逐调用串行 —— 语义与并行前完全一致。
///        ⚠️ 并行时 `is_model_hidden` / `approval_gate` / `backend` 会被多个 worker 同时调用。
inline ToolExecutionBatch execute_tool_calls(
    IToolRegistry& registry, const std::vector<ToolCall>& calls,
    const std::string& session_id = "", IInteractionBus* bus = nullptr,
    const std::function<bool(const std::string&)>& is_model_hidden = {},
    const ToolApprovalGate& approval_gate = {},
    const ToolOutputLimit& output_limit = {},
    IToolExecutionBackend* backend = nullptr,
    ToolCallProtocol protocol = ToolCallProtocol::kUnset,
    bool parallel = true,
    IStreamRedactor* stream_redactor = nullptr,
    // ADR-0096 D1/D2：run 级执行作用域（尾部默认参数 ⇒ 既有调用点零改动）
    std::stop_token cancel_token = {},
    LlmProviderResolver llm_provider_resolver = nullptr,
    // ADR-0096 D4：run 级唯一权威用量账本（尾部默认参数 ⇒ 既有调用点零改动）
    std::shared_ptr<RunLedger> run_ledger = nullptr) {
  ToolExecutionBatch batch;
  // 先按调用数开槽：**槽位下标 = 调用下标** ⇒ 回填顺序恒等于调用顺序（并行下亦然）。
  batch.outcomes.resize(calls.size());
  batch.tool_messages.resize(calls.size());
  if (calls.empty()) return batch;

  // 元数据快照：**每批次一次**（`list_metadata()` 按值返回整表 ⇒ 逐次调用扫描是 O(N·K) 深拷贝）。
  // 同时供两处消费：1.4b3 的 `kModelOnly` 审批判定、#43 的注解审计。
  // ⚠️ 必须持有**副本**：直接对 `list_metadata()` 的返回值取元素地址会悬垂（临时对象）。
  // ⚠️ 并行前取完：worker 只读该副本（不再触碰 registry 的元数据表）。
  std::unordered_map<std::string, ToolMetadata> meta_by_name;
  for (const auto& [name, meta] : registry.list_metadata()) meta_by_name.emplace(name, meta);

  // 批次级审批互斥（递归）：并行批次里审批被**串行**给出（与 Coordinator 路径一致）。
  std::recursive_mutex approval_mu;
  const detail::BatchContext cx{registry, meta_by_name, session_id,   bus,
                                &is_model_hidden, &approval_gate, output_limit,
                                backend, protocol, stream_redactor, &approval_mu,
                                cancel_token, llm_provider_resolver, run_ledger};

  const int workers = detail::parallel_tool_workers(calls.size(), parallel);
  if (workers <= 1) {
    for (std::size_t i = 0; i < calls.size(); ++i) {
      detail::execute_one_call_guarded(cx, calls[i], i + 1, batch.outcomes[i],
                                       batch.tool_messages[i]);
    }
    return batch;
  }

  // ── 并行：worker 用原子游标认领 index，各写自己的槽位 ──
  // 链帧与嵌套守卫的父状态在 spawn **之前**捕获（worker 起始播种）。
  const std::string parent_chain = agenticdsl::tool_chain::current_id();
  const CoordinatorTlsSeed coordinator_seed = capture_coordinator_tls_seed();
  // 每个 worker 一个用量槽位（独占元素 ⇒ 无并发写）；join 之后统一上汇到父帧。
  std::vector<agenticdsl::tool_chain::Usage> chain_usage(static_cast<std::size_t>(workers));
  std::atomic<std::size_t> next_index{0};

  {
    std::vector<std::jthread> threads;
    threads.reserve(static_cast<std::size_t>(workers));
    for (int w = 0; w < workers; ++w) {
      threads.emplace_back([&cx, &calls, &batch, &chain_usage, &next_index, w, parent_chain,
                            coordinator_seed] {
        agenticdsl::tool_chain::WorkerScope chain_seed(
            parent_chain, &chain_usage[static_cast<std::size_t>(w)]);
        CoordinatorTlsSeedScope nesting_seed(coordinator_seed);
        for (;;) {
          const std::size_t i = next_index.fetch_add(1, std::memory_order_relaxed);
          if (i >= calls.size()) break;
          detail::execute_one_call_guarded(cx, calls[i], i + 1, batch.outcomes[i],
                                           batch.tool_messages[i]);
        }
      });
    }
  }  // ~jthread = request_stop + join ⇒ 以下操作全部回到发起线程，无并发

  // 子调用用量向父帧上汇：串行路径由每个 Scope 析构完成；并行路径在此统一做（无并发写）。
  if (!parent_chain.empty()) {
    int tokens_in = 0;
    int tokens_out = 0;
    for (const auto& usage : chain_usage) {
      tokens_in += usage.tokens_in;
      tokens_out += usage.tokens_out;
    }
    agenticdsl::tool_chain::add_usage(tokens_in, tokens_out);
  }
  return batch;
}

}  // namespace agenticdsl
