// src/common/tools/free_text_tool_call.cpp
// 自由文本工具调用解析的实现（ADR-0091 §二.4 fallback 路径的唯一实现）。
//
// 迁移说明：本文件的逻辑原样搬自 `pdk/loop_agent/src/pdk_entry.cpp` 的
// `parse_react_decision`（三级 fallback 解析器）；该函数已改为委托本实现，
// 因此**插件与 harness 共用同一份代码**（ADR-0091 §二.4 的 fallback 路径
// 需要在 harness turn 体里也可用 —— 见 `include/agenticdsl/tools/free_text_tool_call.h`
// 的「为什么下沉到公共层」）。
//
// ⚠️ 语义保持逐字一致（L1 的 `name`/`tool` 非字符串时抛 type_error）——
//    调用方（harness）已 try/catch 兜底，插件侧行为不变。

#include "agenticdsl/tools/free_text_tool_call.h"

#include <atomic>
#include <regex>
#include <utility>

namespace agenticdsl {

namespace {
/// ADR-0091 §二.7.3 的 spy 挂钩：解析器调用计数（原子，多线程安全）。
std::atomic<std::uint64_t> g_free_text_parse_count{0};
}  // namespace

std::uint64_t free_text_parse_count() {
  return g_free_text_parse_count.load(std::memory_order_relaxed);
}

void reset_free_text_parse_count() {
  g_free_text_parse_count.store(0, std::memory_order_relaxed);
}

FreeTextToolCall parse_free_text_tool_call(const std::string& response) {
  g_free_text_parse_count.fetch_add(1, std::memory_order_relaxed);
  FreeTextToolCall out;

  // --- L1: 整体 JSON ---
  // 两种常见格式：
  //   {"name": "...", "arguments": {...}}  (OpenAI function_call)
  //   {"tool": "...", "args": {...}}
  try {
    auto j = nlohmann::json::parse(response);
    if (j.is_object()) {
      if (j.contains("name") && j.contains("arguments")) {
        nlohmann::json args = j["arguments"];
        if (args.is_string()) {
          try {
            args = nlohmann::json::parse(args.get<std::string>());
          } catch (...) {
            args = {{"input", j["arguments"].get<std::string>()}};
          }
        }
        out.is_tool_call = true;
        out.tool_name = j["name"].get<std::string>();
        out.arguments = std::move(args);
        out.response = response;
        return out;
      }
      if (j.contains("tool") && j.contains("args")) {
        nlohmann::json args = j["args"];
        out.is_tool_call = true;
        out.tool_name = j["tool"].get<std::string>();
        out.arguments = args.is_string()
                            ? nlohmann::json{{"input", args.get<std::string>()}}
                            : args;
        out.response = response;
        return out;
      }
    }
  } catch (const nlohmann::json::parse_error&) {
    // L1 失败 → fall through to L2
  }

  // --- L2: XML 标签 ---
  {
    static const std::regex xml_re(
        R"(<tool>([^<]+)</tool>\s*<args>(\{[\s\S]*?\}|[^<]+)</args>)");
    std::smatch m;
    if (std::regex_search(response, m, xml_re)) {
      std::string tool = m[1].str();
      std::string args_str = m[2].str();
      nlohmann::json args;
      try {
        args = nlohmann::json::parse(args_str);
      } catch (...) {
        args = {{"input", args_str}};
      }
      out.is_tool_call = true;
      out.tool_name = std::move(tool);
      out.arguments = std::move(args);
      out.response = response;
      return out;
    }
  }

  // --- L3: 自然语言 → final fallback ---
  // 含 "Final Answer:" → 取后续文本；否则原响应文本
  std::string final_text = response;
  {
    static const std::regex final_re(R"(Final Answer:\s*(.*))",
                                     std::regex::icase | std::regex::ECMAScript);
    std::smatch m;
    if (std::regex_search(response, m, final_re)) {
      final_text = m[1].str();
    }
  }

  out.is_tool_call = false;
  out.tool_name = "finish";
  out.arguments = final_text;  // ⚠️ 字符串（与既有 `action_args` 语义一致）
  out.response = final_text;
  return out;
}

}  // namespace agenticdsl
