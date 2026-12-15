// tests/test_pdk_chat_demo_modes.cpp
// 功能描述：Pi #65 / #66 / #69 —— CLI 的三种输出模式（interactive / print / json）共用同一
//           agent + session；`--mode json` 是严格 JSONL；非 TTY 自动降级到 print；
//           死 flag `--offline` 已删除。
// 设计依据：openspec/changes/archive/2026-12-01-interfaces-json/specs/interfaces-json/spec.md
// 作者：HydraForge interfaces-json change
// 最后修改日期：2026-12-01
#include <catch_amalgamated.hpp>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

namespace fs = std::filesystem;

namespace {

struct RunResult {
  int exit_code = -1;
  std::string out;
  std::string err;
};

std::string read_file(const std::string& path) {
  std::ifstream f(path);
  std::ostringstream oss;
  oss << f.rdbuf();
  return oss.str();
}

/// 以子进程跑 demo：stdin 来自临时文件，stdout / stderr 各自落文件（避免 pipe 死锁）。
/// HOME 指向临时目录 ⇒ 会话文件不污染真实 `~/.hydraforge/sessions/`。
RunResult run_demo(const std::string& stdin_text, const std::vector<std::string>& args,
                   const std::string& mock_fixture = "", const std::string& cwd = "") {
#ifndef PDK_CHAT_DEMO_PATH
  throw std::runtime_error("PDK_CHAT_DEMO_PATH not defined");
#else
  static std::atomic<int> counter{0};
  const std::string base = "/tmp/opencode/demo_modes_" + std::to_string(::getpid()) + "_" +
                           std::to_string(counter.fetch_add(1));
  const std::string in_path = base + ".in";
  const std::string out_path = base + ".out";
  const std::string err_path = base + ".err";
  const std::string home = base + "_home";
  fs::create_directories(home);
  {
    std::ofstream f(in_path);
    f << stdin_text;
  }

  const pid_t pid = ::fork();
  REQUIRE(pid >= 0);
  if (pid == 0) {
    const int fd_in = ::open(in_path.c_str(), O_RDONLY);
    const int fd_out = ::open(out_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    const int fd_err = ::open(err_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd_in < 0 || fd_out < 0 || fd_err < 0) ::_exit(126);
    ::dup2(fd_in, STDIN_FILENO);
    ::dup2(fd_out, STDOUT_FILENO);
    ::dup2(fd_err, STDERR_FILENO);
    ::setenv("HOME", home.c_str(), 1);
    if (!mock_fixture.empty()) {
      ::setenv("HYDRAFORGE_DEMO_MOCK_RESPONSE", mock_fixture.c_str(), 1);
    }
    if (!cwd.empty() && ::chdir(cwd.c_str()) != 0) ::_exit(126);

    std::vector<std::string> owned;
    owned.push_back(PDK_CHAT_DEMO_PATH);
    for (const auto& a : args) owned.push_back(a);
    std::vector<char*> argv;
    for (auto& s : owned) argv.push_back(const_cast<char*>(s.c_str()));
    argv.push_back(nullptr);
    ::execv(PDK_CHAT_DEMO_PATH, argv.data());
    ::_exit(127);
  }

  // 看门狗：子进程挂住时杀掉，避免把 ctest 一起拖死
  int status = 0;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
  while (true) {
    const pid_t r = ::waitpid(pid, &status, WNOHANG);
    if (r == pid) break;
    if (r < 0) break;
    if (std::chrono::steady_clock::now() > deadline) {
      ::kill(pid, SIGKILL);
      ::waitpid(pid, &status, 0);
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }

  RunResult result;
  result.exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
  result.out = read_file(out_path);
  result.err = read_file(err_path);
  std::error_code ec;
  fs::remove(in_path, ec);
  fs::remove(out_path, ec);
  fs::remove(err_path, ec);
  fs::remove_all(home, ec);
  return result;
#endif
}

std::vector<std::string> split_lines(const std::string& text) {
  std::vector<std::string> lines;
  std::string current;
  for (const char c : text) {
    if (c == '\n') {
      lines.push_back(current);
      current.clear();
    } else {
      current.push_back(c);
    }
  }
  if (!current.empty()) lines.push_back(current);
  return lines;
}

}  // namespace

TEST_CASE("--mode json emits strict JSONL with a session header first",
          "[modes][json][pi-66]") {
  const auto r = run_demo("hello json\n", {"--mock", "--mode", "json"});
  REQUIRE(r.exit_code == 0);

  const auto lines = split_lines(r.out);
  REQUIRE(lines.size() >= 5);
  for (const auto& line : lines) {
    REQUIRE_FALSE(line.empty());
    // 每行都必须是**完整**的 JSON 对象（严格 JSONL：一行一对象）
    const auto parsed = nlohmann::json::parse(line, nullptr, /*allow_exceptions=*/false);
    REQUIRE_FALSE(parsed.is_discarded());
    REQUIRE(parsed.is_object());
    REQUIRE(parsed.contains("seq"));
    REQUIRE(parsed.contains("ts_ms"));
    REQUIRE(parsed.contains("type"));
  }

  // 首行 = 会话头
  const auto header = nlohmann::json::parse(lines.front());
  REQUIRE(header["type"] == "session");
  REQUIRE(header["protocol"] == 1);
  REQUIRE_FALSE(header["session_id"].get<std::string>().empty());
  REQUIRE(header["provider"] == "mock");

  // seq 单调递增（从 0 开始，步长 1）
  for (std::size_t i = 0; i < lines.size(); ++i) {
    REQUIRE(nlohmann::json::parse(lines[i])["seq"].get<std::uint64_t>() == i);
  }

  // 协议必备事件：input / message_update（delta-only）/ result / shutdown
  std::vector<std::string> types;
  for (const auto& line : lines) types.push_back(nlohmann::json::parse(line)["type"]);
  REQUIRE(std::count(types.begin(), types.end(), "input") == 1);
  REQUIRE(std::count(types.begin(), types.end(), "message_update") == 1);
  REQUIRE(std::count(types.begin(), types.end(), "result") == 1);
  REQUIRE(std::count(types.begin(), types.end(), "shutdown") == 1);
  REQUIRE(types.back() == "shutdown");

  // stdout 只放协议：没有任何人类可读的诊断
  REQUIRE(r.out.find("[main]") == std::string::npos);
  REQUIRE(r.out.find("[INFO]") == std::string::npos);
}

TEST_CASE("--mode json puts message_update before the result of the same turn",
          "[modes][json][pi-66]") {
  const auto r = run_demo("ordering\n", {"--mock", "--mode", "json"});
  REQUIRE(r.exit_code == 0);

  std::size_t update_seq = 0;
  std::size_t result_seq = 0;
  bool has_update = false;
  bool has_result = false;
  for (const auto& line : split_lines(r.out)) {
    const auto parsed = nlohmann::json::parse(line);
    if (parsed["type"] == "message_update") {
      has_update = true;
      update_seq = parsed["seq"].get<std::size_t>();
      // delta-only：只带增量字段，不重发全文
      REQUIRE(parsed.contains("delta"));
      REQUIRE_FALSE(parsed.contains("text"));
    } else if (parsed["type"] == "result") {
      has_result = true;
      result_seq = parsed["seq"].get<std::size_t>();
    }
  }
  REQUIRE(has_update);
  REQUIRE(has_result);
  REQUIRE(update_seq < result_seq);
}

TEST_CASE("--mode json handles one turn per input line", "[modes][json][pi-66]") {
  const auto r = run_demo("first\nsecond\n", {"--mock", "--mode", "json"});
  REQUIRE(r.exit_code == 0);

  int inputs = 0;
  int results = 0;
  for (const auto& line : split_lines(r.out)) {
    const auto parsed = nlohmann::json::parse(line);
    if (parsed["type"] == "input") ++inputs;
    if (parsed["type"] == "result") ++results;
  }
  REQUIRE(inputs == 2);
  REQUIRE(results == 2);
}

TEST_CASE("--print writes only the final assistant text to stdout", "[modes][print][pi-65]") {
  const auto r = run_demo("", {"--mock", "--print", "say hi"});
  REQUIRE(r.exit_code == 0);
  REQUIRE_FALSE(r.out.empty());
  // 只有最终文本：没有启动诊断、没有事件日志
  REQUIRE(r.out.find("[main]") == std::string::npos);
  REQUIRE(r.out.find("[INFO]") == std::string::npos);
  REQUIRE(r.out.find("User>") == std::string::npos);
  REQUIRE(r.out.find("Processed") != std::string::npos);
  // 诊断走 stderr
  REQUIRE(r.err.find("[main]") != std::string::npos);
}

TEST_CASE("non-TTY stdin auto-degrades to print mode", "[modes][print][pi-65]") {
  const auto r = run_demo("say hi\n", {"--mock"});
  REQUIRE(r.exit_code == 0);
  REQUIRE(r.out.find("[main]") == std::string::npos);
  REQUIRE(r.out.find("Processed") != std::string::npos);

  // 与显式 --print 的结果一致（同一 session 机制，只是入口不同）
  const auto explicit_print = run_demo("say hi\n", {"--mock", "--print"});
  REQUIRE(explicit_print.exit_code == 0);
  REQUIRE(explicit_print.out == r.out);
}

TEST_CASE("--print exits non-zero with clean stdout when the provider errors",
          "[modes][print][pi-65]") {
  // 需走 harness turn loop 路径（注入的 MockLLMProvider 才被调用）⇒ 自建 cwd + config.json
  // （与 scripts/acceptance/check-mode-equivalence.sh 同一做法）。
  // fixture 的 `error` 项注入 provider 失败（MockLLMProvider::set_simulate_error）。
  static std::atomic<int> counter{0};
  const fs::path dir = fs::path("/tmp/opencode") /
                       ("demo_modes_err_" + std::to_string(::getpid()) + "_" +
                        std::to_string(counter.fetch_add(1)));
  fs::create_directories(dir);
  {
    std::ifstream in("config.json");
    REQUIRE(in.good());
    nlohmann::json cfg = nlohmann::json::parse(in);
    cfg["agent"]["enable_turn_loop"] = true;
    cfg["agent"]["tools"] = nlohmann::json::array();  // 预检先于 provider：别引入未注册工具
    std::ofstream out(dir / "config.json");
    out << cfg.dump(2);
  }
  const auto r = run_demo(
      "", {"--mock", "--print", "say hi"},
      R"({"error":{"code":"server_error","message":"boom-provider-error"}})", dir.string());
  std::error_code ec;
  fs::remove_all(dir, ec);

  REQUIRE(r.exit_code != 0);
  // stdout 无杂讯：真正零输出；错误信息走 stderr
  REQUIRE(r.out.empty());
  REQUIRE(r.err.find("boom-provider-error") != std::string::npos);
}

TEST_CASE("--print with an empty prompt is a usage error", "[modes][print][pi-65]") {
  const auto r = run_demo("", {"--mock", "--print"});
  REQUIRE(r.exit_code == 2);
  REQUIRE(r.out.empty());
  REQUIRE(r.err.find("--print requires a prompt") != std::string::npos);
}

TEST_CASE("--offline is rejected as an unknown flag", "[modes][cli][pi-65]") {
  const auto r = run_demo("", {"--offline"});
  REQUIRE(r.exit_code != 0);
  REQUIRE(r.err.find("offline") != std::string::npos);
}
