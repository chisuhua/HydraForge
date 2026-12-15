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
      // fix-bridge: PDK 工具 (pdk_entry.cpp error_result) 顶层 "error" 字段
      // 桥接到 meta.error_message (NodeExecutor::handle_tool_errors 读取此字段);
      // 已有 meta.error_message 优先 (P1 ToolResult::error() path 兼容).
      if (j.contains("error") && j["error"].is_string() &&
          !r.meta.contains("error_message")) {
        r.meta["error_message"] = j["error"].get<std::string>();
      }
      // P2: error_code (容错 string → ErrorCode 解析, 未知 → Unknown)
      if (j.contains("error_code") && j["error_code"].is_string()) {
        r.error_code = detail::string_to_error_code(j["error_code"].get<std::string>());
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
    }
    // 非对象 JSON: 返回默认 (ok=false)
    return r;
  }
};

} // namespace agenticdsl
