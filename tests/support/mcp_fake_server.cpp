// tests/support/mcp_fake_server.cpp
// 功能描述：stdio transport 测试用的**假 MCP server**（一个真子进程，走真管道）。
//          不是 fake transport —— 环回那套见 tests/test_helpers/mcp_fake.h；
//          这里要验的正是 spawn / 换行分帧 / stderr 隔离 / 超时 / EOF 这些**进程级**行为，
//          只有真进程能测到（AGENTS.md 模式 #7：路径必须真跑，不能看代码推断）。
//
// 模式开关（argv）：
//   --version <v>        initialize 回指定协议版本（默认 2025-11-25）
//   --silent             收到消息**不回**（验超时）
//   --stderr <n>         往 stderr 写 n 行日志（验「stderr 只当日志」）
//   --stderr-then-ok     先写 stderr 再正常应答（同一进程内交错，最容易误判成错误）
//   --pretty             回**多行** JSON（帧错位场景）
//   --no-newline-eof     回一条**不带结尾换行**的消息后立刻退出（半截消息场景）
//   --slow <ms>          应答前 sleep
//   --slow-list <ms>     只拖慢 tools/list（验 tools/call 级 timeout 与握手超时分离）
//   --huge               回一条超过单行上限的消息（硬约束 15）
//   --pages <n>          tools/list 分 n 页（验游标循环）
//   --exit-after-init    initialize 答完就退出（EOF ⇒ kClosed）
//   --fork-hold          答完 initialize 后 fork 一个占住 stdout 的子进程再退出：
//                        管道写端**没有**全关 ⇒ 父进程读不到 EOF，但直接子进程已死
//                        ⇒ 只有 waitpid 收尸才能把「白等 timeout」变成「立刻已关闭」
//   --log <path>         把收到的**原始字节**按行记到文件（供测试断言帧格式）
//   --garbage-stdout     往 stdout 写一行非 JSON（人类日志污染 stdout）
//   --echo               tools/call 把收到的 arguments 原样回进 text（供 Phase 5 用）
//   --iserror            tools/call 回 isError=true
//   --proto-error        tools/call 回 JSON-RPC error
//   --image-block        tools/call 的 content 里混一个 image 块
//   --structured         tools/call 带 structuredContent
//   --server-request     initialize 之后插一条 server→client request
//   --cr-only            响应行终止符用 **CR**（只发 '\r'，不发 '\n'）
//   --crlf-split         响应先写 '\r'、**稍后**再写 '\n'（强制 CRLF 跨块到达）
//   --batch <n>          收到任意请求后，用**一次 write** 写出 n 条 JSON-RPC 响应
//                        （验「一次读到多条完整消息」）
//
// 作者：Phase 4.1 T2.5
// 最后修改日期：2026-12-06
#include <sys/time.h>
#include <sys/wait.h>

#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <unistd.h>

#include <nlohmann/json.hpp>

using nlohmann::json;

namespace {

struct Options {
  std::string version = "2025-11-25";
  bool silent = false;
  int stderr_lines = 0;
  bool stderr_then_ok = false;
  bool pretty = false;
  bool no_newline_eof = false;
  int slow_ms = 0;
  int slow_list_ms = 0;
  bool huge = false;
  int pages = 1;
  bool exit_after_init = false;
  bool fork_hold = false;
  std::string log_path;
  bool garbage_stdout = false;
  bool echo = false;
  bool is_error = false;
  bool proto_error = false;
  bool image_block = false;
  bool structured = false;
  bool server_request = false;
  bool cr_only = false;
  bool crlf_split = false;
  int batch = 0;
};

void sleep_ms(int ms) {
  timeval tv{};
  tv.tv_sec = ms / 1000;
  tv.tv_usec = static_cast<suseconds_t>((ms % 1000) * 1000);
  while (::select(0, nullptr, nullptr, nullptr, &tv) < 0 && errno == EINTR) {
    // select 被打断：把剩余时间当成已睡（测试里的抖动可接受）。
  }
}

void append_log(const std::string& path, const std::string& line) {
  if (path.empty()) return;
  std::ofstream out(path, std::ios::app);
  out << line << "\n";
}

/// 写出一条消息。**默认**紧凑单行 + 结尾换行（规范要求的帧）。
/// pretty 模式故意输出多行 —— 用来证明客户端会判帧错位而不是猜着解析。
void write_message(const json& message, const Options& opt) {
  const std::string text = opt.pretty ? message.dump(2) : message.dump();
  std::cout << text;
  if (opt.no_newline_eof) {
    std::cout << std::flush;
    _exit(0);  // 故意留半条消息就走
  }
  if (opt.crlf_split) {
    // 先写 '\r' 并 flush（客户端此刻**应当**已经能断帧），**稍后**再写 '\n'
    // ⇒ 强制制造「CRLF 跨块到达」这一形态（客户端必须不产生空消息、不劈开消息）。
    std::cout << "\r" << std::flush;
    sleep_ms(80);
    std::cout << "\n" << std::flush;
    return;
  }
  if (opt.cr_only) {
    // 只用 CR 作行终止符（**不发** '\n'）—— CR-only server。
    std::cout << "\r" << std::flush;
    return;
  }
  std::cout << "\n" << std::flush;
}

/// 一次 write 写出 n 条 JSON-RPC 响应（验「一次读到多条完整消息」）。
/// 必须是**一次** write ⇒ 客户端的那一次 read() 才可能拿到全部 n 条。
void write_batch(int count) {
  std::string blob;
  for (int k = 1; k <= count; ++k) {
    json reply;
    reply["jsonrpc"] = "2.0";
    reply["id"] = 900 + k;
    reply["result"] = {{"batch", k}};
    blob += reply.dump();
    blob += "\n";
  }
  std::cout << blob << std::flush;  // **一次** write
}

json initialize_result(const Options& opt) {
  json result;
  result["protocolVersion"] = opt.version;
  result["capabilities"] = {{"tools", json::object()}};
  result["serverInfo"] = {{"name", "fake-stdio-server"}, {"version", "1.0"}};
  return result;
}

json tools_page(const Options& opt, int page) {
  json result;
  result["tools"] = json::array();
  json tool;
  tool["name"] = "echo_tool";
  tool["description"] = "page " + std::to_string(page);
  tool["inputSchema"] = {{"type", "object"},
                         {"properties", {{"value", {{"type", "integer"}}}}}};
  result["tools"].push_back(tool);
  if (page < opt.pages) result["nextCursor"] = "page-" + std::to_string(page + 1);
  return result;
}

json call_result(const Options& opt) {
  json result;
  result["content"] = json::array();
  json text_block;
  text_block["type"] = "text";
  text_block["text"] = opt.echo ? "called" : "ok";
  result["content"].push_back(text_block);
  if (opt.image_block) {
    json image;
    image["type"] = "image";
    image["data"] = "AAAA";
    image["mimeType"] = "image/png";
    result["content"].push_back(image);
  }
  if (opt.is_error) {
    result["isError"] = true;
    result["content"][0]["text"] = "tool failed: bad argument";
  }
  if (opt.structured) result["structuredContent"] = {{"count", 3}, {"names", {"a", "b"}}};
  return result;
}

void handle(const std::string& line, const Options& opt) {
  json request;
  try {
    request = json::parse(line);
  } catch (...) {
    return;  // 不是 JSON 的行（宿主不该发）⇒ 忽略，不崩
  }
  const std::string method = request.value("method", "");
  const bool has_id = request.contains("id");
  json reply;
  reply["jsonrpc"] = "2.0";

  if (method == "notifications/initialized") {
    return;  // 通知**没有**响应（规范）
  }
  if (!has_id) return;
  reply["id"] = request["id"];

  if (method == "initialize") {
    reply["result"] = initialize_result(opt);
    write_message(reply, opt);
    if (opt.server_request) {
      json push;
      push["jsonrpc"] = "2.0";
      push["id"] = "srv-1";
      push["method"] = "roots/list";
      push["params"] = json::object();
      std::cout << push.dump() << "\n" << std::flush;
    }
    if (opt.exit_after_init) _exit(0);
    if (opt.fork_hold) {
      // 子进程继承 fd 1（管道写端）并睡 5s ⇒ 父进程的 read 永远等不到 EOF。
      // ⚠️ 子进程**必须继续持有 fd 0**（stdin 管道读端）：父进程此刻已退出 ⇒
      //   若没有别的进程持有读端，客户端写 `notifications/initialized` 会撞
      //   EPIPE ⇒ 握手随机失败（基线实测 5/40 单跑、2/8 并发，本会话观测）。
      //   持有它 ⇒ 客户端的写成功（本用例要验的是「靠收尸发现进程已死」，
      //   不是「写通道被拆」）。
      const pid_t child = ::fork();
      if (child == 0) {
        ::sleep(5);
        _exit(0);
      }
      _exit(0);
    }
    return;
  }
  if (method == "tools/list") {
    // 只拖慢 tools/list ⇒ 可以单独验「server 级 timeout 管的是单次调用，不影响握手」。
    if (opt.slow_list_ms > 0) sleep_ms(opt.slow_list_ms);
    std::string cursor;
    if (request.contains("params") && request["params"].is_object() &&
        request["params"].contains("cursor")) {
      cursor = request["params"]["cursor"].get<std::string>();
    }
    int page = 1;
    if (!cursor.empty() && cursor.rfind("page-", 0) == 0) {
      page = std::atoi(cursor.c_str() + 5);
    }
    reply["result"] = tools_page(opt, page);
    write_message(reply, opt);
    return;
  }
  if (method == "tools/call") {
    if (opt.echo && request.contains("params") && request["params"].contains("arguments")) {
      json result;
      result["content"] = json::array();
      json block;
      block["type"] = "text";
      // 把收到的 arguments **序列化回**给测试：断言「整数到 server 端还是整数」。
      block["text"] = request["params"]["arguments"].dump();
      result["content"].push_back(block);
      reply["result"] = result;
      write_message(reply, opt);
      return;
    }
    if (opt.proto_error) {
      reply["error"] = {{"code", -32602}, {"message", "invalid params"}};
      write_message(reply, opt);
      return;
    }
    reply["result"] = call_result(opt);
    write_message(reply, opt);
    return;
  }
  reply["error"] = {{"code", -32601}, {"message", "method not found: " + method}};
  write_message(reply, opt);
}

}  // namespace

int main(int argc, char** argv) {
  Options opt;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto next = [&](const char* fallback) -> std::string {
      return i + 1 < argc ? argv[++i] : fallback;
    };
    if (arg == "--version") opt.version = next("2025-11-25");
    else if (arg == "--silent") opt.silent = true;
    else if (arg == "--stderr") opt.stderr_lines = std::atoi(next("1").c_str());
    else if (arg == "--stderr-then-ok") opt.stderr_then_ok = true;
    else if (arg == "--pretty") opt.pretty = true;
    else if (arg == "--no-newline-eof") opt.no_newline_eof = true;
    else if (arg == "--slow") opt.slow_ms = std::atoi(next("0").c_str());
    else if (arg == "--slow-list") opt.slow_list_ms = std::atoi(next("0").c_str());
    else if (arg == "--huge") opt.huge = true;
    else if (arg == "--pages") opt.pages = std::atoi(next("1").c_str());
    else if (arg == "--exit-after-init") opt.exit_after_init = true;
    else if (arg == "--fork-hold") opt.fork_hold = true;
    else if (arg == "--log") opt.log_path = next("");
    else if (arg == "--garbage-stdout") opt.garbage_stdout = true;
    else if (arg == "--echo") opt.echo = true;
    else if (arg == "--iserror") opt.is_error = true;
    else if (arg == "--proto-error") opt.proto_error = true;
    else if (arg == "--image-block") opt.image_block = true;
    else if (arg == "--structured") opt.structured = true;
    else if (arg == "--server-request") opt.server_request = true;
    else if (arg == "--cr-only") opt.cr_only = true;
    else if (arg == "--crlf-split") opt.crlf_split = true;
    else if (arg == "--batch") opt.batch = std::atoi(next("0").c_str());
  }

  for (int i = 0; i < opt.stderr_lines; ++i) {
    std::cerr << "fake-server log line " << i << "\n" << std::flush;
  }
  if (opt.garbage_stdout) {
    // 故意污染 stdout（规范禁止）：客户端必须判错并置死，不得当消息吃掉。
    std::cout << "serving on stdio" << "\n" << std::flush;
  }

  std::string line;
  while (std::getline(std::cin, line)) {
    if (line.empty()) continue;
    append_log(opt.log_path, "RECV bytes=" + std::to_string(line.size()) + " " + line);
    if (opt.silent) continue;  // 读了但不回 ⇒ 客户端必须超时
    if (opt.batch > 0) {
      // 一次写出 n 条 ⇒ 客户端那一次 read() 可能拿到全部 n 条。
      write_batch(opt.batch);
      continue;
    }
    if (opt.stderr_then_ok) {
      std::cerr << "noise before answer\n" << std::flush;
    }
    if (opt.slow_ms > 0) sleep_ms(opt.slow_ms);
    if (opt.huge) {
      json blob;
      blob["result"] = {{"blob", std::string(9u * 1024u * 1024u, 'x')}};
      blob["jsonrpc"] = "2.0";
      blob["id"] = 999999;
      std::cout << blob.dump() << "\n" << std::flush;
      continue;
    }
    handle(line, opt);
  }
  return 0;
}
