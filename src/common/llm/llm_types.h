#ifndef AGENTICDSL_LLM_LLM_TYPES_H
#define AGENTICDSL_LLM_LLM_TYPES_H

// 文件头注释
// 功能描述：LLM 公共类型（LLMError / Result / IGenerationStream / ILLMProvider）
//          新版流式 LLM 接口（ADR-0001）入口头文件
//          Phase 1 新增: ModelCapability / ModelInfo / available_models() (Sprint 0)
// 设计依据：ADR-0001（ILLMProvider 流式接口）、track-01-cloud-llm.md M1.3
//          Phase 1 Sprint 0: Plugin Stub 验证 (K1 决策, ADR-0034 plugin-candidate)
// 作者：AgenticDSL Track 0.1 + Phase 1 Sprint 0
// 最后修改日期：2026-06-16

#include "llm_config.h"

// 原生工具协议的数据形状已下沉到 L3 契约层（ADR-0090 §二.4）。
// 位置必须在 namespace 之外，否则内层 `namespace agenticdsl` 会嵌套成 agenticdsl::agenticdsl。
#include "agenticdsl/contract/llm_protocol.h"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>
#include <optional>
#include <chrono>
#include <stop_token>
#include <sstream>
#include <utility>
#include <cstdint>
#include <expected>

namespace agenticdsl {

struct LLMError {
  enum class Code {
    NetworkError,
    RateLimited,
    AuthenticationError,
    Cancelled,
    InvalidRequest,
    ServerError,
    ContextOverflow,
    Unknown
  };

  Code code = Code::Unknown;
  std::string message;
  std::optional<std::chrono::seconds> retry_after;

  LLMError() = default;
  LLMError(Code c, std::string msg) : code(c), message(std::move(msg)) {}
  LLMError(Code c, std::string msg, std::chrono::seconds retry)
      : code(c), message(std::move(msg)), retry_after(retry) {}

  bool retryable() const {
    return code == Code::NetworkError || code == Code::RateLimited ||
           code == Code::ServerError;
  }
};

class IGenerationStream {
public:
  virtual ~IGenerationStream() = default;
  virtual std::optional<std::string> next(std::stop_token token) = 0;
  virtual bool is_active() const = 0;
  /// 流结束（is_active() == false）后调用，返回错误（若有）。
  /// 成功完成的流返回 nullopt。
  virtual std::optional<LLMError> error() const { return std::nullopt; }
};

// LLMParams 已迁移至 llm_config.h 中的统一 LLMConfig
// 为保持向后兼容，保留 LLMParams 作为别名
// 注意：LLMConfig 字段集是 LLMParams 的超集
using LLMParams = LLMConfig;

// ===== 原生工具协议承载（ADR-0091 §二.1，2026-11-28）=====
// 背景：旧抽象只有 `prompt` + `text`，无法表达 role/tool 消息与 tool_calls，
// 原生 function calling 因此结构上不可达（ADR-0091 §一.1）。
//
// 2026-11-29（ADR-0090 §二.4）：`ChatMessage` / `ToolCall` / `ToolSpec` 三个**纯数据
// 结构**已下沉到 L3 契约层 `agenticdsl/contract/llm_protocol.h`（harness 需要它们，
// 而 PDK 公开头不得直接 include common/llm/*）。此处反向 include 以保持既有
// includer（92 个 TU）零改动；本文件所有历史用法不变。

struct GenerationRequest {
  std::string prompt;                 // 兼容旧路径：单条 user 消息
  LLMParams params;
  // 非空时**优先于** prompt（原生协议路径用 messages 表达完整对话，
  // 含 role:"assistant" + role:"tool" 的回填）。
  std::vector<ChatMessage> messages;
  // 工具声明集；空 = 不下发 tools 字段（= 旧行为）。
  std::vector<ToolSpec> tools;

  GenerationRequest() = default;
  explicit GenerationRequest(std::string p) : prompt(std::move(p)) {}
};

struct GenerationResult {
  std::string text;
  int prompt_tokens = 0;
  int completion_tokens = 0;
  std::string finish_reason;
  // 原生 tool_calls（可能为空）。text 为空而 tool_calls 非空是**正常**情况
  // （模型选择调工具而非回答），调用方不得把空 text 当成错误。
  std::vector<ToolCall> tool_calls;
  // Phase 4.2 / #48：路由结果（routing provider 填；未装配 ⇒ 全空）。
  RoutingOutcome routing;
};

class ILLMProvider {
public:
  virtual ~ILLMProvider() = default;

  virtual std::expected<GenerationResult, LLMError>
      generate(const GenerationRequest& req, std::stop_token token) = 0;

  virtual std::unique_ptr<IGenerationStream>
      generate_stream(const GenerationRequest& req, std::stop_token token) = 0;

  // === Phase 1 Sprint 0 新增: Runtime 数据抽象 (非 Plugin 实现) ===
  // Phase 1 Plugin Stub 验证: ModelCapability enum + available_models() 函数
  // Plugin 端通过 available_models() 拿到 Runtime 暴露的模型列表,
  // 路由决策由 Plugin 内部逻辑完成 (见 Sprint 0 examples/phase1_model_router_plugin/)
  // 默认实现: 返回空 vector, MockLLMProvider/CloudAdapter 可选择 override

  /// 模型能力标签 (Phase 1 Sprint 0 新增, Runtime 数据模型)
  enum class ModelCapability {
    Chat,        // 对话生成
    Completion,  // 文本补全
    Embedding,   // 向量嵌入
    ToolUse,     // 工具调用
    Vision,      // 视觉输入
    ToolUseStreaming,  // 流式口能承载 tool_calls delta（独立于 ToolUse）
  };

  /// 模型元信息 (Runtime 暴露给 Plugin 的数据)
  struct ModelInfo {
    std::string name;                // 模型唯一标识 (e.g. "mock-llm-v1", "gpt-4")
    std::vector<ModelCapability> capabilities;  // 支持的能力
    std::int64_t context_window = 0;  // 上下文窗口大小 (tokens)
    std::string provider;             // 提供方 (e.g. "mock", "openai", "llama.cpp")

    ModelInfo() = default;
    ModelInfo(std::string n,
              std::vector<ModelCapability> caps,
              std::int64_t ctx = 0,
              std::string prov = "unknown")
        : name(std::move(n)),
          capabilities(std::move(caps)),
          context_window(ctx),
          provider(std::move(prov)) {}
  };

  /// 返回当前 provider 注册的所有模型
  /// REQ-ICC-004: pure virtual — 所有 ILLMProvider 子类 MUST override
  /// (Phase 5 ILLMProvider Call Chain V2, 2026-07-09)
  virtual std::vector<ModelInfo> available_models() const = 0;
};

/// ADR-0091 §二.7.4：能力表（`available_models()`）→ **装配期能力位**。
///
/// 这是能力位的**唯一**合法产生方式（能力表是唯一触发源，ADR-0091 §二.4）：
/// 任一模型宣告 `ToolUse` ⇒ true；否则 false。
/// ⚠️ 禁止从配置文件 / 环境变量直填能力位 —— 那会让「能力表」退化成装饰品。
///
/// 已知口径（ADR-0091 §二.4 / §二.7.4）：
/// - cloud adapter 宣告 `ToolUse` ⇒ true（原生协议路径）。
/// - llama / http（本地）adapter 只宣告 `Chat` + `Completion` ⇒ false（free_text 路径）。
/// - 空能力表 ⇒ false（没有模型宣告支持 ⇒ 不走原生协议）。
inline bool native_tool_capability(const std::vector<ILLMProvider::ModelInfo>& models) {
  for (const auto& m : models) {
    for (const auto cap : m.capabilities) {
      if (cap == ILLMProvider::ModelCapability::ToolUse) return true;
    }
  }
  return false;
}

/// `coding-agent-toolcall-streaming` AC-1：流式工具调用能力位（独立于 `ToolUse`）。
/// 唯一触发源同样是能力表（ADR-0091 §二.7.4）；不得从配置/环境直填。
inline bool native_tool_streaming_capability(
    const std::vector<ILLMProvider::ModelInfo>& models) {
  for (const auto& m : models) {
    for (const auto cap : m.capabilities) {
      if (cap == ILLMProvider::ModelCapability::ToolUseStreaming) return true;
    }
  }
  return false;
}

inline std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> result;
  std::istringstream iss(s);
  std::string word;
  while (iss >> word) {
    result.push_back(word);
  }
  return result;
}

} // namespace agenticdsl

#endif