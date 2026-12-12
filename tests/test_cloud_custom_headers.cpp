// tests/test_cloud_custom_headers.cpp
/**
 * @file test_cloud_custom_headers.cpp
 * @brief LLMConfig::custom_headers / custom_headers_env 的端到端守卫
 * @date 2026-12-13
 *
 * 背景（P3 真第三方 provider 端到端的前置）：
 * opencode 网关要求 `x-opencode-session`（缺失 ⇒ HTTP 400 MissingSessionID）与
 * 非默认 `User-Agent`（Cloudflare 1010），而 CloudLLMAdapter 原先**没有任何**通道
 * 传这两个头 ⇒ 只能用本地 SSE 验证，无法打真实第三方网关。
 * ⇒ 新增 additive 的 `LLMConfig::custom_headers`（+ `custom_headers_env`），
 *   在 `CloudLLMAdapter::build_headers()` 合并。
 *
 * 覆盖用例：
 * - 不设 custom_headers ⇒ 请求头与改动前**逐字节相同**（零行为变更）
 * - custom_headers 里的头真实到达服务端（黑盒：mock server 回读 req.header）
 * - 同名头**覆盖**内建头（Authorization / Accept）
 * - **Content-Type 被显式排除**（双 Content-Type ⇒ HTTP 415，见 2026-11-28 实测）
 * - custom_headers_env：每行 `Key: Value` 解析；空行/注释行跳过；同名覆盖
 * - env 通道与 vector 通道叠加：env 在后 ⇒ 同名覆盖
 *
 * 断言策略：**黑盒**（从服务端回读实际收到的头），不依赖 build_headers 的内部结构。
 */

#include "catch_amalgamated.hpp"

#include "common/llm/cloud_adapter.h"
#include "common/llm/llm_config.h"
#include "test_helpers/http_mock_server.h"

#include <cstdlib>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace agenticdsl;
using agenticdsl::test::HttpMockServer;

namespace {

/// @brief 起一个回显请求头的 mock server；handler 把收到的关键头写进 out。
struct HeaderEcho {
  HttpMockServer server;
  std::string authorization;
  std::string accept;
  std::string session_id;
  std::string user_agent;
  std::string content_type;
  int content_type_count = 0;

  HeaderEcho() {
    server.server().Post("/v1/chat/completions",
                         [this](const httplib::Request& req, httplib::Response& res) {
                           if (req.has_header("Authorization")) {
                             authorization = req.get_header_value("Authorization");
                           }
                           if (req.has_header("Accept")) {
                             accept = req.get_header_value("Accept");
                           }
                           if (req.has_header("x-opencode-session")) {
                             session_id = req.get_header_value("x-opencode-session");
                           }
                           if (req.has_header("User-Agent")) {
                             user_agent = req.get_header_value("User-Agent");
                           }
                           // httplib::Headers::get() 返回所有同名值 ⇒ 计数可测「双 Content-Type」
                           content_type_count = 0;
                           for (const auto& h : req.headers) {
                             if (h.first == "Content-Type") content_type_count++;
                           }
                           if (req.has_header("Content-Type")) {
                             content_type = req.get_header_value("Content-Type");
                           }
                           res.set_content(
                               R"({"choices":[{"message":{"role":"assistant","content":"pong"}}]})",
                               "application/json");
                         });
  }

  std::string base_url() const {
    return "http://127.0.0.1:" + std::to_string(server.port());
  }
};

/// @brief 构造一个指向 mock server 的 CloudLLMAdapter。
CloudLLMAdapter make_adapter(const HeaderEcho& echo, const std::string& endpoint) {
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_key = "test-key";
  cfg.model = "test-model";
  cfg.api_url = echo.base_url();
  cfg.api_endpoint = endpoint;
  cfg.timeout_seconds = 10;
  cfg.max_retries = 0;
  return CloudLLMAdapter(cfg);
}

GenerationRequest make_request() {
  GenerationRequest req;
  req.prompt = "ping";
  req.params.model = "test-model";
  return req;
}

}  // namespace

// ================================
// 零行为变更（默认路径）
// ================================

TEST_CASE("custom_headers unset ⇒ request headers unchanged from baseline",
          "[cloud_llm][custom_headers]") {
  HeaderEcho echo;
  auto adapter = make_adapter(echo, "/v1/chat/completions");
  auto result = adapter.generate(make_request(), {});
  REQUIRE(result.has_value());

  // 内建头照旧发出
  REQUIRE(echo.authorization == "Bearer test-key");
  REQUIRE(echo.accept == "application/json");
  // ⚠️ 未设置 custom_headers ⇒ **不出现**任何自定义头
  REQUIRE(echo.session_id.empty());
  // Content-Type 恰好一条（httplib 的 content_type 参数写的那条）
  REQUIRE(echo.content_type_count == 1);
}

// ================================
// custom_headers 通道
// ================================

TEST_CASE("custom_headers are sent to server (x-opencode-session + User-Agent)",
          "[cloud_llm][custom_headers]") {
  HeaderEcho echo;
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_key = "test-key";
  cfg.model = "test-model";
  cfg.api_url = echo.base_url();
  cfg.api_endpoint = "/v1/chat/completions";
  cfg.timeout_seconds = 10;
  cfg.max_retries = 0;
  cfg.custom_headers = {
      {"x-opencode-session", "sess-abc-123"},
      {"User-Agent", "opencode/1.0"},
  };
  CloudLLMAdapter adapter(cfg);

  auto result = adapter.generate(make_request(), {});
  REQUIRE(result.has_value());

  // 自定义头真实到达服务端（黑盒验证）
  REQUIRE(echo.session_id == "sess-abc-123");
  REQUIRE(echo.user_agent == "opencode/1.0");
  // 内建头不受影响
  REQUIRE(echo.authorization == "Bearer test-key");
}

TEST_CASE("custom_headers same name overrides built-in header",
          "[cloud_llm][custom_headers]") {
  HeaderEcho echo;
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_key = "test-key";
  cfg.model = "test-model";
  cfg.api_url = echo.base_url();
  cfg.api_endpoint = "/v1/chat/completions";
  cfg.timeout_seconds = 10;
  cfg.max_retries = 0;
  // 覆盖内建 Authorization（大小写不敏感匹配）
  cfg.custom_headers = {{"authorization", "Bearer override-key"}};
  CloudLLMAdapter adapter(cfg);

  auto result = adapter.generate(make_request(), {});
  REQUIRE(result.has_value());
  REQUIRE(echo.authorization == "Bearer override-key");
}

TEST_CASE("custom_headers cannot inject Content-Type (would cause HTTP 415)",
          "[cloud_llm][custom_headers]") {
  HeaderEcho echo;
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_key = "test-key";
  cfg.model = "test-model";
  cfg.api_url = echo.base_url();
  cfg.api_endpoint = "/v1/chat/completions";
  cfg.timeout_seconds = 10;
  cfg.max_retries = 0;
  // 试图注入 Content-Type ⇒ 必须被排除（双 Content-Type ⇒ 服务端 415）
  cfg.custom_headers = {{"Content-Type", "text/plain"}};
  CloudLLMAdapter adapter(cfg);

  auto result = adapter.generate(make_request(), {});
  REQUIRE(result.has_value());
  REQUIRE(echo.content_type_count == 1);
  REQUIRE(echo.content_type == "application/json");
}

// ================================
// custom_headers_env 通道
// ================================

TEST_CASE("custom_headers_env parses Key: Value lines and skips blanks/comments",
          "[cloud_llm][custom_headers]") {
  HeaderEcho echo;
  const char* env_name = "HYDRAFORGE_TEST_CUSTOM_HEADERS";
  ::setenv(env_name,
           "# a comment line\n"
           "\n"
           "x-opencode-session: sess-from-env\n"
           "User-Agent: opencode/9.9\n",
           1);

  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_key = "test-key";
  cfg.model = "test-model";
  cfg.api_url = echo.base_url();
  cfg.api_endpoint = "/v1/chat/completions";
  cfg.timeout_seconds = 10;
  cfg.max_retries = 0;
  cfg.custom_headers_env = env_name;
  CloudLLMAdapter adapter(cfg);

  auto result = adapter.generate(make_request(), {});
  ::unsetenv(env_name);
  REQUIRE(result.has_value());
  REQUIRE(echo.session_id == "sess-from-env");
  REQUIRE(echo.user_agent == "opencode/9.9");
}

TEST_CASE("custom_headers_env absent env ⇒ no extra headers (zero behavior change)",
          "[cloud_llm][custom_headers]") {
  HeaderEcho echo;
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_key = "test-key";
  cfg.model = "test-model";
  cfg.api_url = echo.base_url();
  cfg.api_endpoint = "/v1/chat/completions";
  cfg.timeout_seconds = 10;
  cfg.max_retries = 0;
  cfg.custom_headers_env = "HYDRAFORGE_TEST_ABSENT_ENV_VAR";
  CloudLLMAdapter adapter(cfg);

  auto result = adapter.generate(make_request(), {});
  REQUIRE(result.has_value());
  REQUIRE(echo.session_id.empty());
  REQUIRE(echo.authorization == "Bearer test-key");
}

TEST_CASE("custom_headers_env overrides same name from custom_headers",
          "[cloud_llm][custom_headers]") {
  HeaderEcho echo;
  const char* env_name = "HYDRAFORGE_TEST_CUSTOM_HEADERS_OVERRIDE";
  ::setenv(env_name, "x-opencode-session: sess-env-wins\n", 1);

  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_key = "test-key";
  cfg.model = "test-model";
  cfg.api_url = echo.base_url();
  cfg.api_endpoint = "/v1/chat/completions";
  cfg.timeout_seconds = 10;
  cfg.max_retries = 0;
  cfg.custom_headers = {{"x-opencode-session", "sess-vector-loses"}};
  cfg.custom_headers_env = env_name;
  CloudLLMAdapter adapter(cfg);

  auto result = adapter.generate(make_request(), {});
  ::unsetenv(env_name);
  REQUIRE(result.has_value());
  // env 通道在后 ⇒ 同名覆盖 vector
  REQUIRE(echo.session_id == "sess-env-wins");
}

// ================================
// api_url / api_endpoint 分工（2026-12-13 405 排障产出）
// ================================
//
// 背景：`httplib::Client(scheme_host_port)` 只保留 scheme/host/port，
// **静默丢弃 URL 的 path**（httplib.h:17078-17115）。实测踩坑：api_url 写成
// `.../inference/go/openai/v1` + endpoint `/chat/completions` ⇒ 实际请求
// `https://host/chat/completions` ⇒ HTTP 405，且无任何提示。
// ⇒ 契约：api_url 只放 scheme+host，全部 path 写进 api_endpoint。

TEST_CASE("LLMConfig default api_url carries no path (path would be silently dropped)",
          "[cloud_llm][url]") {
  const LLMConfig def;
  // 默认必须是 scheme+host —— 带 path 的话会被 httplib 静默丢弃。
  // 历史：曾为 "https://api.openai.com/v1"，靠 api_endpoint 也带 /v1 才碰巧正确。
  REQUIRE(def.api_url == "https://api.openai.com");
  REQUIRE(def.api_url.find('/', def.api_url.find("://") + 3) == std::string::npos);
  REQUIRE(def.api_endpoint == "/v1/chat/completions");
}

TEST_CASE("api_url path is IGNORED ⇒ api_endpoint alone decides the request path",
          "[cloud_llm][url]") {
  HeaderEcho echo;  // 只注册 /v1/chat/completions

  // 正常形态：api_url 不带 path ⇒ 请求打到 api_endpoint
  {
    auto adapter = make_adapter(echo, "/v1/chat/completions");
    auto result = adapter.generate(make_request(), {});
    INFO("正常形态（api_url 无 path）应立即成功");
    REQUIRE(result.has_value());
  }

  // 带 path 的 api_url：那截 path 必须被**丢弃**，请求仍只打 api_endpoint。
  // 若本断言变红 ⇒ httplib 行为变了（开始保留 path）⇒ 必须同步更新
  // cloud_adapter.cpp 里 warn_if_api_url_has_path 的诊断逻辑。
  {
    LLMConfig cfg;
    cfg.provider = "openai";
    cfg.api_key = "test-key";
    cfg.model = "test-model";
    cfg.api_url = echo.base_url() + "/inference/go/openai/v1";  // 带 path
    cfg.api_endpoint = "/v1/chat/completions";
    cfg.timeout_seconds = 10;
    cfg.max_retries = 0;
    CloudLLMAdapter adapter(cfg);

    auto result = adapter.generate(make_request(), {});
    INFO("api_url 的 path 应被 httplib 丢弃，请求只打 api_endpoint；"
         "若失败说明 httplib 开始保留 path，需更新 api_url 诊断逻辑");
    REQUIRE(result.has_value());
  }
}
