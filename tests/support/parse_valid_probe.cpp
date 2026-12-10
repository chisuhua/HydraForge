// tests/support/parse_valid_probe.cpp
// 功能描述：Evidence Gate 的 `parse_valid` 判定器（change 2026-12-10-evidence-gate-real-3model-baseline）
//
// 为什么需要它：ADR-0074 把 `parse_valid` 定义为「LLM 输出能**解析为 ParsedGraph**」，
// 而原本规划的 `tests/golden_suite/scorer.cpp` 从未落地。用正则/启发式近似会**改变被测量的量** ——
// 结论将建立在「近似器」而非「产品真能解析」上。⇒ 这里直接调**项目自己的** MarkdownParser。
//
// 用法：
//   ./parse_valid_probe < input.jsonl > output.jsonl
//   （INPUT  每行：{"id": "...", "text": "..."}，正则表达式语义：未知字段忽略）
//   （OUTPUT 每行：{"id": "...", "parse_valid": bool, "node_count": N, "error": "..."}）
//
// 判定：`parse()` 不抛异常 **且** 产出的图**非空** ⇒ parse_valid = true。
//       「合法但空图」算失败 —— 与 ADR-0074 的「能解析为图」一致（空图无法执行任何节点）。
//
// ⚠️ 退出码：0 = 正常跑完（**不代表全部 parse_valid**，判定在输出里）；2 = 用法/IO 错误。
#include <iostream>
#include <string>

#include <nlohmann/json.hpp>

#include "modules/parser/markdown_parser.h"

int main(int argc, char** argv) {
  if (argc > 1) {
    std::cerr << "usage: parse_valid_probe < input.jsonl > output.jsonl\n";
    return 2;
  }

  agenticdsl::MarkdownParser parser;
  std::string line;
  while (std::getline(std::cin, line)) {
    if (line.empty()) continue;

    nlohmann::json in;
    try {
      in = nlohmann::json::parse(line);
    } catch (const std::exception& e) {
      // 输入本身坏 ⇒ 明确报出来（不静默丢弃，否则样本数会悄悄变少）
      nlohmann::json out = {{"id", ""}, {"parse_valid", false}, {"node_count", 0},
                            {"error", std::string("bad_input_json: ") + e.what()}};
      std::cout << out.dump() << "\n";
      continue;
    }

    const std::string id = in.value("id", std::string{});
    const std::string text = in.value("text", std::string{});

    nlohmann::json out = {{"id", id}, {"parse_valid", false}, {"node_count", 0}, {"error", ""}};
    try {
      auto graph = parser.parse(text);
      const std::size_t n = graph.nodes.size();
      out["node_count"] = n;
      if (n == 0) {
        // 「能 parse 但没产出任何节点」不能算有效 —— 空图在运行时无法执行
        out["parse_valid"] = false;
        out["error"] = "empty_graph";
      } else {
        out["parse_valid"] = true;
      }
    } catch (const std::exception& e) {
      out["parse_valid"] = false;
      out["error"] = std::string("parse_error: ") + e.what();
    } catch (...) {
      out["parse_valid"] = false;
      out["error"] = "parse_error: unknown";
    }
    std::cout << out.dump() << "\n";
  }
  return 0;
}
