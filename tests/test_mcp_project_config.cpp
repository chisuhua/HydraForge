// tests/test_mcp_project_config.cpp
// 功能描述：**项目级** MCP 配置守卫（Phase 4.4 / baseline #42 的项目级部分）——
//          路径、相对路径归一（按项目根）、全局+项目合并（项目覆盖同名 / 异名并集）、
//          与全局配置共享同一套字段约束（exposure 越界 ⇒ 整份可读拒绝）。
// 隔离性：一律写临时目录，**不**碰 `$HOME/.hydraforge/mcp.json`
//        （per AGENTS.md 模式 #10：测试依赖宿主机持久状态会掩盖 fresh-deploy 路径）。
// 作者：Phase 4.4 T1.1
// 最后修改日期：2026-12-08
#include "catch_amalgamated.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

#include "common/mcp/mcp_config.h"
#include "common/trust/project_trust.h"

using namespace agenticdsl;
using nlohmann::json;

namespace {

/// 临时目录 + 自动清理（形态同 `tests/test_mcp_config.cpp` 的 TempDirGuard）。
class TempDirGuard {
 public:
  explicit TempDirGuard(const std::string& tag) {
    std::error_code ec;
    base_ = std::filesystem::temp_directory_path(ec) /
            ("mcp-project-config-" + tag + "-" + std::to_string(::getpid()) + "-" +
             std::to_string(counter()++));
    std::filesystem::remove_all(base_, ec);
    std::filesystem::create_directories(base_, ec);
  }
  ~TempDirGuard() {
    std::error_code ec;
    std::filesystem::remove_all(base_, ec);
  }
  std::filesystem::path dir() const { return base_; }
  std::filesystem::path file(const std::string& name) const { return base_ / name; }
  void write(const std::filesystem::path& path, const std::string& text) const {
    std::ofstream out(path);
    out << text;
  }
  void make_dir(const std::filesystem::path& path) const {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
  }

 private:
  static int& counter() {
    static int value = 0;
    return value;
  }
  std::filesystem::path base_;
};

/// 造一个「项目根」：含 `.git`（目录即可 —— `trust::find_project_root` 文件/目录都认）。
std::filesystem::path make_project_root(const TempDirGuard& tmp, const std::string& tag) {
  const auto root = tmp.dir() / tag;
  tmp.make_dir(root / ".git");
  return root;
}

/// 从合并结果里按名字取 server（找不到返回 nullptr）。
const mcp::McpServerConfig* find_server(const mcp::McpConfig& cfg, const std::string& name) {
  for (const auto& s : cfg.servers) {
    if (s.name == name) return &s;
  }
  return nullptr;
}

}  // namespace

// AC-2：项目级配置路径 = <项目根>/.hydraforge/mcp.json；
//       且「项目根」必须复用 4.3 的 trust::find_project_root（不引入第二套定义）。
TEST_CASE("project MCP config path is <project_root>/.hydraforge/mcp.json",
          "[mcp][project-config][ac2]") {
  TempDirGuard tmp("path");
  const auto root = make_project_root(tmp, "proj");

  // 用 4.3 的唯一真源取项目根（不是自己再写一遍探测逻辑）。
  const auto detected = trust::find_project_root(root);
  REQUIRE(detected.has_value());
  REQUIRE(*detected == root);

  const std::string expected = (root / ".hydraforge" / "mcp.json").string();
  CHECK(mcp::project_mcp_config_path(*detected) == expected);
}

TEST_CASE("missing project MCP config -> zero effect", "[mcp][project-config][ac2]") {
  TempDirGuard tmp("missing");
  const auto root = make_project_root(tmp, "proj");

  auto result = mcp::load_project_mcp_config_file(root);
  CHECK(result.ok);
  CHECK_FALSE(result.file_exists);
  CHECK(result.config.servers.empty());
  CHECK(result.error.empty());
}

// AC-3：项目级配置里的相对路径按项目根解析；绝对路径不动。
TEST_CASE("project MCP config resolves relative paths against project root",
          "[mcp][project-config][ac3]") {
  TempDirGuard tmp("relative");
  const auto root = make_project_root(tmp, "proj");
  tmp.make_dir(root / ".hydraforge");
  tmp.write(root / ".hydraforge" / "mcp.json", R"({
    "version": 1,
    "servers": {
      "rel":  { "type": "stdio", "command": "./bin/server", "cwd": "sub" },
      "def":  { "type": "stdio", "command": "./bin/def" },
      "abs":  { "type": "stdio", "command": "/abs/bin/srv", "cwd": "/abs/dir" }
    }
  })");

  auto result = mcp::load_project_mcp_config_file(root);
  REQUIRE(result.ok);
  REQUIRE(result.file_exists);
  REQUIRE(result.config.servers.size() == 3);

  const auto* rel = find_server(result.config, "rel");
  REQUIRE(rel != nullptr);
  CHECK(rel->command == (root / "bin" / "server").string());
  CHECK(rel->cwd == (root / "sub").string());

  const auto* def = find_server(result.config, "def");
  REQUIRE(def != nullptr);
  CHECK(def->command == (root / "bin" / "def").string());
  // cwd 缺省 ⇒ 项目根（项目级配置自包含）
  CHECK(def->cwd == root.string());

  const auto* abs = find_server(result.config, "abs");
  REQUIRE(abs != nullptr);
  CHECK(abs->command == "/abs/bin/srv");
  CHECK(abs->cwd == "/abs/dir");
}

// AC-8 的一半：全局配置的相对路径**不得**被归一（4.1 行为逐字节不变）。
TEST_CASE("global MCP config relative paths are NOT normalized", "[mcp][project-config][ac8]") {
  TempDirGuard tmp("global-untouched");
  tmp.write(tmp.file("mcp.json"), R"({
    "version": 1,
    "servers": { "g": { "type": "stdio", "command": "./bin/server", "cwd": "sub" } }
  })");

  auto result = mcp::load_mcp_config_file(tmp.file("mcp.json").string());
  REQUIRE(result.ok);
  REQUIRE(result.config.servers.size() == 1);
  CHECK(result.config.servers[0].command == "./bin/server");
  CHECK(result.config.servers[0].cwd == "sub");
}

// AC-1：同名 ⇒ 项目级**整条**覆盖（不继承全局字段）；异名 ⇒ 并集；顺序确定。
TEST_CASE("merge: same server name -> project entry replaces the global one entirely",
          "[mcp][project-config][ac1]") {
  mcp::McpConfig global;
  mcp::McpServerConfig g;
  g.name = "fs";
  g.command = "A";
  g.args = {"--from-global"};
  g.timeout_ms = 1111;
  g.exposure = ToolExposure::kModelOnly;
  global.servers.push_back(g);

  mcp::McpConfig project;
  mcp::McpServerConfig p;
  p.name = "fs";
  p.command = "B";
  p.timeout_ms = 2222;
  p.exposure = ToolExposure::kHidden;
  project.servers.push_back(p);

  const auto merged = mcp::merge_mcp_configs(global, project);
  REQUIRE(merged.servers.size() == 1);
  const auto* s = find_server(merged, "fs");
  REQUIRE(s != nullptr);
  CHECK(s->command == "B");
  CHECK(s->timeout_ms == 2222);
  CHECK(s->exposure == ToolExposure::kHidden);
  // ⚠️ 整条替换 ⇒ **不**继承全局的 args（字段级继承会让语义不可测）。
  CHECK(s->args.empty());
}

TEST_CASE("merge: different names -> union, ordered lexicographically",
          "[mcp][project-config][ac1]") {
  mcp::McpConfig global;
  mcp::McpServerConfig a;
  a.name = "api";
  a.command = "global-api";
  global.servers.push_back(a);

  mcp::McpConfig project;
  mcp::McpServerConfig b;
  b.name = "fs";
  b.command = "project-fs";
  project.servers.push_back(b);

  const auto merged = mcp::merge_mcp_configs(global, project);
  REQUIRE(merged.servers.size() == 2);
  CHECK(merged.servers[0].name == "api");
  CHECK(merged.servers[1].name == "fs");
  CHECK(merged.servers[0].command == "global-api");
  CHECK(merged.servers[1].command == "project-fs");

  // 顺序确定：重复合并结果一致（即使输入顺序不同）。
  mcp::McpConfig reversed;
  reversed.servers.push_back(b);
  reversed.servers.push_back(a);
  const auto merged2 = mcp::merge_mcp_configs(reversed, project);
  REQUIRE(merged2.servers.size() == 2);
  CHECK(merged2.servers[0].name == "api");
  CHECK(merged2.servers[1].name == "fs");
}

// 被 overlay 整条取代的 server 名 MUST 可见（critic SHOULD_FIX 1）：
// 否则「用户级被项目级顶掉」与「用户级本来就没配」在输出上无法区分。
TEST_CASE("merge reports which global servers the project entry replaced",
          "[mcp][project-config][ac1][diagnostic]") {
  mcp::McpConfig global;
  for (const char* name : {"fs", "api", "keep"}) {
    mcp::McpServerConfig s;
    s.name = name;
    s.command = std::string("global-") + name;
    global.servers.push_back(s);
  }

  mcp::McpConfig project;
  mcp::McpServerConfig fs;
  fs.name = "fs";
  fs.command = "project-fs";
  fs.enabled = false;  // 项目级把用户级的 server 停用
  project.servers.push_back(fs);
  mcp::McpServerConfig api;
  api.name = "api";
  api.command = "project-api";
  project.servers.push_back(api);
  mcp::McpServerConfig extra;
  extra.name = "extra";
  extra.command = "project-extra";
  project.servers.push_back(extra);

  std::vector<std::string> overridden;
  const auto merged = mcp::merge_mcp_configs(global, project, &overridden);
  // 被取代的正好两个（"keep" 没被碰；"extra" 是新增不是取代）。
  REQUIRE(overridden.size() == 2);
  CHECK(overridden[0] == "api");
  CHECK(overridden[1] == "fs");
  // 结果里 fs 被项目级整条取代（含 enabled=false）。
  const auto* merged_fs = find_server(merged, "fs");
  REQUIRE(merged_fs != nullptr);
  CHECK(merged_fs->command == "project-fs");
  CHECK_FALSE(merged_fs->enabled);
  // 没被取代的仍在。
  const auto* keep = find_server(merged, "keep");
  REQUIRE(keep != nullptr);
  CHECK(keep->command == "global-keep");
}

// AC：项目级与全局共享同一套字段约束（exposure 越界 ⇒ 整份可读拒绝）。
TEST_CASE("project MCP config rejects out-of-range exposure like the global one",
          "[mcp][project-config][ac-constraints]") {
  TempDirGuard tmp("exposure");
  const auto root = make_project_root(tmp, "proj");
  tmp.make_dir(root / ".hydraforge");
  tmp.write(root / ".hydraforge" / "mcp.json", R"({
    "version": 1,
    "servers": { "bad": { "type": "stdio", "command": "x", "exposure": "direct" } }
  })");

  auto result = mcp::load_project_mcp_config_file(root);
  CHECK_FALSE(result.ok);
  CHECK_FALSE(result.error.empty());
  CHECK(result.config.servers.empty());
}
