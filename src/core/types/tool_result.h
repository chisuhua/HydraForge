// src/core/types/tool_result.h
// 文件头注释
// 功能描述：工具执行结果的标准信封（envelope）数据结构。
//          Phase 0 X 阶段产物：定义 ToolResult 的 MVP 形态，
//          作为 Cognitive（B）与 InteractionBus（A）的共同契约前置。
//          Phase 1 Sprint 1a (S1a.T1) 扩展 P2-P4 字段 (ADR-0023):
//            - ErrorCode enum (替代 P1 自由 string, 11 个值)
//            - error_code / latency_ms / trace_id / metadata 4 个 optional 字段
// ⚠️ **2026-12-15 变更（header-only 内联）**：原 `tool_result.cpp` 的 4 个方法
//          （success / error / to_json / from_json）+ 2 个 ErrorCode↔string 映射
//          **全部内联进本头**（`inline`）⇒ **本头自足、无链接依赖**。
//          原因：`hydraforge-pdk` 独立仓是 **INTERFACE（header-only）库**
//          （ADR-0021 P1/P3）⇒ 若 `tool_result` 的实现留在 .cpp，独立仓就必须变成
//          「头 + 静态库」⇒ 须修订 ADR-0021 的 header-only 承诺。
//          选 **c1**（全内联）而非 c3（只内联 success/error）：c3 会把
//          `to_json`/`from_json` 留成**已发布头里的悬垂链接依赖**（消费方一调就链接失败）。
//          **代价**：SDK（`hydraforge::runtime`）不再导出这 4 个符号
//          （改为消费方 TU 内的 inline 弱符号）⇒ 对**已编译的**二进制是 ABI 变化；
//          本仓 SDK 尚无预编译消费方（AgentForge 从源码重建）⇒ 可接受。
//          **行为零变化**：4 个方法的实现逐字搬运，语义/字段/错误码映射不变。
// 设计依据：ADR-0023（ToolResult 标准化）+ plan §3 X 阶段
//          + openspec/changes/phase1-toolresult-standardization/specs/toolresult-p2-p4.md
//          (REQ-TR-001/002/003/004)
//          + `.rddf/improvements/pdk-standalone-header-closure.md`（(c) 项）
// 作者：AgenticDSL Phase 0 / Track X + Phase 1 Sprint 1a
// 最后修改日期：2026-12-15
#pragma once

#include <nlohmann/json.hpp>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace agenticdsl {

// === Phase 1 Sprint 1a 新增: ErrorCode enum (REQ-TR-001) ===
// 替代 Phase 0 X 阶段自由 string (e.g. "ERR_LLM.NETWORK")
// 17 个值: Unknown + P1 4 个 (ADR-0023 §3.1) + P2 6 个 (RETRY/SKIP/ABORT/AUDIT/TIMEOUT/RESOURCE_EXHAUSTED) + P3 6 个 (SkillInterpreter, 2026-07-21 skill-interpreter-real-loading change)
enum class ErrorCode {
  Unknown = 0,

  // P1 已有 (ADR-0023 §3.1, 4 个)
  PermissionDenied,    // 权限不足, 工具无权访问
  PathViolation,       // 路径越界 (e.g. shell guard 拒绝)
  DangerousCommand,     // 危险命令 (e.g. rm -rf /)
  ToolNotRegistered,   // 工具未注册

  // P2 新增 (6 个, Sprint 1a)
  Retry,               // 建议重试 (NetworkError 透传)
  Skip,                // 建议跳过此节点
  Abort,               // 终止整个流程
  Audit,               // 需要审计
  Timeout,             // 工具执行超时
  ResourceExhausted,   // 资源耗尽 (内存/磁盘/句柄)

  // P3 新增 (6 个, skill-interpreter-real-loading change 2026-07-21)
  // SkillInterpreter 专用错误码, 复用于 SkillResult.error_code
  SandboxViolation,    // 子进程触发 seccomp 白名单违规 (WIFSIGNALED + WTERMSIG == SIGSYS)
  MaxStepsExceeded,    // 父进程 IPC 循环 max_steps 强制触发, 已 SIGKILL 子进程
  Crash,               // 子进程因信号 (SIGSEGV/SIGABRT 等) 异常退出
  BudgetExhausted,     // Skill 内部 USD 预算耗尽 (SkillInterpreter::consume_budget)
  UnsupportedPlatform, // 在非 Linux 平台调用 SkillInterpreter::run() (编译时 #ifdef __linux__ 守卫)
  InvalidArg,          // 错误输入参数 (SKILL.md 不存在/frontmatter 缺失字段/EXIT_CHILD_PARSE_ERROR=64)

  // ADR-0073 D3 新增 (from-roadmap-phase-6c-schema-complete, 2026-08-18)
  // ToolCoordinator 4 步 sanitization pipeline 拒绝路径统一错误码
  // (schema_validate / coercion / required_field / business_rules 全部映射到本值)
  // 对应 JSON-RPC -32602 (Invalid params)
  InvalidParams,       // 工具入参校验失败 (schema 类型不匹配 / 必填字段缺失 / 危险模式)

  // P4 新增 (fix-cancel-errorcode-semantics, 2026-09-10)
  // LLM 消费侧 stop_token 触发的取消. 与 Abort (终止整个流程) 区分.
  // llm_error_to_error_code 将 LLMError::Code::Cancelled 映射到本值.
  Cancelled,           // 操作被外部 stop_token 取消
};

namespace detail {

// ErrorCode → string 映射 (REQ-TR-001 from_json 反序列化支持)
// 与 openspec/changes/phase1-toolresult-standardization/specs/toolresult-p2-p4.md
// REQ-TR-001 11 个值严格对应
inline const char* error_code_to_string(ErrorCode code) {
  switch (code) {
    case ErrorCode::Unknown:            return "Unknown";
    case ErrorCode::PermissionDenied:   return "PermissionDenied";
    case ErrorCode::PathViolation:      return "PathViolation";
    case ErrorCode::DangerousCommand:   return "DangerousCommand";
    case ErrorCode::ToolNotRegistered:  return "ToolNotRegistered";
    case ErrorCode::Retry:              return "Retry";
    case ErrorCode::Skip:               return "Skip";
    case ErrorCode::Abort:              return "Abort";
    case ErrorCode::Audit:              return "Audit";
    case ErrorCode::Timeout:            return "Timeout";
    case ErrorCode::ResourceExhausted:   return "ResourceExhausted";
    case ErrorCode::SandboxViolation:    return "SandboxViolation";
    case ErrorCode::MaxStepsExceeded:    return "MaxStepsExceeded";
    case ErrorCode::Crash:               return "Crash";
    case ErrorCode::BudgetExhausted:     return "BudgetExhausted";
    case ErrorCode::UnsupportedPlatform: return "UnsupportedPlatform";
    case ErrorCode::InvalidArg:          return "InvalidArg";
    case ErrorCode::InvalidParams:       return "InvalidParams";
    case ErrorCode::Cancelled:           return "Cancelled";
  }
  return "Unknown";  // 编译器要求
}

// string → ErrorCode 映射 (REQ-TR-001 from_json 反序列化支持)
// 容错: 未知字符串 → ErrorCode::Unknown
inline ErrorCode string_to_error_code(const std::string& s) {
  if (s == "PermissionDenied")   return ErrorCode::PermissionDenied;
  if (s == "PathViolation")      return ErrorCode::PathViolation;
  if (s == "DangerousCommand")   return ErrorCode::DangerousCommand;
  if (s == "ToolNotRegistered")  return ErrorCode::ToolNotRegistered;
  if (s == "Retry")              return ErrorCode::Retry;
  if (s == "Skip")               return ErrorCode::Skip;
  if (s == "Abort")              return ErrorCode::Abort;
  if (s == "Audit")              return ErrorCode::Audit;
  if (s == "Timeout")            return ErrorCode::Timeout;
  if (s == "ResourceExhausted")  return ErrorCode::ResourceExhausted;
  if (s == "SandboxViolation")   return ErrorCode::SandboxViolation;
  if (s == "MaxStepsExceeded")   return ErrorCode::MaxStepsExceeded;
  if (s == "Crash")              return ErrorCode::Crash;
  if (s == "BudgetExhausted")    return ErrorCode::BudgetExhausted;
  if (s == "UnsupportedPlatform") return ErrorCode::UnsupportedPlatform;
  if (s == "InvalidArg")         return ErrorCode::InvalidArg;
  if (s == "InvalidParams")       return ErrorCode::InvalidParams;
  if (s == "Cancelled")           return ErrorCode::Cancelled;
  return ErrorCode::Unknown;
}

// ADR-0023 v1.1 amendment: lossless wire code + legacy 读取优先级工具。
// 读取优先级（高 → 低）：meta.error_code > 顶层 error_code > error.code >
// data.error_code > 字符串 error（仅消息）。冲突时以最高优先级为准，并保留来源表。
struct ExtractedErrorFields {
  std::optional<std::string> wire_code;
  std::string message;
  bool conflict = false;
  nlohmann::json conflict_sources = nlohmann::json::object();
};

inline std::optional<std::string> json_nonempty_string(const nlohmann::json& j,
                                                        const char* key) {
  if (!j.is_object()) return std::nullopt;
  const auto it = j.find(key);
  if (it == j.end() || !it->is_string()) return std::nullopt;
  const std::string value = it->get<std::string>();
  if (value.empty()) return std::nullopt;
  return value;
}

inline std::optional<std::string> json_path_nonempty_string(const nlohmann::json& j,
                                                             const char* parent,
                                                             const char* key) {
  if (!j.is_object()) return std::nullopt;
  const auto it = j.find(parent);
  if (it == j.end() || !it->is_object()) return std::nullopt;
  return json_nonempty_string(*it, key);
}

inline ExtractedErrorFields extract_error_fields(const nlohmann::json& j) {
  ExtractedErrorFields out;
  if (!j.is_object()) return out;

  std::vector<std::pair<std::string, std::string>> found;
  auto add = [&](const char* source, const std::optional<std::string>& code) {
    if (code.has_value()) found.emplace_back(source, *code);
  };
  add("meta.error_code", json_path_nonempty_string(j, "meta", "error_code"));
  add("error_code", json_nonempty_string(j, "error_code"));
  if (j.contains("error") && j["error"].is_object()) {
    add("error.code", json_nonempty_string(j["error"], "code"));
  }
  add("data.error_code", json_path_nonempty_string(j, "data", "error_code"));

  if (!found.empty()) {
    out.wire_code = found.front().second;
    bool distinct = false;
    for (const auto& [source, code] : found) {
      out.conflict_sources[source] = code;
      if (code != *out.wire_code) distinct = true;
    }
    if (distinct) {
      out.conflict = true;
    } else {
      out.conflict_sources = nlohmann::json::object();
    }
  }

  if (auto m = json_path_nonempty_string(j, "meta", "error_message")) {
    out.message = *m;
  } else if (auto m = json_nonempty_string(j, "error_message")) {
    out.message = *m;
  } else if (j.contains("error")) {
    if (j["error"].is_object()) {
      if (auto m = json_nonempty_string(j["error"], "message")) out.message = *m;
    } else if (j["error"].is_string()) {
      out.message = j["error"].get<std::string>();
    }
  }
  return out;
}

inline bool raw_json_is_failure(const nlohmann::json& j) {
  if (!j.is_object()) return false;
  if (j.contains("ok") && j["ok"].is_boolean()) return !j["ok"].get<bool>();
  if (j.contains("success") && j["success"].is_boolean()) {
    return !j["success"].get<bool>();
  }
  if (j.contains("error") && !j["error"].is_null()) return true;
  return extract_error_fields(j).wire_code.has_value();
}

}  // namespace detail

// ============================================================================
// ADR-0097 D3（E3）：工具调用拒绝原因 + 单点错误码映射（唯一真源）
// ============================================================================
// - `DenialReason` 是审计记录 `policy_result` 的语义来源。
// - `map_denial_to_error_code()` 是**唯一**判定函数：DSL（NodeExecutor）路径与
//   ToolCallExecutor 路径**都必须调用它**，避免同一场景返回不同码（ADR-0097 V2）。
// - 语义（ADR-0097 D4）：未允许但已注册 ⇒ PermissionDenied；真正不存在 ⇒ ToolNotRegistered。
//   取消不是权限拒绝 ⇒ Cancelled；本轮未开放的工具面取值 ⇒ InvalidParams。
// ⚠️ header-only additive（不改既有枚举值 / 不改既有函数签名）⇒ 发布面兼容。

/// 拒绝原因（审计 `policy_result` 取其文本；测试断言此文本）
enum class DenialReason {
  /// 工具不在有效注册表中（子引擎 registry 内不存在）⇒ ToolNotRegistered
  not_registered,
  /// 工具已注册但被工具面（isolated 等）拒绝 ⇒ PermissionDenied
  denied_by_tool_face,
  /// 策略判定需审批且被拒（父拒绝 / 审批回调拒绝）⇒ PermissionDenied
  denied_by_approval,
  /// 无可答复 transport（callback 缺失 / 不可答复 / 超时）⇒ PermissionDenied
  no_transport,
  /// 无父策略（deny_without_parent_policy 且未注入策略）⇒ PermissionDenied
  no_policy,
  /// 注册元数据缺失（拿不到审批元数据）⇒ PermissionDenied（ADR-0092 D1 fail-closed）
  missing_metadata,
  /// 被外部 stop_token / request_stop() 取消 ⇒ Cancelled（**不是** PermissionDenied）
  cancelled,
  /// 工具面声明了本轮不开放的取值（restricted / inherit）⇒ InvalidParams
  tool_face_not_enabled,
  /// 审计写入失败 ⇒ PermissionDenied（危险操作 fail-closed，不得「无审计也执行」）
  audit_write_failed,
  /// 策略判定拒绝（should_execute == false）⇒ PermissionDenied
  /// ⚠ ADR-0098 D2：**追加在枚举末尾** ⇒ 既有枚举值不变（发布面 ABI / 源码兼容）
  denied_by_policy,
};

/// 拒绝原因 → 稳定文本（审计记录 `policy_result` 用；测试断言此文本）
inline const char* denial_reason_to_string(DenialReason reason) {
  switch (reason) {
    case DenialReason::not_registered:        return "not_registered";
    case DenialReason::denied_by_tool_face:   return "denied_by_tool_face";
    case DenialReason::denied_by_approval:    return "denied_by_approval";
    case DenialReason::no_transport:          return "no_transport";
    case DenialReason::no_policy:             return "no_policy";
    case DenialReason::missing_metadata:      return "missing_metadata";
    case DenialReason::cancelled:             return "cancelled";
    case DenialReason::tool_face_not_enabled: return "tool_face_not_enabled";
    case DenialReason::audit_write_failed:    return "audit_write_failed";
    case DenialReason::denied_by_policy:      return "denied_by_policy";
  }
  return "unknown";
}

/// 拒绝原因 → ErrorCode（**唯一真源**；DSL 路径与 ToolCallExecutor 路径共用）
inline ErrorCode map_denial_to_error_code(DenialReason reason) {
  switch (reason) {
    case DenialReason::not_registered:
      return ErrorCode::ToolNotRegistered;
    case DenialReason::cancelled:
      return ErrorCode::Cancelled;
    case DenialReason::tool_face_not_enabled:
      return ErrorCode::InvalidParams;
    case DenialReason::denied_by_tool_face:
    case DenialReason::denied_by_approval:
    case DenialReason::no_transport:
    case DenialReason::no_policy:
    case DenialReason::missing_metadata:
    case DenialReason::audit_write_failed:
    case DenialReason::denied_by_policy:
      return ErrorCode::PermissionDenied;
  }
  return ErrorCode::Unknown;
}

struct ToolResult;

namespace detail {
// 见文件末尾定义：失败时补齐 canonical wire code（meta.error_code）与 typed mirror；
// 成功时清除残留失败码（ADR-0023 v1.1 D2）。
inline void ensure_error_envelope(ToolResult& r);
inline void apply_extracted_error(ToolResult& r, const ExtractedErrorFields& e);
}  // namespace detail

// 一条工具调用自身的 token 用量（Pi #37）。
// 嵌套调用的用量已由执行器向父级累加进来（见 `agenticdsl/tools/tool_chain.h`），
// 因此这里的值 = 该调用 + 其内部所有子调用。
struct ToolUsage {
  int tokens_in = 0;
  int tokens_out = 0;
};

// 工具执行结果的标准信封 (MVP + P2-P4 扩展)
//
// 设计要点：
// - ok 字段是唯一的状态判定依据 (bool flag), data/meta 不参与判定。
// - data 用于承载工具的实际输出 (结构由工具自身约定)。
// - meta 用于承载 P1 MVP 元数据 (error_code/error_message/trace_id)。
// - error_code / latency_ms / trace_id / metadata (P2-P4) 是 optional,
//   默认 nullopt, 不影响 MVP 兼容性。
//
// 注意: 本阶段不引入 schema 版本号, 不修改 ok/data/meta 语义。
struct ToolResult {
  // === P0 X 阶段 MVP (3 字段, 不可变契约) ===
  bool ok = false;
  nlohmann::json data = nlohmann::json::object();
  nlohmann::json meta = nlohmann::json::object();

  // === Phase 1 Sprint 1a 新增 (P2-P4, 4 个 optional) ===
  // REQ-TR-001: error_code (P2) — 替代 P1 自由 string
  std::optional<ErrorCode> error_code;

  // REQ-TR-002: latency_ms (P3) — 工具执行耗时 (uint64_t milliseconds)
  std::optional<std::uint64_t> latency_ms;

  // REQ-TR-003: trace_id (P3) — 跨会话追踪 ID, 透传到 IInteractionBus
  std::optional<std::string> trace_id;

  // ADR-0037 L2 因果链: parent_trace (P3+, causal-ordering-completion 2026-09-10)
  // 显式声明当前事件的"父任务" trace_id; consumer 用 causal_order() 判定因果关系.
  // 与 trace_id 同模式: std::optional<string>, 顶层 JSON 字段 "parent_trace".
  std::optional<std::string> parent_trace;

  // REQ-TR-004: metadata (P3) — 与 meta 共存, 扩展元数据
  std::optional<nlohmann::json> metadata;

  // === Pi #37 / #38（ADR-0091 §6.1，末尾追加，不改变 ok/data/meta 契约）===
  // #37: 该调用的 token 用量（可为空 —— 一次性工具没有模型调用）。
  std::optional<ToolUsage> usage;
  // #37: 结构化附加信息（任意 JSON，例如嵌套调用的清单）。**不**回填给模型。
  std::optional<nlohmann::json> details;
  // #38: 调用链 ID —— 顶层调用 = `<session>:<tool_call_id>`（无 session 时仅 id），
  //      嵌套/子引擎调用继承父级同一个 ID（thread-local 传播，见 tools/tool_chain.h）。
  std::optional<std::string> chain_id;

  /**
   * @brief 构造成功结果
   * @param d 工具输出数据（移动语义）
   * @param m 可选元数据（移动语义）
   * @return ok=true 的 ToolResult
   */
  static ToolResult success(nlohmann::json d, nlohmann::json m = nlohmann::json::object()) {
    ToolResult r;
    r.ok = true;
    r.data = std::move(d);
    r.meta = std::move(m);
    return r;
  }

  /**
   * @brief 构造失败结果 (P2 ErrorCode enum, Sprint 1a 推荐)
   * @param code 错误码枚举
   * @param msg 错误消息
   * @param m 可选额外元数据（移动语义）
   * @return ok=false 的 ToolResult, error_code 字段 + meta 双写
   */
  static ToolResult error(ErrorCode code,
                          std::string msg,
                          nlohmann::json m = nlohmann::json::object()) {
    ToolResult r;
    r.ok = false;
    // P2 ErrorCode enum 写入 error_code 字段
    r.error_code = code;
    // 同时双写 meta 保持 P1 兼容
    if (!m.is_object()) {
      m = nlohmann::json::object();
    }
    m["error_code"] = detail::error_code_to_string(code);
    m["error_message"] = std::move(msg);
    r.meta = std::move(m);
    return r;
  }

  /**
   * @brief 序列化为 JSON 对象
   * @return 包含 ok/data/meta + 4 个 optional 字段的 JSON
   */
  nlohmann::json to_json() const {
    nlohmann::json j;
    j["ok"] = ok;
    j["data"] = data;
    j["meta"] = meta;

    // P2-P4 optional 字段: 仅在有值时序列化
    if (error_code.has_value()) {
      j["error_code"] = detail::error_code_to_string(*error_code);
    }
    if (latency_ms.has_value()) {
      j["latency_ms"] = *latency_ms;
    }
    if (trace_id.has_value()) {
      j["trace_id"] = *trace_id;
    }
    // ADR-0037 L2 因果链: parent_trace (causal-ordering-completion)
    if (parent_trace.has_value()) {
      j["parent_trace"] = *parent_trace;
    }
    if (metadata.has_value()) {
      j["metadata"] = *metadata;
    }
    // Pi #37 / #38（末尾追加字段；旧消费方只看 ok/data/meta 不受影响）
    if (usage.has_value()) {
      j["usage"] = {{"tokens_in", usage->tokens_in}, {"tokens_out", usage->tokens_out}};
    }
    if (details.has_value()) {
      j["details"] = *details;
    }
    if (chain_id.has_value()) {
      j["chain_id"] = *chain_id;
    }

    // ADR-0023 v1.1 D1/D2：信封不变量（canonical meta.error_code；成功不带失败码；
    // 扩展码不被未知枚举视图覆盖；未知扩展不写误导性的顶层 typed mirror）。
    if (!ok) {
      if (!j["meta"].is_object()) j["meta"] = nlohmann::json::object();
      std::string wire;
      if (auto w = detail::json_path_nonempty_string(j, "meta", "error_code")) {
        wire = *w;
      } else if (auto w = detail::json_nonempty_string(j, "error_code")) {
        wire = *w;
      }
      if (wire.empty()) {
        wire = "Unknown";
        j["meta"]["error_code_normalized"] = true;
      }
      j["meta"]["error_code"] = wire;
      if (detail::string_to_error_code(wire) == ErrorCode::Unknown && wire != "Unknown") {
        j.erase("error_code");
      } else {
        j["error_code"] = wire;
      }
    } else {
      j.erase("error_code");
      if (j["meta"].is_object()) {
        j["meta"].erase("error_code");
        j["meta"].erase("error_code_conflict");
        j["meta"].erase("error_code_normalized");
      }
    }
    return j;
  }

  /**
   * @brief 从 JSON 反序列化 (缺失字段使用默认值, optional 字段为 nullopt)
   * @param j 输入 JSON
   * @return 重建的 ToolResult
   */
  static ToolResult from_json(const nlohmann::json& j) {
    ToolResult r;
    // 缺失字段使用默认值 (ok=false, data/meta 为空对象)
    if (j.is_object()) {
      if (j.contains("ok") && j["ok"].is_boolean()) {
        r.ok = j["ok"].get<bool>();
      }
      if (j.contains("data")) {
        r.data = j["data"];
      } else {
        r.data = j;
      }
      if (j.contains("meta")) {
        r.meta = j["meta"];
      }
      // P3: latency_ms (uint64_t, 验证类型)
      // 接受 number_unsigned 或 number_integer (字面量 250 默认 number_integer)
      if (j.contains("latency_ms") && j["latency_ms"].is_number()) {
        r.latency_ms = j["latency_ms"].get<std::uint64_t>();
      }
      // P3: trace_id (string)
      if (j.contains("trace_id") && j["trace_id"].is_string()) {
        r.trace_id = j["trace_id"].get<std::string>();
      }
      // ADR-0037 L2 因果链: parent_trace (string, 缺值容错)
      if (j.contains("parent_trace") && j["parent_trace"].is_string()) {
        r.parent_trace = j["parent_trace"].get<std::string>();
      }
      // P3: metadata (json, 任意类型)
      if (j.contains("metadata")) {
        r.metadata = j["metadata"];
      }
      // Pi #37: usage（缺失容错；接受 tokens_in/out 或 provider 风格 prompt/completion）
      if (j.contains("usage") && j["usage"].is_object()) {
        const auto& u = j["usage"];
        ToolUsage parsed;
        if (u.contains("tokens_in") && u["tokens_in"].is_number()) {
          parsed.tokens_in = u["tokens_in"].get<int>();
        } else if (u.contains("prompt_tokens") && u["prompt_tokens"].is_number()) {
          parsed.tokens_in = u["prompt_tokens"].get<int>();
        }
        if (u.contains("tokens_out") && u["tokens_out"].is_number()) {
          parsed.tokens_out = u["tokens_out"].get<int>();
        } else if (u.contains("completion_tokens") && u["completion_tokens"].is_number()) {
          parsed.tokens_out = u["completion_tokens"].get<int>();
        }
        r.usage = parsed;
      }
      // Pi #37: details（任意 JSON）
      if (j.contains("details")) {
        r.details = j["details"];
      }
      // Pi #38: chain_id（string）
      if (j.contains("chain_id") && j["chain_id"].is_string()) {
        r.chain_id = j["chain_id"].get<std::string>();
      }

      // ADR-0023 v1.1 D2：字段优先级读取 + canonical 归一化。
      const auto extracted = detail::extract_error_fields(j);
      if (!r.ok) {
        if (!r.meta.is_object()) r.meta = nlohmann::json::object();
        if (!extracted.message.empty() && !r.meta.contains("error_message")) {
          r.meta["error_message"] = extracted.message;
        }
        if (extracted.wire_code.has_value()) {
          r.meta["error_code"] = *extracted.wire_code;
        }
        if (extracted.conflict) {
          r.meta["error_code_conflict"] = extracted.conflict_sources;
        }
      }
    }
    // 非对象 JSON: 返回默认 (ok=false)
    detail::ensure_error_envelope(r);
    return r;
  }
};

namespace detail {

inline void ensure_error_envelope(ToolResult& r) {
  if (!r.meta.is_object()) r.meta = nlohmann::json::object();
  if (r.ok) {
    r.error_code.reset();
    r.meta.erase("error_code");
    r.meta.erase("error_code_conflict");
    r.meta.erase("error_code_normalized");
    return;
  }
  std::string wire;
  if (auto w = json_nonempty_string(r.meta, "error_code")) {
    wire = *w;
  }
  if (wire.empty() && r.error_code.has_value()) {
    wire = error_code_to_string(*r.error_code);
  }
  if (wire.empty()) {
    wire = "Unknown";
    r.meta["error_code_normalized"] = true;
  }
  r.meta["error_code"] = wire;
  r.error_code = string_to_error_code(wire);
}

inline void apply_extracted_error(ToolResult& r, const ExtractedErrorFields& e) {
  r.ok = false;
  if (!r.meta.is_object()) r.meta = nlohmann::json::object();
  if (e.wire_code.has_value()) r.meta["error_code"] = *e.wire_code;
  if (!e.message.empty()) r.meta["error_message"] = e.message;
  if (e.conflict) r.meta["error_code_conflict"] = e.conflict_sources;
  ensure_error_envelope(r);
}

}  // namespace detail

} // namespace agenticdsl
