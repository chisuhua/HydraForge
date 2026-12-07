// tests/test_credential_scan.cpp
// 功能描述：凭证形态扫描器单元测试（Pi 对齐 Phase 4.3 / baseline #64）
// 设计依据：.rddf/improvements/coding-agent-session-ux-trust.md §What Changes 5
//           —— 「会话导出/分享前扫描 sk-/token/私钥形态串并警告；**不自动脱敏**（避免破坏回放），只提示」
// 边界（本文件钉住，防止后来人把它读大）：
//   1. 扫描器是**纯函数**，不修改输入，也不企图识别所有凭据形态（Bearer / 口令 / 自研格式**不在**覆盖内）；
//   2. 命中只用于**告警**，落地内容逐字节不变 —— 该判据在 session_manager / json_event_handler 的
//      集成用例里各自断言（本文件只测扫描与去重逻辑）；
//   3. 告警文本 MUST NOT 回显凭证本身（否则告警日志变成新的泄漏面）。
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07

#include "catch_amalgamated.hpp"

#include <sstream>
#include <string>
#include <vector>

#include "common/utils/credential_scan.h"

namespace {

using agenticdsl::credential::Finding;
using agenticdsl::credential::Kind;
using agenticdsl::credential::WarningSink;
using agenticdsl::credential::scan;

bool has_kind(const std::vector<Finding>& findings, Kind kind) {
  for (const auto& f : findings) {
    if (f.kind == kind) return true;
  }
  return false;
}

}  // namespace

TEST_CASE("credential scan: detects the documented key shapes", "[credential][scan]") {
  SECTION("OpenAI / DeepSeek 风格 sk- 前缀") {
    const std::string text = "DEEPSEEK_API_KEY=sk-0123456789abcdef0123456789abcd";
    const auto findings = scan(text);
    REQUIRE(has_kind(findings, Kind::kOpenAiStyleKey));
    // offset/length 必须能精确切出原串（告警只报位置与种类，不回显内容）
    const auto& f = findings.front();
    REQUIRE(text.substr(f.offset, f.length) == "sk-0123456789abcdef0123456789abcd");
  }

  SECTION("Anthropic 风格 sk-ant- 也落在同一条规则内") {
    REQUIRE(has_kind(scan("key: sk-ant-api03-abcdefghijklmnop"), Kind::kOpenAiStyleKey));
  }

  SECTION("GitHub token ghp_ / github_pat_") {
    REQUIRE(has_kind(scan("token ghp_0123456789abcdefghij"), Kind::kGitHubToken));
    REQUIRE(has_kind(scan("token github_pat_11ABCDEFG0123456789"), Kind::kGitHubToken));
  }

  SECTION("AWS access key id AKIA + 16 位大写字母数字") {
    REQUIRE(has_kind(scan("aws = AKIAIOSFODNN7EXAMPLE"), Kind::kAwsAccessKeyId));
  }

  SECTION("Slack token xoxb-") {
    REQUIRE(has_kind(scan("slack xoxb-1234567890-abcdefghij"), Kind::kSlackToken));
  }

  SECTION("PEM 私钥块头") {
    REQUIRE(has_kind(scan("-----BEGIN RSA PRIVATE KEY-----\nMIIE..."),
                     Kind::kPrivateKeyBlock));
  }
}

TEST_CASE("credential scan: does not fire on ordinary text", "[credential][scan][negative]") {
  const std::vector<std::string> benign = {
      "这是普通的中文说明，没有任何密钥。",
      "task-0123456789abcdef0123456789abcdef",  // 前缀 sk- 的**词内**出现 ⇒ 不算 key
      "risk-0123456789abcdef0123456789abcdef",  // 同上
      "the sk- prefix alone is not a credential",
      "sk-short",                                // 长度不足
      "AKIA1234",                                // 长度不足
      "-----BEGIN CERTIFICATE-----",             // 公钥/证书不是凭据
      "Authorization: Bearer <redacted>",        // 显式占位符
      "{\"type\":\"message\",\"text\":\"hello world\"}",
  };
  for (const auto& text : benign) {
    INFO("benign text: " << text);
    REQUIRE(scan(text).empty());
  }
}

TEST_CASE("credential scan: multiple findings keep source order", "[credential][scan]") {
  const std::string text =
      "first AKIAIOSFODNN7EXAMPLE then gh p_placeholder then "
      "sk-0123456789abcdef0123456789abcd";
  const auto findings = scan("AKIAIOSFODNN7EXAMPLE and sk-0123456789abcdef0123456789abcd");
  REQUIRE(findings.size() == 2);
  REQUIRE(findings[0].kind == Kind::kAwsAccessKeyId);
  REQUIRE(findings[1].kind == Kind::kOpenAiStyleKey);
  REQUIRE(findings[0].offset < findings[1].offset);
  (void)text;
}

TEST_CASE("credential scan: scanner never modifies and never echoes the secret",
          "[credential][scan]") {
  const std::string text = "key=sk-0123456789abcdef0123456789abcd";
  const std::string copy = text;
  const auto findings = scan(text);
  REQUIRE(text == copy);  // 纯函数，不就地脱敏
  REQUIRE_FALSE(findings.empty());

  std::ostringstream out;
  WarningSink sink(out);
  sink.observe(findings, "session jsonl /tmp/x.jsonl");
  const std::string message = out.str();
  INFO("warning: " << message);
  REQUIRE(message.find("0123456789abcdef") == std::string::npos);  // 不得回显凭证
  REQUIRE(message.find("/tmp/x.jsonl") != std::string::npos);     // 必须点名位置
  REQUIRE(message.find("未被修改") != std::string::npos);          // 必须说清「只提示不改内容」
}

TEST_CASE("credential scan: WarningSink dedupes per kind", "[credential][scan][dedupe]") {
  std::ostringstream out;
  WarningSink sink(out);
  const auto findings = scan("sk-0123456789abcdef0123456789abcd");
  REQUIRE(sink.observe(findings, "a.jsonl") == 1);   // 首次报告
  REQUIRE(sink.observe(findings, "a.jsonl") == 0);   // 同一文件同类不刷屏
  REQUIRE(out.str().find("a.jsonl") != std::string::npos);
  // 但换一个**文件**（= 导出成新会话，分享面）应重新报告
  REQUIRE(sink.observe(findings, "b.jsonl") == 1);

  // 不同种类仍各报一次
  REQUIRE(sink.observe(scan("AKIAIOSFODNN7EXAMPLE"), "c.jsonl") == 1);
}
