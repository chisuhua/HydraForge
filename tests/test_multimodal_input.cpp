// tests/test_multimodal_input.cpp
// 功能描述：Phase 4.2 / Pi #13 —— 多模态输入（内容块）的请求构造与字节上限守卫。
//
// 设计依据：openspec/changes/2026-12-04-phase4-model-metadata-routing/
//          design.md D6 + spec「多模态输入 MUST 能构造图片内容块」
//
// 锁定 4 件事（缺一即红）：
//  1. 含图片的消息 ⇒ 请求体 `content` 是**数组**，图片以 OpenAI `image_url` 形态下发；
//  2. `data:` URL 的**解码后字节**超 4.5 MiB ⇒ **可读拒绝**（含上限值 + 建议），且**不发请求**；
//  3. 远程 `http(s)` URL ⇒ **不因本地字节校验**失败（本地无可计字节）；
//  4. 无内容块 ⇒ 请求体**逐字节不变**（与手写的既有形态逐字节相同）。
//
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-05

#include "catch_amalgamated.hpp"

#include "common/llm/cloud_adapter.h"
#include "common/llm/http_adapter.h"
#include "common/llm/llm_config.h"
#include "common/llm/llm_types.h"
#include "common/llm/multimodal.h"
#include "test_helpers/http_mock_server.h"

#include <atomic>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

using namespace agenticdsl;
using agenticdsl::test::HttpMockServer;

namespace {

LLMConfig config_for(const HttpMockServer& mock) {
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_url = "http://127.0.0.1:" + std::to_string(mock.port());
  cfg.api_endpoint = "/v1/chat/completions";
  cfg.model = "test-model";
  cfg.api_key = "test-key";  // is_available() 要求非空
  cfg.timeout_seconds = 5;
  cfg.max_retries = 0;
  return cfg;
}

/// 最小可用的 OpenAI 响应体。
const char* kOkResponse =
    R"({"id":"x","choices":[{"index":0,"message":{"role":"assistant","content":"ok"},)"
    R"("finish_reason":"stop"}],"usage":{"prompt_tokens":1,"completion_tokens":1}})";

/// 注册一个捕获请求体、返回固定响应的端点。
void serve_capture(HttpMockServer& mock, std::string* sink, std::atomic<int>* calls) {
  mock.server().Post("/v1/chat/completions",
                     [sink, calls](const httplib::Request& req, httplib::Response& res) {
                       if (calls) calls->fetch_add(1);
                       if (sink) *sink = req.body;
                       res.status = 200;
                       res.set_content(kOkResponse, "application/json");
                     });
}

GenerationRequest request_with(const std::vector<ContentBlock>& blocks) {
  GenerationRequest req;
  ChatMessage user;
  user.role = "user";
  user.content = "describe this image";
  user.content_blocks = blocks;
  req.messages.push_back(user);
  return req;
}

/// 生成一个 base64 载荷长度为 `chars` 的 data URL（内容无所谓，只算字节）。
std::string data_url_of_length(std::size_t chars) {
  static const char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string payload(chars, 'A');
  for (std::size_t i = 0; i < chars; ++i) payload[i] = kAlphabet[i % 64];
  return "data:image/png;base64," + payload;
}

}  // namespace

TEST_CASE("multimodal: an image block is sent as an OpenAI content array",
          "[multimodal][pi-13]") {
  HttpMockServer mock;
  std::string body;
  std::atomic<int> calls{0};
  serve_capture(mock, &body, &calls);

  CloudLLMAdapter adapter(config_for(mock));
  std::vector<ContentBlock> blocks;
  ContentBlock text;
  text.type = ContentBlock::Type::kText;
  text.text = "what is in this picture?";
  blocks.push_back(text);
  ContentBlock image;
  image.type = ContentBlock::Type::kImage;
  image.image_url = data_url_of_length(64);  // 极小载荷
  blocks.push_back(image);

  const auto result = adapter.generate(request_with(blocks), {});
  REQUIRE(result.has_value());
  REQUIRE(calls.load() == 1);

  const auto j = nlohmann::json::parse(body, nullptr, /*allow_exceptions=*/false);
  REQUIRE(j.is_object());
  REQUIRE(j["messages"].is_array());
  const auto& content = j["messages"][0]["content"];
  REQUIRE(content.is_array());
  REQUIRE(content.size() == 2);
  REQUIRE(content[0]["type"] == "text");
  REQUIRE(content[0]["text"] == "what is in this picture?");
  REQUIRE(content[1]["type"] == "image_url");
  REQUIRE(content[1]["image_url"]["url"] == image.image_url);
}

TEST_CASE("multimodal: an oversized data URL is rejected before the request is sent",
          "[multimodal][pi-13]") {
  HttpMockServer mock;
  std::atomic<int> calls{0};
  serve_capture(mock, nullptr, &calls);

  CloudLLMAdapter adapter(config_for(mock));
  std::vector<ContentBlock> blocks;
  ContentBlock image;
  image.type = ContentBlock::Type::kImage;
  // 解码后 > 4.5 MiB ⇒ base64 长度取上限 * 4 / 3 再加 4096。
  image.image_url = data_url_of_length(kMaxImageBytes * 4 / 3 + 4096);
  blocks.push_back(image);

  const auto result = adapter.generate(request_with(blocks), {});
  REQUIRE_FALSE(result.has_value());
  REQUIRE(result.error().code == LLMError::Code::InvalidRequest);
  INFO(result.error().message);
  REQUIRE(result.error().message.find("image too large") != std::string::npos);
  // 拒绝原因必须给出**上限值**与处理建议。
  REQUIRE(result.error().message.find(std::to_string(kMaxImageBytes)) != std::string::npos);
  REQUIRE(result.error().message.find("resize") != std::string::npos);
  // 失败发生在发请求之前 ⇒ 服务端零请求（不把必然被拒的载荷发出去）。
  REQUIRE(calls.load() == 0);
}

TEST_CASE("multimodal: a remote image URL is exempt from the local byte check",
          "[multimodal][pi-13]") {
  HttpMockServer mock;
  std::string body;
  std::atomic<int> calls{0};
  serve_capture(mock, &body, &calls);

  CloudLLMAdapter adapter(config_for(mock));
  std::vector<ContentBlock> blocks;
  ContentBlock image;
  image.type = ContentBlock::Type::kImage;
  image.image_url = "https://example.com/very-large-image.png";
  blocks.push_back(image);

  const auto result = adapter.generate(request_with(blocks), {});
  REQUIRE(result.has_value());
  REQUIRE(calls.load() == 1);
  const auto j = nlohmann::json::parse(body, nullptr, false);
  REQUIRE(j["messages"][0]["content"].is_array());
  REQUIRE(j["messages"][0]["content"][0]["image_url"]["url"] ==
          "https://example.com/very-large-image.png");
}

TEST_CASE("multimodal: without content blocks the request body is byte-identical",
          "[multimodal][pi-13][hc-5]") {
  HttpMockServer mock;
  std::string body;
  std::atomic<int> calls{0};
  serve_capture(mock, &body, &calls);

  CloudLLMAdapter adapter(config_for(mock));
  GenerationRequest req;
  ChatMessage user;
  user.role = "user";
  user.content = "hi";
  req.messages.push_back(user);  // 无 content_blocks
  // ⚠️ `LLMConfig::model` 的默认值是 `"gpt-4o-mini"`（既有坑）⇒ 显式指定。
  req.params.model = "test-model";

  const auto result = adapter.generate(req, {});
  REQUIRE(result.has_value());
  REQUIRE(calls.load() == 1);

  // 既有形态（手写基准）：`content` 是**字符串**，键集合与今天完全一致。
  nlohmann::json expected;
  expected["model"] = "test-model";
  expected["messages"] = nlohmann::json::array({{{"role", "user"}, {"content", "hi"}}});
  expected["temperature"] = 0.7f;
  expected["max_tokens"] = 2048;
  expected["top_p"] = 0.95f;
  expected["stream"] = false;

  REQUIRE(body == expected.dump());
  REQUIRE(nlohmann::json::parse(body)["messages"][0]["content"].is_string());
}

TEST_CASE("multimodal: a local adapter rejects image blocks instead of dropping them",
          "[multimodal][pi-13]") {
  // 本地 / OpenAI 兼容 HTTP 端点没有多模态形态 ⇒ 必须**可读拒绝**（静默丢图会让用户
  // 以为图片已经发给模型）。用不可达地址即可：拒绝发生在发请求**之前**。
  LLMConfig cfg;
  cfg.provider = "local";
  cfg.api_url = "http://127.0.0.1:1";
  cfg.api_key = "test-key";
  HttpLLMAdapter adapter(cfg);

  std::vector<ContentBlock> blocks;
  ContentBlock image;
  image.type = ContentBlock::Type::kImage;
  image.image_url = data_url_of_length(64);
  blocks.push_back(image);

  const auto result = adapter.generate(request_with(blocks), {});
  REQUIRE_FALSE(result.has_value());
  REQUIRE(result.error().code == LLMError::Code::InvalidRequest);
  INFO(result.error().message);
  REQUIRE(result.error().message.find("does not support image content blocks") !=
          std::string::npos);
}
