// tests/test_mcp_config.cpp
// 功能描述：MCP 配置加载守卫（Phase 4.1 T1.1 / T1.2）——
//          文件缺失零影响、JSON 损坏可读、exposure 允许集合（硬约束 8c）、transport 必需字段。
// 隔离性：一律写临时目录，**不**碰 `$HOME/.hydraforge/mcp.json`
//        （per AGENTS.md 模式 #10：测试依赖宿主机持久状态会掩盖 fresh-deploy 路径）。
// 作者：Phase 4.1 T1.2
// 最后修改日期：2026-12-05
#include "catch_amalgamated.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <string>

#include "common/mcp/mcp_config.h"

using namespace agenticdsl;
using nlohmann::json;

namespace {

/// 临时目录 + 自动清理（本文件内局部，per 仓内 TempDirGuard 先例）。
class TempDirGuard {
 public:
  explicit TempDirGuard(const std::string& tag) {
    std::error_code ec;
    base_ = std::filesystem::temp_directory_path(ec) /
            ("mcp-config-" + tag + "-" + std::to_string(::getpid()) + "-" +
             std::to_string(counter()++));
    std::filesystem::remove_all(base_, ec);
    std::filesystem::create_directories(base_, ec);
  }
  ~TempDirGuard() {
    std::error_code ec;
    std::filesystem::remove_all(base_, ec);
  }
  std::filesystem::path file(const std::string& name) const { return base_ / name; }
  void write(const std::filesystem::path& path, const std::string& text) const {
    std::ofstream out(path);
    out << text;
  }

 private:
  static int& counter() {
    static int value = 0;
    return value;
  }
  std::filesystem::path base_;
};

mcp::McpConfigLoadResult parse(const std::string& text) {
  json root = json::parse(text, nullptr, false);
  if (root.is_discarded()) {
    mcp::McpConfigLoadResult out;
    out.ok = false;
    out.file_exists = true;
    out.error = "parse: invalid JSON literal in test";
    return out;
  }
  return mcp::parse_mcp_config(root, "test");
}

}  // namespace

TEST_CASE("MCP config: missing file -> empty config, zero effect", "[mcp][config][ac13]") {
  TempDirGuard tmp("missing");
  const auto path = tmp.file("does-not-exist.json").string();

  auto result = mcp::load_mcp_config_file(path);
  CHECK(result.ok);
  CHECK_FALSE(result.file_exists);
  CHECK(result.config.servers.empty());
  CHECK(result.error.empty());

  // 空路径（HOME 未设置时 default_mcp_config_path 会返回它）同样零影响。
  auto empty_path = mcp::load_mcp_config_file("");
  CHECK(empty_path.ok);
  CHECK_FALSE(empty_path.file_exists);
}

TEST_CASE("MCP config: broken JSON -> readable error (not silently ignored)",
          "[mcp][config][ac13]") {
  TempDirGuard tmp("broken");
  const auto path = tmp.file("mcp.json");
  tmp.write(path, "{ this is not json ");

  auto result = mcp::load_mcp_config_file(path.string());
  CHECK_FALSE(result.ok);
  CHECK(result.file_exists);
  CHECK(result.error.find("invalid JSON") != std::string::npos);
  CHECK(result.error.find(path.string()) != std::string::npos);
}

TEST_CASE("MCP config: stdio and http servers parse with governance fields", "[mcp][config]") {
  auto result = parse(R"({
    "version": 1,
    "servers": {
      "fs":   { "type": "stdio", "command": "npx", "args": ["-y", "srv"],
                "env": {"TOKEN": "x"}, "cwd": "/tmp", "timeout": 7, "exposure": "model_only" },
      "api":  { "type": "http", "url": "http://127.0.0.1:3000/mcp", "headers": {"A": "B"},
                "exposure": "hidden" }
    }
  })");
  REQUIRE(result.ok);
  REQUIRE(result.config.servers.size() == 2);

  // 键的字典序（nlohmann 对象后端是 std::map）⇒ api 在前。
  const auto& api = result.config.servers[0];
  CHECK(api.name == "api");
  CHECK(api.transport == mcp::McpTransportKind::kHttp);
  CHECK(api.url == "http://127.0.0.1:3000/mcp");
  CHECK(api.exposure == ToolExposure::kHidden);
  REQUIRE(api.headers.size() == 1);
  CHECK(api.headers[0].first == "A");
  CHECK(api.timeout_ms == 30000);  // 未写 timeout ⇒ 默认值

  const auto& fs = result.config.servers[1];
  CHECK(fs.name == "fs");
  CHECK(fs.transport == mcp::McpTransportKind::kStdio);
  CHECK(fs.command == "npx");
  REQUIRE(fs.args.size() == 2);
  CHECK(fs.args[1] == "srv");
  REQUIRE(fs.env.size() == 1);
  CHECK(fs.env[0].first == "TOKEN");
  CHECK(fs.cwd == "/tmp");
  CHECK(fs.timeout_ms == 7000);  // 配置写**秒**，落到 timeout_ms
  CHECK(fs.exposure == ToolExposure::kModelOnly);
  CHECK(fs.enabled);
}

TEST_CASE("MCP config: omitted exposure defaults to model_only (approval gate on)",
          "[mcp][config][ac8b]") {
  auto result = parse(R"({"servers":{"fs":{"command":"x"}}})");
  REQUIRE(result.ok);
  REQUIRE(result.config.servers.size() == 1);
  // 缺省必须是**过审批门**的那一档：缺省若落在 direct，配置作者什么都没写就等于免审批。
  CHECK(result.config.servers[0].exposure == ToolExposure::kModelOnly);
}

TEST_CASE("MCP config: exposure outside the allowed set is rejected readably",
          "[mcp][config][ac8c]") {
  // 用 json 对象构造，不用 raw string 拼接 —— `R"(...,:)"` 里的 `)"` 会**提前**结束
  // 字面量（本用例最初就拼成了非法 JSON，测到的是解析失败而不是 exposure 校验）。
  for (const std::string& banned : {"direct", "deferred", "always", ""}) {
    json cfg;
    cfg["servers"]["fs"]["command"] = "x";
    cfg["servers"]["fs"]["exposure"] = banned;
    auto result = mcp::parse_mcp_config(cfg, "test.json");
    INFO("exposure=" << banned);
    CHECK_FALSE(result.ok);
    // 必须点名越界值 + 允许集合 + 为什么（绕过审批门）。
    CHECK(result.error.find(banned.empty() ? "\"\"" : banned) != std::string::npos);
    CHECK(result.error.find("model_only") != std::string::npos);
    CHECK(result.error.find("hidden") != std::string::npos);
    CHECK(result.error.find("approval") != std::string::npos);
    CHECK(result.error.find("test.json") != std::string::npos);
  }
}

TEST_CASE("MCP config: enabled=false server skips transport arg validation", "[mcp][config]") {
  // 关掉的 server 不启动 ⇒ 不该因为缺 command 而让整份配置失败。
  auto result = parse(R"({"servers":{"off":{"enabled":false}}})");
  REQUIRE(result.ok);
  REQUIRE(result.config.servers.size() == 1);
  CHECK_FALSE(result.config.servers[0].enabled);
}

TEST_CASE("MCP config: transport required fields are enforced", "[mcp][config]") {
  auto no_command = parse(R"({"servers":{"fs":{"type":"stdio"}}})");
  CHECK_FALSE(no_command.ok);
  CHECK(no_command.error.find("command") != std::string::npos);

  auto no_url = parse(R"({"servers":{"api":{"type":"http"}}})");
  CHECK_FALSE(no_url.ok);
  CHECK(no_url.error.find("url") != std::string::npos);

  // 未声明 type ⇒ 按 stdio ⇒ 有 command 才过。
  auto implicit_stdio = parse(R"({"servers":{"fs":{"command":"x"}}})");
  CHECK(implicit_stdio.ok);

  auto bad_type = parse(R"({"servers":{"fs":{"type":"websocket","command":"x"}}})");
  CHECK_FALSE(bad_type.ok);
  CHECK(bad_type.error.find("websocket") != std::string::npos);
}

TEST_CASE("MCP config: field type and range violations are rejected", "[mcp][config]") {
  CHECK_FALSE(parse(R"({"servers":{"fs":{"command":"x","timeout":0}}})").ok);
  CHECK_FALSE(parse(R"({"servers":{"fs":{"command":"x","timeout":-5}}})").ok);
  CHECK_FALSE(parse(R"({"servers":{"fs":{"command":"x","timeout":86401}}})").ok);
  auto frac = parse(R"({"servers":{"fs":{"command":"x","timeout":1.5}}})");
  CHECK_FALSE(frac.ok);
  CHECK(frac.error.find("integer") != std::string::npos);

  CHECK_FALSE(parse(R"({"servers":{"fs":{"command":"x","args":"nope"}}})").ok);
  CHECK_FALSE(parse(R"({"servers":{"fs":{"command":"x","env":{"k":1}}}})").ok);
  CHECK_FALSE(parse(R"({"servers":{"fs":{"command":123}}})").ok);
  CHECK_FALSE(parse(R"({"servers":{"fs":"not-an-object"}})").ok);
  CHECK_FALSE(parse(R"({"servers":[]})").ok);
  CHECK_FALSE(parse(R"("root")").ok);
  CHECK_FALSE(parse(R"({"version":2,"servers":{}})").ok);
  CHECK_FALSE(parse(R"({"version":"1","servers":{}})").ok);
  CHECK_FALSE(parse(R"({"servers":{"":{"command":"x"}}})").ok);  // 空 server 名
}

TEST_CASE("MCP config: unknown top-level keys are ignored (forward compatible)", "[mcp][config]") {
  auto result = parse(R"({"version":1,"future":{"a":1},"servers":{"fs":{"command":"x"}}})");
  CHECK(result.ok);
  CHECK(result.config.servers.size() == 1);
}

TEST_CASE("MCP config: default path is under $HOME/.hydraforge (hermetic)", "[mcp][config]") {
  const char* saved = std::getenv("HOME");
  std::string saved_home = saved == nullptr ? std::string() : saved;

  TempDirGuard tmp("home");
  setenv("HOME", tmp.file("nope").string().c_str(), 1);
  auto with_home = mcp::default_mcp_config_path();
  CHECK(with_home.find(".hydraforge") != std::string::npos);
  CHECK(with_home.find("mcp.json") != std::string::npos);

  // 从该路径加载 ⇒ 文件不存在 ⇒ 零影响。
  auto result = mcp::load_mcp_config_file(with_home);
  CHECK(result.ok);
  CHECK_FALSE(result.file_exists);

  unsetenv("HOME");
  CHECK(mcp::default_mcp_config_path().empty());  // HOME 未设置 ⇒ 空串（不是猜 /etc）

  if (!saved_home.empty()) {
    setenv("HOME", saved_home.c_str(), 1);
  } else {
    unsetenv("HOME");
  }
}

TEST_CASE("MCP config: real file round-trip from disk", "[mcp][config]") {
  TempDirGuard tmp("roundtrip");
  const auto path = tmp.file("mcp.json");
  tmp.write(path, R"({"servers":{"fs":{"command":"npx","args":["a"],"timeout":3}}})");

  auto result = mcp::load_mcp_config_file(path.string());
  REQUIRE(result.ok);
  CHECK(result.file_exists);
  REQUIRE(result.config.servers.size() == 1);
  CHECK(result.config.servers[0].name == "fs");
  CHECK(result.config.servers[0].timeout_ms == 3000);
}

TEST_CASE("MCP protocol version support set is exactly the shipped revision", "[mcp][config]") {
  CHECK(mcp::is_supported_protocol_version("2025-11-25"));
  // 邻近修订**不得**被当成兼容：版本协商的意义就是拒绝未知修订。
  CHECK_FALSE(mcp::is_supported_protocol_version("2025-11-24"));
  CHECK_FALSE(mcp::is_supported_protocol_version("2025-11-26"));
  CHECK_FALSE(mcp::is_supported_protocol_version("2026-07-28"));
  CHECK_FALSE(mcp::is_supported_protocol_version("2024-11-05"));
  CHECK_FALSE(mcp::is_supported_protocol_version(""));
}
