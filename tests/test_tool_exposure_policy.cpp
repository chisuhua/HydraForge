// tests/test_tool_exposure_policy.cpp
// 1.4b2：暴露度策略（contract 结构 + 文件加载 + 声明集应用）。
// 设计依据：openspec/changes/2026-11-29-tool-deferred-activation/（1.4b2 段）
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/tool_exposure_policy.h"
#include "agenticdsl/tools/tool_declarations.h"
#include "common/tools/registry.h"
#include "common/tools/tool_exposure_policy_file.h"

#include <cstdio>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>

using agenticdsl::ToolExposure;
using agenticdsl::ToolExposurePolicy;
using agenticdsl::ToolMetadata;

namespace {

ToolMetadata make_meta(const std::string& name, ToolExposure exposure) {
  ToolMetadata meta{};
  meta.name = name;
  meta.description = "tool " + name;
  meta.domain = "test";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.exposure = exposure;
  meta.input_schema = nlohmann::json{{"type", "object"},
                                     {"properties", nlohmann::json::object()}};
  return meta;
}

void add_tool(agenticdsl::ToolRegistry& registry, const std::string& name,
              ToolExposure exposure) {
  registry.register_tool_function(
      name, make_meta(name, exposure),
      [name](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ok", true}, {"tool", name}};
      });
}

/// 临时文件（RAII，测试结束自动删除）。
class TempFile {
 public:
  explicit TempFile(const std::string& content) {
    path_ = (std::filesystem::temp_directory_path() /
             ("tool_policy_" + std::to_string(::getpid()) + "_" +
              std::to_string(counter_++) + ".json"))
                .string();
    std::ofstream out(path_, std::ios::binary);
    out << content;
  }
  ~TempFile() {
    std::error_code ec;
    std::filesystem::remove(path_, ec);
  }
  const std::string& path() const { return path_; }

 private:
  std::string path_;
  static int counter_;
};

int TempFile::counter_ = 0;

}  // namespace

TEST_CASE("exposure policy resolves exact names and prefixes with later rules winning",
          "[tool-exposure][policy]") {
  ToolExposurePolicy policy;
  policy.exposure_rules.emplace_back("fs/*", ToolExposure::kDeferred);
  policy.exposure_rules.emplace_back("fs/read", ToolExposure::kHidden);

  // 前缀规则命中
  REQUIRE(policy.resolve("fs/write", ToolExposure::kDirect) == ToolExposure::kDeferred);
  // 后出现的精确规则覆盖前缀规则
  REQUIRE(policy.resolve("fs/read", ToolExposure::kDirect) == ToolExposure::kHidden);
  // 无匹配 ⇒ 回落到工具自身
  REQUIRE(policy.resolve("shell/exec", ToolExposure::kDirect) == ToolExposure::kDirect);
  REQUIRE(policy.resolve("shell/exec", ToolExposure::kDeferred) == ToolExposure::kDeferred);
}

TEST_CASE("exposure policy excludes by name and prefix", "[tool-exposure][policy][exclude]") {
  ToolExposurePolicy policy;
  policy.excludes.emplace_back("internal/*");
  policy.excludes.emplace_back("web_search");

  REQUIRE(policy.is_excluded("internal/secret"));
  REQUIRE(policy.is_excluded("web_search"));
  REQUIRE_FALSE(policy.is_excluded("fs/read"));
}

TEST_CASE("exposure policy overrides tool metadata in the declaration set",
          "[tool-exposure][policy][declarations]") {
  agenticdsl::ToolRegistry registry;
  add_tool(registry, "fs/read", ToolExposure::kDirect);
  add_tool(registry, "shell/exec", ToolExposure::kDirect);

  ToolExposurePolicy policy;
  policy.exposure_rules.emplace_back("fs/*", ToolExposure::kDeferred);
  policy.excludes.emplace_back("shell/*");

  // 显式白名单（ToolRegistry 构造自带 3 个内建工具，不在策略范围内）
  auto decl = agenticdsl::build_tool_declarations(
      registry, {"fs/read", "shell/exec"}, true, {}, &policy);

  REQUIRE(decl.declared.empty());                       // 两个都被策略挪走
  REQUIRE(decl.deferred.size() == 1);                   // fs/read → deferred
  REQUIRE(decl.deferred[0].name == "fs/read");
  REQUIRE(decl.hidden.size() == 1);                     // shell/* → 排除（视同 hidden）
  REQUIRE(decl.hidden[0] == "shell/exec");
}

TEST_CASE("exposure policy file loads rules and rejects invalid content",
          "[tool-exposure][policy][file]") {
  {
    TempFile f(R"({
      "version": 1,
      "tools": { "fs/read": {"exposure": "deferred"}, "shell/*": {"exposure": "hidden"} },
      "exclude": ["internal/*"]
    })");
    const auto loaded = agenticdsl::load_tool_exposure_policy_file(f.path());
    REQUIRE(loaded.ok);
    REQUIRE(loaded.file_exists);
    REQUIRE(loaded.policy.exposure_rules.size() == 2);
    REQUIRE(loaded.policy.excludes.size() == 1);
    REQUIRE(loaded.policy.resolve("fs/read", ToolExposure::kDirect) == ToolExposure::kDeferred);
    REQUIRE(loaded.policy.is_excluded("internal/x"));
  }
  {
    TempFile f("{ this is not json ");
    const auto loaded = agenticdsl::load_tool_exposure_policy_file(f.path());
    REQUIRE_FALSE(loaded.ok);
    REQUIRE_FALSE(loaded.error.empty());
  }
  {
    TempFile f(R"({"tools": {"fs/read": {"exposure": "weird"}}})");
    const auto loaded = agenticdsl::load_tool_exposure_policy_file(f.path());
    REQUIRE_FALSE(loaded.ok);
    REQUIRE(loaded.error.find("weird") != std::string::npos);
  }
  {
    TempFile f(R"({"version": 99})");
    const auto loaded = agenticdsl::load_tool_exposure_policy_file(f.path());
    REQUIRE_FALSE(loaded.ok);
  }
  {
    // 文件不存在 ⇒ 空策略（非错误）
    const auto loaded = agenticdsl::load_tool_exposure_policy_file(
        "/tmp/opencode/definitely-missing-tool-policy.json");
    REQUIRE(loaded.ok);
    REQUIRE_FALSE(loaded.file_exists);
    REQUIRE(loaded.policy.exposure_rules.empty());
  }
}

TEST_CASE("default tool exposure policy path lives under HOME", "[tool-exposure][policy][file]") {
  const auto path = agenticdsl::default_tool_exposure_policy_path();
  if (path.empty()) {
    SUCCEED("HOME 未设置 ⇒ 默认路径为空（可接受）");
    return;
  }
  REQUIRE(path.find(".hydraforge") != std::string::npos);
  REQUIRE(path.find("tools.json") != std::string::npos);
}
