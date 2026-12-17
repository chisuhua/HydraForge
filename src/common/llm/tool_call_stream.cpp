// src/common/llm/tool_call_stream.cpp
// 功能描述：tool_call 片段聚合器实现
// 设计依据：.rddf/improvements/coding-agent-toolcall-streaming.md (AC-4/AC-7)
// 作者：AgenticDSL coding-agent-toolcall-streaming
// 最后修改日期：2026-12-16
#include "tool_call_stream.h"

#include <nlohmann/json.hpp>

namespace agenticdsl {

void ToolCallAggregator::apply_chunk(const ToolCallChunk& chunk) {
  if (failed_) return;
  const int idx = chunk.has_index ? chunk.index : 0;
  auto it = slots_.find(idx);
  if (it == slots_.end()) {
    Slot slot;
    slot.id = chunk.id;
    slot.name = chunk.name;
    slot.arguments = chunk.arguments;
    slots_.emplace(idx, std::move(slot));
    return;
  }
  Slot& slot = it->second;
  // AC-7 ④：缺 index 且 id 与当前槽位冲突 ⇒ 不得拼进同一槽位。
  if (!chunk.has_index && !chunk.id.empty() && !slot.id.empty() &&
      slot.id != chunk.id) {
    failed_ = true;
    return;
  }
  if (!chunk.id.empty()) {
    if (slot.id.empty()) {
      slot.id = chunk.id;
    } else if (slot.id != chunk.id) {
      failed_ = true;
      return;
    }
  }
  if (!chunk.name.empty()) {
    if (slot.name.empty()) slot.name = chunk.name;
  }
  slot.arguments += chunk.arguments;
}

std::optional<std::vector<ToolCall>> ToolCallAggregator::finish() {
  if (failed_) return std::nullopt;
  std::vector<ToolCall> out;
  out.reserve(slots_.size());
  for (auto& [idx, slot] : slots_) {
    (void)idx;
    if (slot.id.empty() || slot.name.empty()) return std::nullopt;
    if (!slot.arguments.empty()) {
      try {
        auto parsed = nlohmann::json::parse(slot.arguments);
        (void)parsed;
      } catch (...) {
        return std::nullopt;
      }
    }
    ToolCall call;
    call.id = slot.id;
    call.name = slot.name;
    call.arguments = slot.arguments;
    out.push_back(std::move(call));
  }
  return out;
}

}  // namespace agenticdsl
