// src/common/llm/model_catalog_adapter.cpp
// ModelInfo（L1）→ ModelDescriptor（contract 层 L3）的转换实现。
// 设计依据：openspec/changes/2026-12-01-model-catalog-minimal/design.md §一

#include "common/llm/model_catalog_adapter.h"

namespace agenticdsl {

std::vector<ModelDescriptor> to_model_descriptors(
    const std::vector<ILLMProvider::ModelInfo>& models) {
  std::vector<ModelDescriptor> out;
  out.reserve(models.size());
  for (const auto& m : models) {
    ModelDescriptor d;
    d.id = m.name;
    d.provider = m.provider;
    d.context_window = m.context_window;
    // max_output / price：ModelInfo 不携带 ⇒ 留 0（= 未知）。
    // merge 时 0 不覆盖静态表的取值（见 model_catalog.h::lookup_model）。
    bool has_text = false;
    bool has_image = false;
    for (auto cap : m.capabilities) {
      switch (cap) {
        case ILLMProvider::ModelCapability::Vision:
          if (!has_image) {
            d.input_modalities.push_back(ModelModality::Image);
            has_image = true;
          }
          break;
        case ILLMProvider::ModelCapability::Chat:
        case ILLMProvider::ModelCapability::Completion:
        case ILLMProvider::ModelCapability::ToolUse:
          // 多个能力可能都映射到 Text（如 Chat + ToolUse）⇒ 只记一次。
          if (!has_text) {
            d.input_modalities.push_back(ModelModality::Text);
            has_text = true;
          }
          break;
        case ILLMProvider::ModelCapability::Embedding:
          // 嵌入模型不消费对话输入 ⇒ 不产出输入模态。
          break;
        default:
          break;
      }
    }
    out.push_back(std::move(d));
  }
  return out;
}

}  // namespace agenticdsl
