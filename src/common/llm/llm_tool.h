#ifndef AGENTICDSL_LLM_LLM_TOOL_H
#define AGENTICDSL_LLM_LLM_TOOL_H

// src/common/llm/llm_tool.h
// 功能描述：LLM 工具接口（ILLMTool）与 LLMResult 数据结构
//          LLMParams 已迁移至 llm_config.h 中的统一 LLMConfig（Track 0.1 M1.3）
//          + **流式扩展**（ILLMToolStreaming / LlmDeliveryMode / LlmStreamOutcome）
// 设计依据：track-01-cloud-llm.md M1.3；流式扩展见 change 2026-12-11-dsl-call-realtime-streaming
// 作者：AgenticDSL Track 0.1
// 最后修改日期：2026-06-08

#include <functional>
#include <string>
#include <nlohmann/json.hpp>

// LLMParams 已统一为 LLMConfig 的别名（见 llm_types.h），提供向后兼容
#include "llm_types.h"

namespace agenticdsl {

// LLMParams 已迁移至 llm_config.h 中的统一 LLMConfig，参见 llm_types.h 的 using 声明

// ⚠️ **不得**给本结构加字段：它经 `itool_registry.h` 暴露给 PDK 插件 ⇒ 加字段即改布局 ⇒ ABI 破坏
// （change 2026-12-11-dsl-call-realtime-streaming 的核心约束）。
struct LLMResult {
    bool success = false;
    std::string text;
    std::string error;
    int tokens_generated = 0;
};

/// @brief 一次调用的**交付模式**（逐次语义，不是静态能力声明）
///
/// 为什么必须有它：仓内**「有流接口 ≠ 真流式」**已被实证多次
/// （`LlamaAdapterProvider::generate_stream` 是「先同步取全文再切片」、`HttpLLMAdapter` 是全文后回放）。
/// ⇒ 静态的 `supports_streaming()` 不足以让调用方判断「这次到底是不是边生成边给」；
/// 必须**逐次**报告本次的交付模式。
enum class LlmDeliveryMode {
    kLiveDelta,  ///< 真流式：provider 边生成边交付增量（严格 append-only）
    kOneShot,    ///< 一次性：本次没有增量交付（工具默认实现 / provider 全文后回放 / 缓存命中）
};

/// @brief 流式调用的**结构化结果**
///
/// 刻意保留 `LLMResult` 的成功 / 错误 / token 计数（否则既有错误文本与成本回调会静默丢失），
/// 并额外携带交付模式与取消标志。
struct LlmStreamOutcome {
    bool ok = false;
    std::string error;
    int tokens_generated = 0;
    LlmDeliveryMode mode = LlmDeliveryMode::kOneShot;
    bool cancelled = false;
};

class ILLMTool {
public:
    virtual ~ILLMTool() = default;

    virtual LLMResult generate(const std::string& prompt, const LLMParams& params = {}) = 0;
    virtual bool is_available() const = 0;
    virtual std::string name() const = 0;
};

/// @brief LLM 工具的**流式扩展**（**独立接口** ⇒ `ILLMTool` 的 vtable 一个槽位都不动）
///
/// ⚠️ 为什么不用「给 `ILLMTool` 加虚方法」：那会改 `ILLMTool` 的 vtable 布局 ⇒ 用旧头编译的实现
/// （含独立仓插件）被宿主按新布局调用 ⇒ **槽位错位 / 越界**。
/// `ILLMTool` 经 `itool_registry.h:12` 被 PDK 契约面暴露 ⇒ 它的布局是跨 DSO 事实。
///
/// ⚠️ **实现契约**：
/// 1. `on_chunk` 收到的必须是**严格 append-only 的增量**（delta），**不得**回传累计文本
///    （否则调用方累加会得到重复全文）。回传累计文本的实现 MUST 在自己的适配层做后缀校验，
///    校验不通过就**不要**实现本接口（退回 `kOneShot`）。
/// 2. 实现 MUST 复用既有的请求构造语义（`messages` / `tools` / `model` / 参数合并），
///    **不得**复制一份再各自漂移。
/// 3. 失败 / 取消时，已交付的块**不可撤回**（调用方负责终态语义）。
class ILLMToolStreaming {
public:
    virtual ~ILLMToolStreaming() = default;

    /// @brief 逐块交付增量；返回结构化结果（含交付模式）。
    virtual LlmStreamOutcome generate_stream_delta(
        const std::string& prompt, const LLMParams& params,
        const std::function<void(std::string)>& on_chunk) = 0;
};

} // namespace agenticdsl

#endif // AGENTICDSL_LLM_LLM_TOOL_H
