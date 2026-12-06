// tests/test_mcp_stdio_transport.cpp
// 功能描述：MCP stdio transport 守卫（Phase 4.1 T2.5）——真 spawn、真管道、真超时。
// 覆盖的硬约束：3（换行分帧，不用长度头）、4（stderr 只当日志）、15（单行上限 + 帧错位）。
// fixture：build_root()/tests/mcp_fake_server（真子进程，见 tests/support/）。
// 隔离性：不读写 $HOME；raw 字节日志写临时目录并在析构删除（per AGENTS.md 模式 #10）。
// 作者：Phase 4.1 T2.5
// 最后修改日期：2026-12-05
#include "catch_amalgamated.hpp"

#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "common/mcp/mcp_client.h"
#include "common/mcp/mcp_stdio_transport.h"
#include "test_helpers/repo_paths.h"

using namespace agenticdsl;
using mcp::McpClient;
using mcp::McpServerConfig;
using mcp::McpTransportKind;
using nlohmann::json;

namespace {

std::string fake_server_path() {
  namespace fs = std::filesystem;
  const fs::path candidate = fs::path(agenticdsl::test::build_root()) / "tests" / "mcp_fake_server";
  return candidate.string();
}

/// 一个 stdio server 配置，命令指向 fixture。
McpServerConfig server_with(std::vector<std::string> extra_args, int timeout_ms = 4000) {
  McpServerConfig cfg;
  cfg.name = "probe";
  cfg.transport = McpTransportKind::kStdio;
  cfg.command = fake_server_path();
  cfg.args = std::move(extra_args);
  cfg.timeout_ms = timeout_ms;
  return cfg;
}

class TempDir {
 public:
  explicit TempDir(const std::string& tag) {
    std::error_code ec;
    base_ = std::filesystem::temp_directory_path(ec) /
            ("mcp-stdio-" + tag + "-" + std::to_string(::getpid()) + "-" +
             std::to_string(counter()++));
    std::filesystem::remove_all(base_, ec);
    std::filesystem::create_directories(base_, ec);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(base_, ec);
  }
  std::filesystem::path file(const std::string& name) const { return base_ / name; }
  std::string text(const std::filesystem::path& path) const {
    std::ifstream in(path);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  }

 private:
  static int& counter() {
    static int value = 0;
    return value;
  }
  std::filesystem::path base_;
};

std::unique_ptr<McpClient> make_client(std::vector<std::string> args, int timeout_ms = 4000,
                                      std::int64_t handshake_timeout_ms = 5000) {
  auto transport =
      std::make_unique<mcp::McpStdioTransport>(server_with(std::move(args), timeout_ms));
  mcp::McpClientOptions options;
  // 握手超时与 server 级 `timeout`（= 单次 tools/call 上限，design D5）是**两个**旋钮：
  // 想测 tools/call 的超时就得给 client 显式设握手超时，否则测的是另一个旋钮。
  options.handshake_timeout_ms = handshake_timeout_ms;
  return std::make_unique<mcp::McpClient>(std::unique_ptr<mcp::McpTransport>(std::move(transport)),
                                         options);
}

}  // namespace

TEST_CASE("MCP stdio: fixture binary exists and is executable", "[mcp][stdio]") {
  // 这一条把「fixture 没被构建 / 路径写死旧 checkout」变成**显式失败**，
  // 而不是让后面的用例静默跳过（静默跳过 = 覆盖率损失看不见，AGENTS.md 模式 #10）。
  const std::string path = fake_server_path();
  INFO("path=" << path);
  REQUIRE(std::filesystem::exists(path));
  CHECK(::access(path.c_str(), X_OK) == 0);
}

TEST_CASE("MCP stdio: handshake over a real subprocess works", "[mcp][stdio][ac3]") {
  auto client = make_client({});
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  REQUIRE(info.has_value());
  CHECK(info->protocol_version == mcp::kProtocolVersion);
  CHECK(info->name == "fake-stdio-server");

  auto tools = client->list_tools(3000);
  REQUIRE(tools.has_value());
  REQUIRE(tools->size() == 1);
  CHECK((*tools)[0].name == "echo_tool");
  client->close();
}

TEST_CASE("MCP stdio: frames are newline-delimited, NOT length-headered",
          "[mcp][stdio][ac3][ac15]") {
  TempDir tmp("frames");
  const auto log = tmp.file("raw.log");
  auto client = make_client({"--log", log.string()});
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());
  REQUIRE(client->list_tools(3000).has_value());
  client->close();

  const std::string raw = tmp.text(log);
  INFO("raw=" << raw.substr(0, 400));
  REQUIRE(!raw.empty());

  // 帧 = 一行一条：server 侧 getline 读到的每条记录里**不得**再含换行，
  // 也不得出现 LSP 式 `Content-Length:` 头（照抄 skill_interpreter 的分帧就会留下它）。
  CHECK(raw.find("Content-Length") == std::string::npos);
  CHECK(raw.find("Content-length") == std::string::npos);

  // 每条 RECV 记录都是一整条 JSON（首尾配对）⇒ 说明发送端确实用换行封了帧。
  std::size_t records = 0;
  std::size_t complete = 0;
  std::ifstream in(log);
  std::string line;
  while (std::getline(in, line)) {
    const std::size_t brace = line.find('{');
    if (brace == std::string::npos) continue;
    ++records;
    json parsed = json::parse(line.substr(brace), nullptr, false);
    if (!parsed.is_discarded() && parsed.is_object()) ++complete;
  }
  CHECK(records >= 2);
  CHECK(records == complete);  // 没有半条消息 ⇒ 帧边界正确
}

TEST_CASE("MCP stdio: stderr noise is NOT treated as an error", "[mcp][stdio][ac4]") {
  // server 先往 stderr 写日志再正常应答。若实现把 stderr 当错误信号
  // （或把 stderr 内容混进 stdout 帧），握手就会失败。
  auto client = make_client({"--stderr", "3", "--stderr-then-ok"});
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  REQUIRE(info.has_value());
  auto tools = client->list_tools(3000);
  REQUIRE(tools.has_value());
  CHECK(tools->size() == 1);
  client->close();
}

TEST_CASE("MCP stdio: silent server -> readable timeout (not a hang, not a crash)",
          "[mcp][stdio][ac12]") {
  auto client = make_client({"--silent"}, 1200, 1200);
  REQUIRE(client->open().has_value());
  const auto start = std::chrono::steady_clock::now();
  auto info = client->handshake();
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();

  REQUIRE_FALSE(info.has_value());
  CHECK(info.error().find("timed out") != std::string::npos);
  // 真等过 deadline（否则说明是秒退的假超时），也别拖太久（超时得真的生效）。
  CHECK(elapsed >= 800);
  CHECK(elapsed < 4000);
  client->close();
}

TEST_CASE("MCP stdio: server-level timeout bounds a call without slowing the handshake",
          "[mcp][stdio][ac12]") {
  // design D5：`timeout` 是**单次 tools/call** 的上限；握手另有自己的（更短的）上限。
  // 这里握手快、tools/list 拖 3s、server timeout 800ms ⇒ tools/list 必须 ~800ms 失败，
  // 而不是跟着握手值等，也不能把 server 级值漏掉变成 3s 成功。
  auto client = make_client({"--slow-list", "3000"}, 800, 5000);
  REQUIRE(client->open().has_value());
  const auto hs_start = std::chrono::steady_clock::now();
  REQUIRE(client->handshake().has_value());
  const auto hs_elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - hs_start)
                              .count();
  CHECK(hs_elapsed < 1500);  // 握手没被 tools 的慢拖走

  const auto start = std::chrono::steady_clock::now();
  auto tools = client->list_tools(800);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  REQUIRE_FALSE(tools.has_value());
  CHECK(tools.error().find("timed out") != std::string::npos);
  CHECK(elapsed >= 600);
  CHECK(elapsed < 2500);
  client->close();
}

TEST_CASE("MCP stdio: server exit is detected fast, not by waiting out the timeout",
          "[mcp][stdio][ac11]") {
  // server 答完 initialize 就退出。要验的**性质**是：死掉的通道要**快速**给出
  // 「已关闭」类可读原因，而不是白等一个 timeout。
  // 退出点落在 notifications/initialized 之前 ⇒ 那一刻起通道已死，失败可能出现在
  // 握手（写通知 EPIPE）也可能出现在下一个请求 —— 两种都算通过，但都必须快且可读。
  auto client = make_client({"--exit-after-init"}, 5000, 5000);
  REQUIRE(client->open().has_value());

  const auto start = std::chrono::steady_clock::now();
  std::string reason;
  auto info = client->handshake();
  if (info.has_value()) {
    auto tools = client->list_tools(5000);
    REQUIRE_FALSE(tools.has_value());
    reason = tools.error();
  } else {
    reason = info.error();
  }
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();

  const bool closed_like = reason.find("closed") != std::string::npos ||
                           reason.find("exited") != std::string::npos ||
                           reason.find("Broken pipe") != std::string::npos ||
                           reason.find("broken") != std::string::npos;
  INFO("reason=" << reason);
  CHECK(closed_like);
  CHECK(elapsed < 4000);  // 远小于 5000ms deadline ⇒ 靠 EOF/收尸发现，不是靠超时兜
  client->close();
}

TEST_CASE("MCP stdio: dead server with a surviving fd holder is detected without waiting",
          "[mcp][stdio][ac12]") {
  // 真实场景：MCP server 自己 fork 出工作子进程并**继承了 stdout 管道**。
  // 直接子进程已退出，但写端没全关 ⇒ read 永远不会 EOF ⇒ 只靠管道语义就会白等到 timeout。
  // 这条用例是让 receive() 里「poll 空闲时收一次尸」成为**承重**代码的唯一场景。
  auto client = make_client({"--fork-hold"}, 5000, 5000);
  REQUIRE(client->open().has_value());
  const auto handshake = client->handshake();
  INFO("handshake error=" << (handshake.has_value() ? std::string("none") : handshake.error()));
  REQUIRE(handshake.has_value());

  const auto start = std::chrono::steady_clock::now();
  auto tools = client->list_tools(5000);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  REQUIRE_FALSE(tools.has_value());
  INFO("error=" << tools.error());
  const bool closed_like = tools.error().find("exited") != std::string::npos ||
                           tools.error().find("closed") != std::string::npos;
  CHECK(closed_like);
  // 靠收尸发现 ⇒ 远快于 5000ms deadline。给足抖动余量（CI 慢机上也得早于超时）。
  CHECK(elapsed < 2500);
  client->close();
}

TEST_CASE("MCP stdio: non-JSON on stdout is a frame error, not a silently eaten message",
          "[mcp][stdio][ac4][ac15]") {
  // 规范：stdout 只允许 MCP 消息。这里 server 先吐一行人类日志。
  // 期望：判错并**置死**通道 —— 「跳过这行继续」会让每条消息错位一格，
  // 症状退化成莫名其妙的超时，比直接断开更难诊断。
  auto client = make_client({"--garbage-stdout"}, 2500);
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  REQUIRE_FALSE(info.has_value());
  CHECK(info.error().find("non-JSON") != std::string::npos);
  client->close();
}

TEST_CASE("MCP stdio: multi-line (pretty) JSON is a frame error", "[mcp][stdio][ac3][ac15]") {
  auto client = make_client({"--pretty"}, 2500);
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  REQUIRE_FALSE(info.has_value());
  CHECK(info.error().find("non-JSON") != std::string::npos);
  client->close();
}

TEST_CASE("MCP stdio: truncated message at EOF is a frame error", "[mcp][stdio][ac15]") {
  auto client = make_client({"--no-newline-eof"}, 2500);
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  REQUIRE_FALSE(info.has_value());
  CHECK(info.error().find("mid-message") != std::string::npos);
  client->close();
}

TEST_CASE("MCP stdio: over-long line is refused instead of buffered without bound",
          "[mcp][stdio][ac15]") {
  // 单行上限 8 MiB；fixture 吐 9 MiB。断言「拒绝 + 原因点名上限」，
  // 而不是让 read_buf_ 无限增长（OOM 面）。
  auto client = make_client({"--huge"}, 8000);
  REQUIRE(client->open().has_value());
  const auto start = std::chrono::steady_clock::now();
  auto info = client->handshake();
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  REQUIRE_FALSE(info.has_value());
  CHECK(info.error().find("exceeds") != std::string::npos);
  // 判定语义不变（置死、不跳过），但错误必须带**内容样本**用于归因：
  // 「server 回了个巨大结果」与「一行垃圾把帧撑爆」后续处置不同，只看字节数分不出来。
  CHECK(info.error().find("head={") != std::string::npos);
  // 样本受 120 字节上限约束 ⇒ 整条错误信息不可能带出 9 MiB。
  CHECK(info.error().size() < 4096);
  CHECK(elapsed < 7000);
  client->close();
}

TEST_CASE("MCP stdio: a CR-only server (line terminator is CR) is handled",
          "[mcp][stdio][ac2]") {
  // 只用 '\r' 作行终止符的 server。旧实现只按 '\n' 切帧 ⇒ 永远等不到一条完整消息
  // ⇒ 握手只能等到超时（本条即 D-2 的 RED 起点）。
  // 断言「握手 + tools/list 都正常」而不是「某个错误文案」：CR-only 是**合规**的
  // 行终止符形态，处理不了它属于实现缺陷。
  auto client = make_client({"--cr-only"}, 3000, 4000);
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  INFO("error=" << (info.has_value() ? std::string("none") : info.error()));
  REQUIRE(info.has_value());
  CHECK(info->protocol_version == mcp::kProtocolVersion);
  CHECK(info->name == "fake-stdio-server");
  auto tools = client->list_tools(3000);
  REQUIRE(tools.has_value());
  REQUIRE(tools->size() == 1);
  CHECK((*tools)[0].name == "echo_tool");
  client->close();
}

TEST_CASE("MCP stdio: a CRLF terminator split across reads still yields exactly one message",
          "[mcp][stdio][ac3]") {
  // fixture 先写 '\r'、**稍后**才写 '\n' ⇒ 客户端那一次 read() 只拿到半截终止符。
  // 要求：不产生**空消息**（否则会被当成非 JSON 行 ⇒ 帧错误）、不把一条消息劈成两条。
  // ⚠️ 这一条对**旧实现也是绿的**（旧实现等 '\n' 再整条切）⇒ 它是**回归守卫**，
  //    守的是「放宽成 CR 之后不能把 CRLF 劈成两条」。
  auto client = make_client({"--crlf-split"}, 3000, 4000);
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  INFO("error=" << (info.has_value() ? std::string("none") : info.error()));
  REQUIRE(info.has_value());
  auto tools = client->list_tools(3000);
  REQUIRE(tools.has_value());
  REQUIRE(tools->size() == 1);
  CHECK((*tools)[0].name == "echo_tool");
  client->close();
}

TEST_CASE("MCP stdio: several complete messages arriving together are all delivered in order",
          "[mcp][stdio][ac5]") {
  // fixture 的 --batch 模式用**一次 write** 写出 3 条响应 ⇒ 客户端那一次 read()
  // 拿到的是「一次读到多条完整消息」⇒ transport 必须逐条、按序交出去（不丢不重）。
  McpServerConfig cfg = server_with({"--batch", "3"}, 4000);
  mcp::McpStdioTransport transport(cfg);
  std::string error;
  REQUIRE(transport.open(error));

  json request;
  request["jsonrpc"] = "2.0";
  request["id"] = 1;
  request["method"] = "tools/list";
  REQUIRE(transport.send(request, error));

  for (int k = 1; k <= 3; ++k) {
    json msg;
    const auto outcome = transport.receive(msg, mcp::steady_now_ms() + 3000, error);
    INFO("k=" << k << " error=" << error);
    REQUIRE(outcome == mcp::McpReceive::kMessage);
    REQUIRE(msg.contains("id"));
    CHECK(msg["id"] == 900 + k);
    REQUIRE(msg.contains("result"));
    CHECK(msg["result"]["batch"] == k);
  }
  transport.close();
}

TEST_CASE("MCP stdio: missing executable is a readable open failure", "[mcp][stdio]") {
  McpServerConfig cfg;
  cfg.name = "ghost";
  cfg.command = "/nonexistent/mcp-server-that-does-not-exist";
  mcp::McpStdioTransport transport(cfg);
  std::string error;
  CHECK_FALSE(transport.open(error));
  CHECK(error.find("posix_spawn") != std::string::npos);
}

TEST_CASE("MCP stdio: empty command is refused before spawning anything", "[mcp][stdio]") {
  McpServerConfig cfg;
  cfg.name = "empty";
  mcp::McpStdioTransport transport(cfg);
  std::string error;
  CHECK_FALSE(transport.open(error));
  CHECK(error.find("non-empty command") != std::string::npos);
}

TEST_CASE("MCP stdio: close() is idempotent and leaves no child behind", "[mcp][stdio][ac11]") {
  // `child_alive()` 是这个用例的**唯一**判据来源：没有它，「close 有没有真的收尸」
  // 就只能靠「进程没崩」推断（而僵尸进程不会让任何断言变红）。
  McpServerConfig cfg;
  cfg.name = "probe";
  cfg.command = fake_server_path();
  cfg.timeout_ms = 4000;
  mcp::McpStdioTransport transport(cfg);
  std::string error;
  REQUIRE(transport.open(error));
  CHECK(transport.child_alive());  // spawn 确实产活了子进程（不是「open 返回 true 但进程已死」）

  transport.close();
  CHECK_FALSE(transport.child_alive());  // 已回收，不留 pid
  transport.close();                     // 二次 close 不得崩、不得对已回收的 pid 再动手
  SUCCEED("double close survived");
}

TEST_CASE("MCP stdio: server->client request is skipped, our request still completes",
          "[mcp][stdio][ac14]") {
  auto client = make_client({"--server-request"});
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());
  auto tools = client->list_tools(3000);
  REQUIRE(tools.has_value());
  CHECK(tools->size() == 1);
  client->close();
}

TEST_CASE("MCP stdio: server-level env override and cwd reach the child", "[mcp][stdio]") {
  // 用 `/bin/sh` 当 server：它把 `$MCP_TEST_VAR` 与 `$(pwd)` 回显进
  // initialize 的 `instructions` 字段 ⇒ 客户端解析后**可直接断言**。
  // 为什么不用 fixture 二进制：fixture 不读 env/cwd，另加模式只是为了测 transport
  // 已经负责的两件事（posix_spawn 的 envp 与 addchdir_np）。
  std::string script = R"MCPSCRIPT(
while IFS= read -r line; do
  id=$(printf %s "$line" | sed -n 's/.*"id":\([0-9]*\).*/\1/p')
  case "$line" in
    *initialize*)
      echo "{\"jsonrpc\":\"2.0\",\"id\":$id,\"result\":{\"protocolVersion\":\"VERSIONPLACEHOLDER\",\"capabilities\":{},\"serverInfo\":{\"name\":\"sh\"},\"instructions\":\"$MCP_TEST_VAR@$(pwd)\"}}"
      ;;
    *notifications*) : ;;
    *) echo "{\"jsonrpc\":\"2.0\",\"id\":$id,\"result\":{\"tools\":[]}}" ;;
  esac
done
)MCPSCRIPT";
  // 协议版本从常量注入，不在脚本里写死第二份（写死会随支持集漂移）。
  const std::string placeholder = "VERSIONPLACEHOLDER";
  const std::string expected_version = mcp::kProtocolVersion;
  script.replace(script.find(placeholder), placeholder.size(), expected_version);

  McpServerConfig cfg;
  cfg.name = "sh";
  cfg.command = "/bin/sh";
  cfg.args = {"-c", script};
  cfg.env = {{"MCP_TEST_VAR", "seen"}};
  cfg.cwd = "/tmp";
  cfg.timeout_ms = 5000;

  auto transport = std::make_unique<mcp::McpStdioTransport>(cfg);
  auto client =
      std::make_unique<mcp::McpClient>(std::unique_ptr<mcp::McpTransport>(std::move(transport)));
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  REQUIRE(info.has_value());
  INFO("instructions=" << info->instructions);
  // env 覆盖 + cwd 都到位才算 posix_spawn 的两条参数真的生效（只验 open() 成功是不够的）。
  CHECK(info->instructions.rfind("seen@", 0) == 0);
  CHECK(info->instructions.find("/tmp") != std::string::npos);
  client->close();
}

TEST_CASE("MCP stdio: invalid cwd is refused, not silently ignored", "[mcp][stdio]") {
  McpServerConfig cfg;
  cfg.name = "badcwd";
  cfg.command = "/bin/sh";
  cfg.args = {"-c", "cat"};
  cfg.cwd = "/definitely/not/a/real/directory";
  mcp::McpStdioTransport transport(cfg);
  std::string error;
  // addchdir_np 对不存在目录的成功与否依 glibc 版本而定；**要么**开失败，
  // **要么**开成功但子进程起不来/立刻退出 ⇒ 不得表现为「正常但行为未知」。
  const bool opened = transport.open(error);
  if (opened) {
    std::string io_error;
    json unused;
    const auto outcome = transport.receive(unused, mcp::steady_now_ms() + 1500, io_error);
    CHECK(outcome != mcp::McpReceive::kMessage);
  } else {
    CHECK(error.find("cwd") != std::string::npos);
  }
  transport.close();
}
