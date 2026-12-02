// tests/test_tool_annotations.cpp
// #43 / ADR-0091 §6.1：工具注解（readOnly / destructive / idempotent / openWorld）。
//
// 覆盖：
//  - `ToolMetadata` 的 4 个注解字段默认 false（既有初始化点零改动 ⇒ 行为不变）
//  - **审批门**能拿到注解（按 read_only 自动放行 / 按 destructive 收紧）
//  - **审计**：`tool.execution.start` 的 payload 携带 annotations（未知工具不带）
//  - **内置工具族已声明**：pdk fs/shell 的 7 个工具都带注解（source guard）
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "common/tools/registry.h"

#include "test_helpers/repo_paths.h"

#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

agenticdsl::ToolMetadata make_meta(const std::string& name) {
  agenticdsl::ToolMetadata meta{};
  meta.name = name;
  meta.description = "test tool " + name;
  meta.domain = "test";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  return meta;
}

void add_tool(agenticdsl::ToolRegistry& registry, agenticdsl::ToolMetadata meta) {
  const std::string name = meta.name;
  registry.register_tool_function(
      name, std::move(meta),
      [name](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ran", name}};
      });
}

std::string slurp(const std::string& path) {
  std::ifstream f(path);
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

// 在源码里找 `.name = "<tool>",` 起、到 `},` 止的 metadata 块
std::string metadata_block_of(const std::string& source, const std::string& tool) {
  const std::string marker = ".name = \"" + tool + "\",";
  const auto start = source.find(marker);
  if (start == std::string::npos) return {};
  const auto end = source.find("\n        },", start);
  if (end == std::string::npos) return {};
  return source.substr(start, end - start);
}

}  // namespace

TEST_CASE("annotations: default ToolMetadata has all four annotations off",
          "[tool-annotations][defaults]") {
  const agenticdsl::ToolMetadata meta{};
  REQUIRE_FALSE(meta.read_only);
  REQUIRE_FALSE(meta.destructive);
  REQUIRE_FALSE(meta.idempotent);
  REQUIRE_FALSE(meta.open_world);
}

TEST_CASE("annotations: approval gate can auto-approve read-only and tighten destructive",
          "[tool-annotations][gate]") {
  agenticdsl::ToolRegistry registry;

  auto reader = make_meta("demo/reader");
  reader.exposure = agenticdsl::ToolExposure::kModelOnly;
  reader.read_only = true;
  reader.idempotent = true;
  add_tool(registry, reader);

  auto writer = make_meta("demo/writer");
  writer.exposure = agenticdsl::ToolExposure::kModelOnly;
  writer.destructive = true;
  add_tool(registry, writer);

  // 宿主策略：只读工具一律放行，破坏性工具一律拒绝（审批门只看注解）
  // ⚠️ 审批门会被**多个 worker 并发调用**（ADR-0091 §二.3 并行）⇒ 记录必须自带互斥。
  std::vector<std::string> asked;
  std::mutex asked_mu;
  auto gate = [&asked, &asked_mu](const agenticdsl::ToolCall& call,
                                  const agenticdsl::ToolMetadata& meta) {
    {
      std::lock_guard<std::mutex> lk(asked_mu);
      asked.push_back(call.name);
    }
    return meta.read_only && !meta.destructive;
  };

  const auto batch = agenticdsl::execute_tool_calls(
      registry,
      {agenticdsl::ToolCall{"c1", "demo/reader", "{}"},
       agenticdsl::ToolCall{"c2", "demo/writer", "{}"}},
      "sess-ann", nullptr, {}, gate);

  REQUIRE(batch.outcomes.size() == 2);
  {
    std::lock_guard<std::mutex> lk(asked_mu);
    REQUIRE(asked.size() == 2);
  }
  REQUIRE(batch.outcomes[0].ok());                       // read_only ⇒ 放行
  REQUIRE_FALSE(batch.outcomes[1].ok());                 // destructive ⇒ 拒绝
  REQUIRE(batch.outcomes[1].result.error_code == agenticdsl::ErrorCode::PermissionDenied);
}

TEST_CASE("annotations: tool.execution.start payload carries the annotations",
          "[tool-annotations][events]") {
  agenticdsl::ToolRegistry registry;
  auto meta = make_meta("demo/annotated");
  meta.read_only = true;
  meta.destructive = false;
  meta.idempotent = true;
  meta.open_world = true;
  add_tool(registry, meta);

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  std::vector<nlohmann::json> starts;
  bus->subscribe("tool.execution.start", [&starts](const agenticdsl::BusEvent& e) {
    starts.push_back(e.payload.data);
  });

  const auto batch = agenticdsl::execute_tool_calls(
      registry,
      {agenticdsl::ToolCall{"c1", "demo/annotated", "{}"},
       agenticdsl::ToolCall{"c2", "demo/not-registered", "{}"}},
      "sess-ann-ev", bus.get());
  bus->wait_for_drain();

  REQUIRE(batch.outcomes.size() == 2);
  REQUIRE(starts.size() == 2);
  REQUIRE(starts[0].contains("annotations"));
  REQUIRE(starts[0]["annotations"]["read_only"] == true);
  REQUIRE(starts[0]["annotations"]["destructive"] == false);
  REQUIRE(starts[0]["annotations"]["idempotent"] == true);
  REQUIRE(starts[0]["annotations"]["open_world"] == true);
  // 未注册工具没有元数据 ⇒ 不带 annotations（不伪造）
  REQUIRE_FALSE(starts[1].contains("annotations"));
}

TEST_CASE("annotations: built-in fs/shell tool families declare them (source guard)",
          "[tool-annotations][builtins]") {
  // 这 7 个是 coding agent 真正会用的工具 —— 注解必须落在它们的元数据上，
  // 否则审批门/审计拿不到任何可用信号（字段存在但没人填 = 死字段）。
  const std::string fs_src = slurp(agenticdsl::test::repo_file("pdk/fs_tools/src/pdk_entry.cpp"));
  const std::string sh_src = slurp(agenticdsl::test::repo_file("pdk/shell_tools/src/pdk_entry.cpp"));
  REQUIRE_FALSE(fs_src.empty());
  REQUIRE_FALSE(sh_src.empty());

  struct Expect {
    std::string tool;
    bool read_only;
    bool destructive;
    bool idempotent;
    bool open_world;
    const std::string* src;
  };
  const std::vector<Expect> expects = {
      {"fs/read", true, false, true, false, &fs_src},
      {"fs/write", false, true, false, false, &fs_src},
      {"fs/list", true, false, true, false, &fs_src},
      {"fs/exists", true, false, true, false, &fs_src},
      {"shell/exec", false, true, false, true, &sh_src},
      {"shell/which", true, false, true, false, &sh_src},
      {"shell/env", true, false, true, false, &sh_src},
  };

  for (const auto& e : expects) {
    INFO("tool: " << e.tool);
    const std::string block = metadata_block_of(*e.src, e.tool);
    REQUIRE_FALSE(block.empty());
    REQUIRE(block.find(std::string(".read_only = ") + (e.read_only ? "true" : "false")) !=
            std::string::npos);
    REQUIRE(block.find(std::string(".destructive = ") + (e.destructive ? "true" : "false")) !=
            std::string::npos);
    REQUIRE(block.find(std::string(".idempotent = ") + (e.idempotent ? "true" : "false")) !=
            std::string::npos);
    REQUIRE(block.find(std::string(".open_world = ") + (e.open_world ? "true" : "false")) !=
            std::string::npos);
  }
}
