// include/agenticdsl/tools/free_text_tool_call.h
// 自由文本工具调用解析（ADR-0091 §二.4 的 `free_text` fallback 路径）。
//
// 为什么下沉到公共层：
//   解析逻辑此前只存在于 `pdk/loop_agent` 插件的**匿名 namespace**
//   （`parse_react_decision`）⇒ harness turn 体（PDK）拿不到它，
//   而 ADR-0091 §二.4 要求「能力表判定不支持时走自由文本 fallback」
//   —— 在 harness 路径上根本无路可走。
//   下沉后**插件与 harness 共用同一份实现**（不是两份拷贝 ⇒ 不会出现
//   「同一解析器两份、无退出判据」的过渡期问题）。
//
// 语义与迁移前的 `parse_react_decision` **逐字一致**（该函数已改为委托本头）。
#pragma once

#include <nlohmann/json.hpp>

#include <string>

namespace agenticdsl {

/// 自由文本解析的结果。
struct FreeTextToolCall {
  /// true = 解析出一次工具调用；false = 模型给的是最终回答。
  bool is_tool_call = false;
  /// 工具名。L1/L2 = 模型写的工具名；L3（最终回答）= `"finish"`（与既有实现一致）。
  std::string tool_name;
  /// 参数：L1/L2 = JSON **对象**；L3 = 最终回答**字符串**（与既有实现一致）。
  nlohmann::json arguments = nlohmann::json::object();
  /// L1/L2 = 原始响应；L3 = 抽取出的最终回答文本。
  std::string response;
};

/// 三级 fallback 解析：L1 整体 JSON → L2 XML 标签 → L3 自然语言最终回答。
///
/// - L1：`{"name": ..., "arguments": {...}}` 或 `{"tool": ..., "args": {...}}`
///   （`arguments`/`args` 是字符串时：能解析成 JSON 就用，否则包成 `{"input": <str>}`）。
/// - L2：`<tool>NAME</tool> <args>{...}</args>`。
/// - L3：含 `Final Answer:` ⇒ 取其后文本；否则整段响应即最终回答。
///
/// ⚠️ 与迁移前一致：L1 的 `name`/`tool` 字段**不是字符串**时抛
/// `nlohmann::json::type_error`（调用方需自行兜底；harness 侧已 try/catch）。
FreeTextToolCall parse_free_text_tool_call(const std::string& response);

/// ADR-0091 §二.7.3 的可观测性挂钩：自由文本解析器的**调用计数**。
///
/// 用途：断言「原生路径绝不触碰自由文本解析器」= §二.6「不得静默降级」的可观测形式
/// （V7 判据要求用 spy 断言解析器未被调用）。
/// ⚠️ 生产路径**不读**它（只有测试读）；写入是原子的（多线程安全）。
std::uint64_t free_text_parse_count();

/// 复位计数（测试用）。
void reset_free_text_parse_count();

}  // namespace agenticdsl
