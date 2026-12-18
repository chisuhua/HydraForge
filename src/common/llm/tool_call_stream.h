// src/common/llm/tool_call_stream.h
// 功能描述：L1 私有 tool_call 片段 SPI + SSE 片段聚合器
//          形态参照 include/agenticdsl/contract/itool_registry_streaming.h
//          （dynamic_cast + 链内能力查询两件套）。
// 设计依据：.rddf/improvements/coding-agent-toolcall-streaming.md
// 作者：AgenticDSL coding-agent-toolcall-streaming
// 最后修改日期：2026-12-16
#ifndef AGENTICDSL_LLM_TOOL_CALL_STREAM_H
#define AGENTICDSL_LLM_TOOL_CALL_STREAM_H

#include "agenticdsl/contract/llm_protocol.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace agenticdsl {

/// 一个 tool_call 增量片段（SSE delta.tool_calls[] 的一项）。
struct ToolCallChunk {
  int index = 0;
  bool has_index = true;  // 缺 index 时默认槽位 0，但需保留「缺失」以判冲突
  std::string id;
  std::string name;
  std::string arguments;
};

/// L1 私有可选 SPI（不进 PDK 发布清单）。
/// 两件套：next_chunk() 取片段；supports_tool_call_chunks() 做链内查询。
/// finish_reason() 为附加元数据（默认 nullopt）；包装流须一并转发。
class IToolCallChunkStream {
 public:
  virtual ~IToolCallChunkStream() = default;
  virtual std::optional<ToolCallChunk> next_chunk() = 0;
  virtual bool supports_tool_call_chunks() const = 0;
  virtual std::optional<std::string> finish_reason() const { return std::nullopt; }
};

/// L1 私有可选「实时片段监听」接口（与 `IToolCallChunkStream` 分开 —— 不改它的方法集）。
/// 两件套：supports_tool_call_chunk_listener() 做链内能力查询；
///         set_tool_call_chunk_listener() 注册回调（空 function = 取消）。
/// 语义：片段到达时（`next()` 消费 SSE 事件时）在**调用 `next()` 的线程**上同步回调；
/// 未注册监听者时行为逐字不变。
class IToolCallChunkStreamListener {
 public:
  virtual ~IToolCallChunkStreamListener() = default;
  /// 链内能力查询：内层是否真的接受监听回调（包装流须向下递归转发）。
  virtual bool supports_tool_call_chunk_listener() const = 0;
  /// 注册回调（空 function = 取消）。
  virtual void set_tool_call_chunk_listener(
      std::function<void(const ToolCallChunk&)> listener) = 0;
};

/// 按 index 聚合 tool_call 片段；协议完整性失败返回 nullopt（AC-7）。
class ToolCallAggregator {
 public:
  void apply_chunk(const ToolCallChunk& chunk);
  std::optional<std::vector<ToolCall>> finish();

 private:
  struct Slot {
    std::string id;
    std::string name;
    std::string arguments;
  };
  std::map<int, Slot> slots_;
  bool failed_ = false;
};

}  // namespace agenticdsl

#endif  // AGENTICDSL_LLM_TOOL_CALL_STREAM_H
