// src/common/llm/model_catalog_adapter.h
// ModelInfo（src/common/llm/llm_types.h，L1）→ ModelDescriptor（contract 层，L3）。
//
// 为什么需要这一层：目录的数据类型住在 contract 层（L3），而 provider 自述的
// `ModelInfo` 住在 L1。转换 MUST 发生在 L1 ⇒ 不能让 contract 层反向依赖 L1
// （ADR-0021 §3.5 / ADR-0090 §二.4 的分层约束）。
//
// 用途：把 `ILLMProvider::available_models()` 的结果喂给
// `lookup_model(id, provider_models, warn)` 的「provider 自述覆盖」路径。
#pragma once

#include "agenticdsl/contract/model_catalog.h"
#include "common/llm/llm_types.h"

#include <vector>

namespace agenticdsl {

/// 把 provider 自述的模型列表转成目录条目。
///
/// 映射口径：
///   - `id` ← `ModelInfo::name`；`provider` ← `ModelInfo::provider`；
///   - `context_window` ← `ModelInfo::context_window`（0 = 未知，merge 时不覆盖静态表）；
///   - `max_output` ← 0（`ModelInfo` **不携带**该字段 ⇒ 未知）；
///   - 输入模态 ← 能力映射：`Vision` → Image；`Chat`/`Completion`/`ToolUse` → Text；
///     `Embedding` → 不产出输入模态（嵌入模型不消费对话输入）；
///   - 价格 ← 全 0（`ModelInfo` 不携带价格 ⇒ 未知）。
std::vector<ModelDescriptor> to_model_descriptors(
    const std::vector<ILLMProvider::ModelInfo>& models);

}  // namespace agenticdsl
