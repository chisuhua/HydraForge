// examples/pdk_chat_demo/tests/test_json_credential_warning.cpp
// 功能描述：`--mode json` 协议输出面的凭证告警（Pi 对齐 Phase 4.3 / baseline #64，落点 (a)）
//
// 判据（三条）：
//   1. 协议行里出现 `sk-` 形态串 ⇒ 告警流出现一次，**且点名 `--mode json`**；
//   2. 协议面（`out`）**逐字节不受影响** —— stdout 是严格 JSONL，混进诊断会破坏消费方解析；
//   3. 负向对照：普通内容 ⇒ 告警流为空。
//
// ⚠️ 本用例不测「扫描器识别哪些形态」（那是 tests/test_credential_scan.cpp 的职责），
//    只测**接线**是否正确（告警不走 out、内容不被改）。
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07
#include "catch_amalgamated.hpp"
#include "json_event_handler.h"

#include <agenticdsl/contract/inmemory_bus.h>

#include <sstream>
#include <string>

using namespace pdk_chat_demo;

TEST_CASE("--mode json warns on credential shapes without touching the protocol stream",
          "[json_mode][credential]") {
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  std::ostringstream out;
  std::ostringstream warn;

  JsonEventHandler handler(bus, &out, &warn);
  handler.emit_session_header("sess-1", "deepseek", "deepseek-chat", "/tmp/work");
  handler.emit_input("my key is sk-0123456789abcdef0123456789abcd");

  SECTION("告警出现在独立的告警流，并点名 --mode json") {
    const std::string message = warn.str();
    INFO("warn: " << message);
    REQUIRE(message.find("--mode json") != std::string::npos);
    REQUIRE(message.find("未被修改") != std::string::npos);
    REQUIRE(message.find("0123456789abcdef") == std::string::npos);  // 不回显凭证
  }

  SECTION("协议面不受污染：每行仍是合法 JSON 且文本原样保留") {
    const std::string protocol = out.str();
    // 每一行都必须是 JSON 对象（诊断若混进 out，这里会解析失败）
    std::istringstream lines(protocol);
    std::string line;
    int count = 0;
    while (std::getline(lines, line)) {
      REQUIRE_FALSE(line.empty());
      REQUIRE_NOTHROW(nlohmann::json::parse(line));
      ++count;
    }
    REQUIRE(count == 2);  // session + input
    // 内容不被改写（脱敏会破坏回放 ⇒ 只提示）
    REQUIRE(protocol.find("sk-0123456789abcdef0123456789abcd") != std::string::npos);
  }

  SECTION("负向对照：普通输入不产生告警") {
    std::ostringstream out2;
    std::ostringstream warn2;
    JsonEventHandler quiet(bus, &out2, &warn2);
    quiet.emit_session_header("sess-2", "deepseek", "deepseek-chat", "/tmp/work");
    quiet.emit_input("an ordinary message");
    REQUIRE(warn2.str().empty());
  }
}

TEST_CASE("--mode json with warn stream disabled still scans but stays silent",
          "[json_mode][credential][negative]") {
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  std::ostringstream out;
  JsonEventHandler handler(bus, &out, /*warn=*/nullptr);
  handler.emit_session_header("sess-3", "deepseek", "deepseek-chat", "/tmp/work");
  REQUIRE_NOTHROW(handler.emit_input("sk-0123456789abcdef0123456789abcd"));
  // 静音 ≠ 崩溃；协议面照常
  REQUIRE(out.str().find("sk-0123456789abcdef0123456789abcd") != std::string::npos);
}
