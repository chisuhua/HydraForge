// examples/pdk_chat_demo/tests/test_mcp_project_config_e2e.cpp
// 功能描述：**真进程** e2e —— 项目级 `.hydraforge/mcp.json` 的信任门控（Phase 4.4）。
//
// 为什么必须是真进程：信任决策 + MCP 装配都在 `main.cpp` 里（库层不做信任判定，
// 见 design D1）⇒ 只有起真的 demo 进程才能验「未信任 ⇒ 不加载 / 已信任 ⇒ 加载」。
//
// fixture：
//   - 临时项目：`<tmp>/proj/.git/`（目录即可）+ `<tmp>/proj/.hydraforge/mcp.json`
//     （server 指向 core 树的真 stdio 假 server `build_root()/tests/mcp_fake_server`，
//      带 `--log <file>` ⇒ **服务器侧原始字节**可查 ⇒ 证明它到底有没有被拉起）；
//   - **隔离 HOME** ⇒ `--trust=trusted` 的落盘（`~/.hydraforge/trust.json`）不进真实 home，
//     且不读宿主遗留的信任记录。
//
// 隔离性：不碰真实 `$HOME/.hydraforge/mcp.json`、不碰真实 `trust.json`。
// 作者：Phase 4.4 T2.1
// 最后修改日期：2026-12-08
#include "catch_amalgamated.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>

#include "test_helpers/repo_paths.h"

#ifndef PDK_CHAT_DEMO_PATH
#define PDK_CHAT_DEMO_PATH "pdk_chat_demo"
#endif

using agenticdsl::test::build_root;

namespace {

/// 临时目录（形态同 core 树 `tests/test_mcp_config.cpp` 的 TempDirGuard）。
class TempDirGuard {
 public:
  explicit TempDirGuard(const std::string& tag) {
    std::error_code ec;
    base_ = std::filesystem::temp_directory_path(ec) /
            ("mcp-project-e2e-" + tag + "-" + std::to_string(::getpid()) + "-" +
             std::to_string(counter()++));
    std::filesystem::remove_all(base_, ec);
    std::filesystem::create_directories(base_, ec);
  }
  ~TempDirGuard() {
    std::error_code ec;
    std::filesystem::remove_all(base_, ec);
  }
  std::filesystem::path dir() const { return base_; }
  void make_dir(const std::filesystem::path& path) const {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
  }
  void write(const std::filesystem::path& path, const std::string& text) const {
    std::ofstream out(path);
    out << text;
  }
  std::string read(const std::filesystem::path& path) const {
    std::ifstream in(path);
    if (!in.is_open()) return {};
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
  }
  bool exists(const std::filesystem::path& path) const {
    std::error_code ec;
    return std::filesystem::exists(path, ec);
  }

 private:
  static int& counter() {
    static int value = 0;
    return value;
  }
  std::filesystem::path base_;
};

struct RunResult {
  int status = 0;
  std::string output;
};

/// 起真的 demo 进程：cwd = 项目目录、HOME = 隔离 home、stdin 喂 "exit" 让它正常退出。
RunResult run_demo(const std::filesystem::path& cwd, const std::filesystem::path& home,
                    const std::string& extra_args) {
  const std::string command =
      "cd \"" + cwd.string() + "\" && printf 'exit\\n' | HOME=\"" + home.string() + "\" \"" +
      PDK_CHAT_DEMO_PATH "\" --mock " + extra_args + " 2>&1";
  RunResult result;
  FILE* pipe = ::popen(command.c_str(), "r");
  if (pipe == nullptr) {
    result.status = -1;
    result.output = "popen failed";
    return result;
  }
  char buffer[512];
  while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) result.output += buffer;
  const int raw = ::pclose(pipe);
  result.status = (raw == -1) ? -1 : (raw / 256);
  return result;
}

/// 造一个含项目级 MCP 配置的临时项目，返回项目根与 server 侧日志路径。
std::filesystem::path make_project(const TempDirGuard& tmp, const std::string& server_log,
                                   const std::string& server_binary) {
  const auto root = tmp.dir() / "proj";
  tmp.make_dir(root / ".git");
  tmp.make_dir(root / ".hydraforge");
  std::ostringstream json;
  json << "{\n  \"version\": 1,\n  \"servers\": {\n    \"projfs\": {\n"
       << "      \"type\": \"stdio\",\n"
       << "      \"command\": \"" << server_binary << "\",\n"
       << "      \"args\": [\"--echo\", \"--log\", \"" << server_log << "\"],\n"
       << "      \"timeout\": 5\n    }\n  }\n}\n";
  tmp.write(root / ".hydraforge" / "mcp.json", json.str());
  // demo 需要 cwd 里有 `config.json`（`ChatConfig::from_json("config.json")` 是硬依赖）。
  // 这里写**最小可校验**的一份（schema_version / app_id / agent 三项是 validate() 的硬要求），
  // 不复制仓库里的那份（含 @CMAKE_BINARY_DIR@ 占位符 ⇒ 不是可用配置）。
  tmp.write(root / "config.json", R"({
    "schema_version": "1.0",
    "app_id": "pdk_chat_demo_project_mcp_e2e",
    "providers": { "mock": { "models": { "test": { "model": "mock-llm-v1" } } } },
    "agent": { "provider": "mock", "model": "test", "max_turns": 1, "timeout_ms": 5000 }
  })");
  return root;
}

std::string fake_server_binary() {
  return (std::filesystem::path(build_root()) / "tests" / "mcp_fake_server").string();
}

}  // namespace

// AC-4：未信任 ⇒ 项目级配置**不生效**（假 server 未被拉起）+ 有告警。
TEST_CASE("project MCP config is ignored when the project is NOT trusted",
          "[mcp][project-config][e2e][ac4]") {
  const std::string server = fake_server_binary();
  REQUIRE(std::filesystem::exists(server));

  TempDirGuard tmp("untrusted");
  const auto home = tmp.dir() / "home";
  tmp.make_dir(home);
  const auto log_path = tmp.dir() / "server.log";
  const auto root = make_project(tmp, log_path.string(), server);

  const auto run = run_demo(root, home, "");
  INFO("demo output:\n" << run.output);

  // 未信任 ⇒ 4.3 的告警在（复用同一次信任决策）。
  CHECK(run.output.find("is NOT trusted") != std::string::npos);
  // 未信任 + 项目级文件存在 ⇒ 明确的"已忽略"告警（点名路径）。
  CHECK(run.output.find("project MCP config") != std::string::npos);
  CHECK(run.output.find("IGNORED") != std::string::npos);
  // 关键断言：假 server **从未被拉起** ⇒ server 侧原始字节日志文件不存在。
  CHECK_FALSE(tmp.exists(log_path));
  // 也就不该有 "MCP server ready"。
  CHECK(run.output.find("MCP server ready") == std::string::npos);
}

// AC-5：已信任 ⇒ 项目级配置**生效**（假 server 被拉起并完成握手）。
TEST_CASE("project MCP config takes effect when the project IS trusted",
          "[mcp][project-config][e2e][ac5]") {
  const std::string server = fake_server_binary();
  REQUIRE(std::filesystem::exists(server));

  TempDirGuard tmp("trusted");
  const auto home = tmp.dir() / "home";
  tmp.make_dir(home);
  const auto log_path = tmp.dir() / "server.log";
  const auto root = make_project(tmp, log_path.string(), server);

  const auto run = run_demo(root, home, "--trust=trusted");
  INFO("demo output:\n" << run.output);

  // 项目级配置被加载。
  CHECK(run.output.find("project MCP config loaded") != std::string::npos);
  // server 就绪 ⇒ 工具注册成功。
  CHECK(run.output.find("MCP server ready: projfs") != std::string::npos);
  // 关键断言：server 侧**原始字节**里有 initialize ⇒ 确实被拉起并握了手。
  REQUIRE(tmp.exists(log_path));
  const std::string log = tmp.read(log_path);
  CHECK(log.find("initialize") != std::string::npos);
}

// AC-6：项目级配置损坏 ⇒ **只降级项目级**（全局配置照常生效）。
// （critic SHOULD_FIX 3：这条 AC 原先**没有任何用例** ⇒ 回归时不会红。）
TEST_CASE("broken project MCP config only degrades the project layer", "[mcp][project-config][e2e][ac6]") {
  const std::string server = fake_server_binary();
  REQUIRE(std::filesystem::exists(server));

  TempDirGuard tmp("broken-project");
  const auto home = tmp.dir() / "home";
  tmp.make_dir(home / ".hydraforge");
  const auto log_path = tmp.dir() / "server.log";

  // 全局配置：**合法**且含一个真 server（⇒ 它必须照常起来）。
  std::ostringstream global_json;
  global_json << "{\n  \"version\": 1,\n  \"servers\": {\n    \"globalsrv\": {\n"
              << "      \"type\": \"stdio\",\n"
              << "      \"command\": \"" << server << "\",\n"
              << "      \"args\": [\"--echo\", \"--log\", \"" << log_path.string() << "\"],\n"
              << "      \"timeout\": 5\n    }\n  }\n}\n";
  {
    std::ofstream out(home / ".hydraforge" / "mcp.json");
    out << global_json.str();
  }

  // 项目级配置：**损坏**（非法 JSON）。
  const auto root = tmp.dir() / "proj";
  tmp.make_dir(root / ".git");
  tmp.make_dir(root / ".hydraforge");
  tmp.write(root / ".hydraforge" / "mcp.json", "{ this is not json ");
  tmp.write(root / "config.json", R"({
    "schema_version": "1.0",
    "app_id": "pdk_chat_demo_project_mcp_e2e",
    "providers": { "mock": { "models": { "test": { "model": "mock-llm-v1" } } } },
    "agent": { "provider": "mock", "model": "test", "max_turns": 1, "timeout_ms": 5000 }
  })");

  const auto run = run_demo(root, home, "--trust=trusted");
  INFO("demo output:\n" << run.output);

  // 项目级坏 ⇒ 响亮告警（不静默忽略）。
  CHECK(run.output.find("project MCP config ignored") != std::string::npos);
  // **全局照常**（这才是「只降级项目级」的可观测形态）。
  CHECK(run.output.find("MCP server ready: globalsrv") != std::string::npos);
  // 且全局那个 server 真被拉起（server 侧原始字节有 initialize）。
  REQUIRE(tmp.exists(log_path));
  CHECK(tmp.read(log_path).find("initialize") != std::string::npos);
}

// critic SHOULD_FIX 1：同名覆盖 MUST **可见** —— 否则「用户级的 server 被项目级顶掉了」
// 与「用户级本来就没配」在输出上无法区分（项目级一条 enabled:false 就能静默停用用户级的 server）。
TEST_CASE("a project entry replacing a global server is visible in the output",
          "[mcp][project-config][e2e][diagnostic]") {
  const std::string server = fake_server_binary();
  REQUIRE(std::filesystem::exists(server));

  TempDirGuard tmp("override");
  const auto home = tmp.dir() / "home";
  tmp.make_dir(home / ".hydraforge");
  const auto log_path = tmp.dir() / "server.log";

  // 全局：server `fs`（enabled ⇒ 会被拉起）。
  {
    std::ostringstream global_json;
    global_json << "{\n  \"version\": 1,\n  \"servers\": {\n    \"fs\": {\n"
                << "      \"type\": \"stdio\",\n"
                << "      \"command\": \"" << server << "\",\n"
                << "      \"args\": [\"--echo\", \"--log\", \"" << log_path.string() << "\"],\n"
                << "      \"timeout\": 5\n    }\n  }\n}\n";
    std::ofstream out(home / ".hydraforge" / "mcp.json");
    out << global_json.str();
  }

  // 项目级：同名 `fs`，但 `enabled: false` ⇒ 整条覆盖 ⇒ 全局那个被停用。
  const auto root = tmp.dir() / "proj";
  tmp.make_dir(root / ".git");
  tmp.make_dir(root / ".hydraforge");
  tmp.write(root / ".hydraforge" / "mcp.json", R"({
    "version": 1,
    "servers": { "fs": { "type": "stdio", "command": "/bin/true", "enabled": false } }
  })");
  tmp.write(root / "config.json", R"({
    "schema_version": "1.0",
    "app_id": "pdk_chat_demo_project_mcp_e2e",
    "providers": { "mock": { "models": { "test": { "model": "mock-llm-v1" } } } },
    "agent": { "provider": "mock", "model": "test", "max_turns": 1, "timeout_ms": 5000 }
  })");

  const auto run = run_demo(root, home, "--trust=trusted");
  INFO("demo output:\n" << run.output);

  // 覆盖**可见**：点名被取代的 server。
  CHECK(run.output.find("overrides global server 'fs'") != std::string::npos);
  // 覆盖**生效**：全局那个 server 没有被拉起（被项目级整条停用）。
  CHECK(run.output.find("MCP server ready: fs") == std::string::npos);
  CHECK_FALSE(tmp.exists(log_path));
}

// AC-7：宿主 MUST 复用**同一次**信任决策（不二次询问 / 不二次落盘）。
//
// 为什么用**源码级**守卫而不是行为断言：
//   行为上「问了几次」在非交互环境（stdin 是管道 ⇒ `isatty` 为假）根本不会发生询问
//   ⇒ 行为断言恒绿、恒无判别力。
//   真正的不变量是「**调用点只有一处**」⇒ 源码级计数才有判别力
//   （形态同仓内既有的 source guard 先例：`tests/test_provider_llm_tool_empty.cpp`）。
// ⚠️ 计数只认**调用形态** `trust::resolve_project_trust(`（注释里出现函数名不算）。
TEST_CASE("trust decision is computed at exactly ONE call site (source-level guard)",
          "[mcp][project-config][e2e][ac7]") {
  const auto source_path = std::filesystem::path(agenticdsl::test::repo_root()) /
                            "examples" / "pdk_chat_demo" / "main.cpp";
  REQUIRE(std::filesystem::exists(source_path));
  std::ifstream in(source_path);
  REQUIRE(in.is_open());
  std::ostringstream buffer;
  buffer << in.rdbuf();
  const std::string source = buffer.str();

  const std::string call = "trust::resolve_project_trust(";
  std::size_t count = 0;
  for (std::size_t pos = source.find(call); pos != std::string::npos;
       pos = source.find(call, pos + call.size())) {
    ++count;
  }
  INFO("call sites of trust::resolve_project_trust( = " << count);
  CHECK(count == 1);
}
