// tests/test_external_driven_loop_marker.cpp
// 功能描述：ADR-0090 §五 V7 的**源码守卫** —— 迁移期 fallback 形态的固定标记
//          `EXTERNAL_DRIVEN_LOOP` 只能出现在 `examples/agent_loop`，不得进入 harness 路径。
// 设计依据：ADR-0090 §五 V7「迁移期 fallback 形态 examples/agent_loop 退出码 0 且输出含固定标记
//          EXTERNAL_DRIVEN_LOOP；该标记不得出现在 harness 路径输出中」
// 作者：AgenticDSL Pi 对齐 Phase 3 收尾
// 最后修改日期：2026-12-02
//
// 判据为什么这样切（运行期 vs 源码级）：
//   - 运行期「输出里必须有」由 ctest `examples_agent_loop_smoke` 的
//     PASS_REGULAR_EXPRESSION 承担（`Steps executed: 3;EXTERNAL_DRIVEN_LOOP`）。
//   - 运行期「harness 路径输出里不得有」无法用单测经济地断言（harness 不写 stdout，
//     要断言就得把 demo 拉起来跑一遍）。改用**源码级**断言：harness 路径的源码里
//     根本不出现这个字面量 ⇒ 它不可能出现在该路径的任何输出里。
//     这比运行期更强（连「先打印再删」都堵死），且零外部依赖。
//
// 扫描范围：只扫**生产源码根**（src / include / pdk / examples）。
//   - 不扫 docs/ .rddf/ openspec/ tests/：ADR、审稿留痕、提案、测试本身都合法地提到该标记。
//   - 不扫 build*/：构建产物。

#include "catch_amalgamated.hpp"
#include "test_helpers/repo_paths.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr const char* kMarker = "EXTERNAL_DRIVEN_LOOP";

std::string slurp(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

bool contains(const std::string& hay, const std::string& needle) {
  return hay.find(needle) != std::string::npos;
}

/// 递归收集 `root` 下所有**文本**源文件里含 `needle` 的相对路径（相对仓库根）。
std::set<std::string> files_containing(const std::string& root_rel,
                                       const std::string& needle) {
  namespace fs = std::filesystem;
  std::set<std::string> hits;
  const fs::path root = agenticdsl::test::repo_file(root_rel);
  if (!fs::exists(root)) return hits;

  std::vector<fs::path> stack{root};
  while (!stack.empty()) {
    const fs::path cur = stack.back();
    stack.pop_back();
    std::error_code ec;
    if (fs::is_directory(cur, ec)) {
      for (const auto& entry : fs::directory_iterator(cur, ec)) {
        if (ec) break;
        stack.push_back(entry.path());
      }
      continue;
    }
    if (!fs::is_regular_file(cur, ec)) continue;
    const std::string ext = cur.extension().string();
    if (ext != ".cpp" && ext != ".h" && ext != ".hpp" && ext != ".cc" &&
        ext != ".cxx" && ext != ".c") {
      continue;
    }
    if (contains(slurp(cur.string()), needle)) {
      hits.insert(fs::relative(cur, agenticdsl::test::repo_root()).generic_string());
    }
  }
  return hits;
}

}  // namespace

TEST_CASE("ADR-0090 V7: EXTERNAL_DRIVEN_LOOP marker lives only in the legacy example",
          "[pi-adr0090][marker]") {
  // 允许出现该标记的**唯一**文件（迁移期 fallback 形态的示例）。
  const std::string kOwner = "examples/agent_loop/agent_loop.cpp";

  for (const char* root : {"src", "include", "pdk", "examples"}) {
    INFO("scanned root: " << root);
    const auto hits = files_containing(root, kMarker);
    for (const auto& h : hits) {
      INFO("marker found in: " << h);
      // 标记的唯一归属是示例；核心树 / harness / 其它 PDK 插件都不得出现。
      REQUIRE(h == kOwner);
    }
  }
}

TEST_CASE("ADR-0090 V7: harness path never mentions the legacy marker",
          "[pi-adr0090][marker]") {
  // harness 路径 = turn/run 循环的宿主（ADR-0090 §二.4 落点）。
  // 该路径输出里**不得**出现迁移期标记 ⇒ 源码里也不能出现。
  for (const char* rel : {"pdk/chat_session/src/agent_harness.cpp",
                           "pdk/chat_session/src/agent_harness.h",
                           "pdk/chat_session/src/chat_session.cpp",
                           "include/agenticdsl/pdk/chat_session.h"}) {
    INFO("file: " << rel);
    const std::string src = slurp(agenticdsl::test::repo_file(rel));
    REQUIRE_FALSE(src.empty());   // 路径写错时必须红（否则「扫了个空文件」= 假绿）
    REQUIRE_FALSE(contains(src, kMarker));
  }
}

TEST_CASE("ADR-0090 V7: the legacy example still prints the marker",
          "[pi-adr0090][marker]") {
  // 标记必须真的被**打印**（不能只是写在注释里）。
  // 判据：存在一行同时含 `std::cout` 与该标记。
  const std::string src = slurp(agenticdsl::test::repo_file("examples/agent_loop/agent_loop.cpp"));
  REQUIRE_FALSE(src.empty());

  bool printed = false;
  std::istringstream lines(src);
  std::string line;
  while (std::getline(lines, line)) {
    if (contains(line, "std::cout") && contains(line, kMarker)) {
      printed = true;
      break;
    }
  }
  REQUIRE(printed);
}
