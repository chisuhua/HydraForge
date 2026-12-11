// include/agenticdsl/contract/itool_registry_streaming.h
// 功能描述：工具注册表的**流式扩展接口**（change 2026-12-11-dsl-call-realtime-streaming，Q2①）
//
// 决策来源：作者 2026-12-11 裁决 **Q2① = 新增独立可选接口**（既有 `IToolRegistry` 的 vtable
// **一个槽位都不动**）—— 理由见 `tools/doc_metrics` 之外的裁决记录：
//   · 追加虚方法会改 vtable 布局 ⇒ **旧实现对象被调用新方法** ⇒ 越界 / 错误分派；
//   · 若把新方法插在 `call_llm_tool` 之后 ⇒ `set_cost_callback` 的槽位**移动**；
//   · `PluginInfo` 的 ABI V1/V2 **不描述 C++ vtable 版本**；
//   · `tests/test_sync_pdk_contract.sh` 只查 17 头 + include 清单，**不查**跨版本二进制兼容。
//
// ⚠️ **本头不进 `PDK_CONTRACT_DEPS`**：它是**宿主侧**的扩展点 —— 独立仓插件既不需要实现它、
//   也不因它的存在而改变任何布局 ⇒ 清单保持 17 头不变 ⇒ 旧插件零影响。
//
// 使用方式：调用方用 `dynamic_cast` 探测（探测失败 ⇒ 走既有 `call_llm_tool` 路径 ⇒ 自然降级）。
#ifndef AGENTICDSL_CONTRACT_ITOOL_REGISTRY_STREAMING_H
#define AGENTICDSL_CONTRACT_ITOOL_REGISTRY_STREAMING_H

#include <functional>
#include <string>

#include "common/llm/llm_tool.h"  // LlmStreamOutcome / LlmDeliveryMode / LLMParams

namespace agenticdsl {

/// @brief 工具注册表的**流式扩展**（可选实现 ⇒ 既有实现零改动）
///
/// 语义：`call_llm_tool_stream` 与既有 `call_llm_tool` 的区别只在**交付方式** ——
/// 前者在 LLM 工具支持时**边生成边**回调增量（`mode = kLiveDelta`），
/// 否则**一次性**回调全文（`mode = kOneShot`）⇒ 调用方**必须**看 `mode` 判断是否实时。
///
/// ⚠️ 调用方责任（终态语义见 ADR-0072 amendment §D3 与本 change 的 spec）：
///   · 回调收到的是**增量（delta）**，不是累计文本 ⇒ 调用方负责累加；
///   · 失败 / 取消时**已交付的块不可撤回**；
///   · 「是否真的实时」由 `mode` 判定，**不得**由「有没有这个接口」判定。
class IToolRegistryStreaming {
public:
    virtual ~IToolRegistryStreaming() = default;

    /// @brief 以流式方式调用一个 LLM 工具
    /// @param on_chunk 增量回调（严格 append-only；不可撤回）
    /// @return 结构化结果（含交付模式、错误、token 计数、取消标志）
    virtual LlmStreamOutcome call_llm_tool_stream(
        const std::string& name, const std::string& prompt, const LLMParams& params,
        const std::function<void(std::string)>& on_chunk) = 0;

    /// @brief 该 LLM 工具**是否**支持真流式（静态能力提示，**不可**替代逐次的 `mode`）
    virtual bool supports_llm_streaming(const std::string& name) const = 0;
};

/// @brief 探测 helper：注册表是否实现了流式扩展
///
/// 既有实现（独立仓插件、mock）**不实现** `IToolRegistryStreaming` ⇒ 返回 `nullptr`
/// ⇒ 调用方自然走既有路径 ⇒ **零行为变化**。
template <typename RegistryT>
inline IToolRegistryStreaming* as_streaming_registry(RegistryT& registry) {
    return dynamic_cast<IToolRegistryStreaming*>(&registry);
}

}  // namespace agenticdsl

#endif  // AGENTICDSL_CONTRACT_ITOOL_REGISTRY_STREAMING_H
