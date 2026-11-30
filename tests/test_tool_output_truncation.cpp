// tests/test_tool_output_truncation.cpp
// #39 / ADR-0091 §二.2.5：工具输出截断契约（50KB / 2000 行先到者 + 落盘 + 标记）。
//
// 覆盖：
//  - 未超限 ⇒ 原样返回（无标记、不落盘）
//  - 超字节 / 超行 / 单行超长 ⇒ 截断（按完整行切，单行超长才硬切）
//  - 落盘：文件名规则 `<root>/<session>/tool-<seq>-<tool>.txt` + 净化 + 文件内容完整
//  - PathPolicy 拒绝 ⇒ 不落盘（并给出原因）；`dump_root` 空 ⇒ 只截断不落盘
//  - executor 集成：长输出工具 ⇒ 回填消息被截断 + `result.meta` 结构化记账
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/policy/path_policy.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "agenticdsl/tools/tool_output_truncation.h"
#include "common/tools/registry.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>

namespace {

class TempDir {
 public:
  TempDir() {
    path_ = std::filesystem::temp_directory_path() /
            ("hf_trunc_" + std::to_string(
                              std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(path_);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

std::string make_lines(std::size_t count, std::size_t line_len = 10) {
  std::string out;
  for (std::size_t i = 0; i < count; ++i) {
    out += std::string(line_len, 'x');
    out += '\n';
  }
  return out;
}

std::string read_file(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

}  // namespace

TEST_CASE("truncation: text under both limits passes through unchanged",
          "[tool-truncation][limit]") {
  const std::string text = make_lines(5);
  const auto r = agenticdsl::truncate_tool_output(text, {}, 1, "fs/read", "s1");
  REQUIRE_FALSE(r.truncated);
  REQUIRE(r.text == text);
  REQUIRE(r.dump_path.empty());
  REQUIRE(r.original_bytes == text.size());
  REQUIRE(r.kept_bytes == text.size());
}

TEST_CASE("truncation: exceeding bytes truncates, dumps, and marks",
          "[tool-truncation][bytes][dump]") {
  TempDir tmp;
  agenticdsl::ToolOutputLimit limit;
  limit.max_bytes = 1024;      // 缩小阈值便于测试（契约默认 50KB）
  limit.max_lines = 10000;
  limit.dump_root = tmp.path().string();

  const std::string text = make_lines(500);   // 5000B > 1024B
  const auto r = agenticdsl::truncate_tool_output(text, limit, 7, "fs/read", "sess-A");

  REQUIRE(r.truncated);
  REQUIRE(r.original_bytes == text.size());
  REQUIRE(r.kept_bytes <= limit.max_bytes);
  // 标记行必须给出「原始规模 + 落盘路径」
  REQUIRE(r.text.find("[TRUNCATED: original=") != std::string::npos);
  REQUIRE(r.text.find("full=") != std::string::npos);

  // 文件名规则：<root>/<session>/tool-<seq>-<tool>.txt（tool 名中的 '/' 被净化）
  const auto expected = tmp.path() / "sess-A" / "tool-007-fs_read.txt";
  REQUIRE(r.dump_path == expected.string());
  REQUIRE(std::filesystem::exists(expected));
  // 落盘内容 = **完整**原始输出（不是截断后的）
  REQUIRE(read_file(expected) == text);
}

TEST_CASE("truncation: exceeding lines truncates even when bytes are small",
          "[tool-truncation][lines]") {
  agenticdsl::ToolOutputLimit limit;
  limit.max_bytes = 10 * 1024 * 1024;   // 字节不是约束
  limit.max_lines = 3;

  const std::string text = make_lines(10);
  const auto r = agenticdsl::truncate_tool_output(text, limit, 1, "t", "s");

  REQUIRE(r.truncated);
  REQUIRE(r.kept_lines == 3);
  REQUIRE(r.dump_path.empty());                       // 未配 dump_root ⇒ 不落盘
  REQUIRE(r.text.find("full=not dumped") != std::string::npos);
}

TEST_CASE("truncation: a single oversized line is hard-cut at the byte limit",
          "[tool-truncation][edge]") {
  agenticdsl::ToolOutputLimit limit;
  limit.max_bytes = 100;
  limit.max_lines = 1000;

  const std::string text(5000, 'y');   // 无换行
  const auto r = agenticdsl::truncate_tool_output(text, limit, 1, "t", "s");

  REQUIRE(r.truncated);
  REQUIRE(r.kept_bytes == 100);   // 硬切（没有完整行可保留）
  REQUIRE(r.text.rfind("yyyy", 0) == 0);
}

TEST_CASE("truncation: filename components are sanitized (no traversal, no subdirs)",
          "[tool-truncation][sanitize]") {
  TempDir tmp;
  agenticdsl::ToolOutputLimit limit;
  limit.max_bytes = 16;
  limit.dump_root = tmp.path().string();

  const std::string text = make_lines(50);
  // session_id 含 '..' 与分隔符；工具名含 '/' —— 都必须变成 '_'
  const auto r = agenticdsl::truncate_tool_output(text, limit, 1, "../evil/tool", "../../etc");

  REQUIRE(r.truncated);
  REQUIRE(r.dump_path.find("..") == std::string::npos);
  // 落盘文件仍在 dump_root 之下
  REQUIRE(r.dump_path.rfind(tmp.path().string(), 0) == 0);
  REQUIRE(std::filesystem::exists(r.dump_path));
}

TEST_CASE("truncation: PathPolicy rejection skips the dump and reports why",
          "[tool-truncation][path-policy]") {
  TempDir tmp;
  TempDir other;   // 不在允许前缀内
  agenticdsl::ToolOutputLimit limit;
  limit.max_bytes = 16;
  limit.dump_root = tmp.path().string();

  agenticdsl::PathPolicy policy;
  policy.allowed_prefixes = {other.path().string()};   // 只允许别的目录
  limit.policy = &policy;

  const auto r = agenticdsl::truncate_tool_output(make_lines(50), limit, 1, "t", "s");

  REQUIRE(r.truncated);
  REQUIRE(r.dump_path.empty());
  REQUIRE(r.dump_skipped_reason.find("path policy rejected") != std::string::npos);
  REQUIRE(r.text.find("full=not dumped") != std::string::npos);
}

TEST_CASE("truncation: execute_tool_calls truncates the tool message but keeps full data",
          "[tool-truncation][executor]") {
  agenticdsl::ToolRegistry registry;
  agenticdsl::ToolMetadata meta{};
  meta.name = "demo/big";
  meta.description = "returns a big blob";
  meta.domain = "demo";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  const std::string big(60 * 1024, 'z');   // 60KB > 50KB 契约阈值
  registry.register_tool_function(
      "demo/big", meta,
      [big](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"blob", big}};
      });

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  const auto batch = agenticdsl::execute_tool_calls(
      registry, {agenticdsl::ToolCall{"c1", "demo/big", "{}"}}, "sess-trunc", bus.get());
  bus->wait_for_drain();

  REQUIRE(batch.outcomes.size() == 1);
  // 回填给模型的文本被截断（默认阈值 50KB）
  REQUIRE(batch.tool_messages[0].content.size() < 60 * 1024);
  REQUIRE(batch.tool_messages[0].content.find("[TRUNCATED: original=") != std::string::npos);
  // 结构化记账进 meta
  REQUIRE(batch.outcomes[0].result.meta["truncated"] == true);
  REQUIRE(batch.outcomes[0].result.meta["original_bytes"].get<std::size_t>() > 50 * 1024);
  // 原始 data 仍完整（调用方/审计不被截断影响）
  REQUIRE(batch.outcomes[0].result.data["blob"].get<std::string>().size() == 60 * 1024);
}
