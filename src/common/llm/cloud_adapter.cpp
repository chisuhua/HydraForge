// cloud_adapter.cpp
// 功能描述：云端 LLM 适配器实现（OpenAI 兼容协议）
//          同步 generate() + 流式 generate_stream() + 错误映射 + 重试
// 设计依据：track-01-cloud-llm.md M1.5
// 作者：AgenticDSL Track 0.1
// 最后修改日期：2026-06-07

#include "cloud_adapter.h"
#include "sse_stream.h"

#include "agenticdsl/contract/model_catalog.h"  // Phase 2.0 / Pi #51：窗口按目录查真实值

// HTTPS 支持由**全局编译定义** CPPHTTPLIB_OPENSSL_SUPPORT 提供（见根 CMakeLists）。
// ⚠️ 不要在本 TU 里 #define：httplib 是 header-only，宏只在一个 TU 生效会造成
//    inline 符号的 ODR 违例（实测 ClientImpl 析构 SIGSEGV，2026-11-28）。
#include <httplib.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <random>
#include <stop_token>
#include <thread>
#include <utility>

namespace agenticdsl {

// 指数退避 + ±25% 抖动 — 计算下一次重试延迟（毫秒）
static int compute_backoff(int attempt, int base_ms, int max_ms, std::mt19937& rng) {
  int delay_ms = std::min(max_ms, base_ms << attempt);
  int jitter = static_cast<int>(delay_ms * 0.25);
  std::uniform_int_distribution<int> dist(-jitter, jitter);
  delay_ms += dist(rng);
  return std::max(0, delay_ms);
}

// =====================================================================
// 内部辅助：CloudGenerationStream
// =====================================================================
//
// 流式输出：构造时启动异步 HTTP 请求（httplib::Client::Post 同步实现下，
// 在 next() 中采用 lazy pull：每次 next() 启动一次 stream chunk 读取）。
//
// 简化实现说明：httplib 的 Chunked HTTP 读取在同步 API 下需配合
// httplib::Client::Post 后手动解析响应体（其流式支持较弱）。本实现采用：
//  1. 同步等待完整响应（与 HttpLLMAdapter 一致）
//  2. 解析响应体为 SSE chunk 序列
//  3. next() 按需返回下一个 token
//
// 注意：未来可升级为 httplib::Client::Post 配合 stream chunk callback
//（httplib::Client::Post(headers, body, content_type, content_provider)），
// 实现真正的流式增量传输。
// =====================================================================
class CloudLLMAdapter::CloudGenerationStream : public IGenerationStream {
public:
  CloudGenerationStream(std::string response_body, bool parse_sse)
      : response_body_(std::move(response_body)), parse_sse_(parse_sse),
        active_(true) {
    if (parse_sse_) {
      decoder_ = std::make_unique<SSEDecoder>();
      decoder_->feed(response_body_);
    }
  }

  std::optional<std::string> next(std::stop_token token) override {
    if (!active_) {
      return std::nullopt;
    }
    if (token.stop_requested()) {
      active_ = false;
      return std::nullopt;
    }

    if (parse_sse_) {
      // SSE 模式：解析 data 字段
      while (auto ev = decoder_->next()) {
        // 跳过 [DONE] 哨兵
        if (ev->data == "[DONE]") {
          active_ = false;
          return std::nullopt;
        }
        // 尝试解析 OpenAI choices[0].delta.content
        try {
          auto j = nlohmann::json::parse(ev->data);
          if (j.contains("choices") && j["choices"].is_array() &&
              !j["choices"].empty()) {
            const auto& choice = j["choices"][0];
            if (choice.contains("delta") && choice["delta"].is_object() &&
                choice["delta"].contains("content")) {
              const auto& content = choice["delta"]["content"];
              if (content.is_string()) {
                return content.get<std::string>();
              }
            }
          }
        } catch (...) {
          // JSON 解析失败：返回原始 data 字符串
          return ev->data;
        }
      }
      // 无更多事件
      active_ = false;
      return std::nullopt;
    } else {
      // 非 SSE：一次性返回整个 body
      active_ = false;
      return response_body_;
    }
  }

  bool is_active() const override { return active_; }

private:
  std::string response_body_;
  bool parse_sse_;
  bool active_;
  std::unique_ptr<SSEDecoder> decoder_;
};

// =====================================================================
// CloudLLMAdapter 构造与配置
// =====================================================================

CloudLLMAdapter::CloudLLMAdapter(LLMConfig config)
    : config_(std::move(config)),
      resolved_api_key_(config_.resolve_api_key()) {}

CloudLLMAdapter::~CloudLLMAdapter() = default;

void CloudLLMAdapter::update_config(const LLMConfig& new_config) {
  config_ = new_config;
  resolved_api_key_ = config_.resolve_api_key();
}

bool CloudLLMAdapter::is_available() const {
  // API key 解析成功且 provider 已配置即视为可用
  return !resolved_api_key_.empty() && !config_.provider.empty();
}

// =====================================================================
// 请求构造
// =====================================================================

std::vector<std::pair<std::string, std::string>>
CloudLLMAdapter::build_headers(bool stream) const {
  std::vector<std::pair<std::string, std::string>> headers;
  // ⚠️ NOT redundant: 不要在这里再写 Content-Type。
  // httplib::Client::Post(headers, body, content_type) 会用 content_type 参数
  // 写一条 Content-Type 头（Request::set_content_provider）；若 headers 里再带一条，
  // 请求会发出**两条** Content-Type → DeepSeek 返回 HTTP 415
  // "Expected request with `Content-Type: application/json`"（2026-11-28 实测复现：
  // 单条 → 402 Insufficient Balance（能解析 body）；两条 → 415）。
  if (!resolved_api_key_.empty()) {
    headers.emplace_back("Authorization", "Bearer " + resolved_api_key_);
  }
  if (stream) {
    headers.emplace_back("Accept", "text/event-stream");
  } else {
    headers.emplace_back("Accept", "application/json");
  }
  if (config_.organization.has_value() && !config_.organization->empty()) {
    headers.emplace_back("OpenAI-Organization", *config_.organization);
  }
  return headers;
}

std::string CloudLLMAdapter::build_request_body(const GenerationRequest& req,
                                                 bool stream) const {
  // OpenAI /v1/chat/completions 请求体格式（兼容 DeepSeek/Qwen/月之暗面）
  nlohmann::json j;
  j["model"] = req.params.model.empty() ? config_.model : req.params.model;
  // ADR-0091 §二.1：messages 数组是原生工具协议的**必需承载**。
  // 有 messages（原生路径）时逐条下发；否则回落到旧的单条 user 消息。
  if (!req.messages.empty()) {
    nlohmann::json msgs = nlohmann::json::array();
    for (const auto& m : req.messages) {
      nlohmann::json msg = {{"role", m.role}, {"content", m.content}};
      if (!m.tool_call_id.empty()) msg["tool_call_id"] = m.tool_call_id;
      if (!m.tool_name.empty()) msg["name"] = m.tool_name;
      // assistant 消息必须带 tool_calls：否则后续 role:"tool" 消息无所依附
      // （2026-11-30 真实 LLM 验收：缺这一段会让模型看不到自己请求过哪些调用 ⇒ 反复重做）
      if (m.role == "assistant" && !m.tool_calls.empty()) {
        nlohmann::json tcs = nlohmann::json::array();
        for (const auto& tc : m.tool_calls) {
          tcs.push_back(nlohmann::json{
              {"id", tc.id},
              {"type", "function"},
              {"function", nlohmann::json{{"name", tc.name}, {"arguments", tc.arguments}}}});
        }
        msg["tool_calls"] = std::move(tcs);
        if (m.content.empty()) msg["content"] = nullptr;  // OpenAI 兼容：tool_calls 消息 content 可为 null
      }
      msgs.push_back(std::move(msg));
    }
    j["messages"] = std::move(msgs);
  } else {
    nlohmann::json user_msg = {{"role", "user"}, {"content", req.prompt}};
    j["messages"] = nlohmann::json::array({user_msg});
  }
  // 工具声明集（OpenAI / DeepSeek 兼容格式）；空则不下发。
  if (!req.tools.empty()) {
    nlohmann::json tools = nlohmann::json::array();
    for (const auto& t : req.tools) {
      nlohmann::json fn = {{"name", t.name}, {"description", t.description}};
      if (t.input_schema.is_object() && !t.input_schema.empty()) {
        fn["parameters"] = t.input_schema;
      } else {
        fn["parameters"] = nlohmann::json{{"type", "object"}, {"properties", nlohmann::json::object()}};
      }
      tools.push_back(nlohmann::json{{"type", "function"}, {"function", std::move(fn)}});
    }
    j["tools"] = std::move(tools);
  }
  j["temperature"] = req.params.temperature;
  j["max_tokens"] = req.params.max_tokens;
  j["stream"] = stream;
  if (config_.top_p > 0.0f && config_.top_p < 1.0f) {
    j["top_p"] = config_.top_p;
  }
  if (!config_.stop_tokens.empty()) {
    j["stop"] = config_.stop_tokens;
  }
  return j.dump();
}

// =====================================================================
// 错误映射
// =====================================================================

LLMError CloudLLMAdapter::map_http_error(int status_code,
                                          const std::string& body,
                                          const std::string& retry_after_header) const {
  // 默认消息体
  auto default_msg = "HTTP " + std::to_string(status_code);
  std::string msg = default_msg;

  // 尝试从 body 提取 message 字段
  try {
    if (!body.empty()) {
      auto j = nlohmann::json::parse(body);
      if (j.contains("error") && j["error"].is_object() &&
          j["error"].contains("message")) {
        msg = j["error"]["message"].get<std::string>();
      } else if (j.contains("message")) {
        msg = j["message"].get<std::string>();
      }
    }
  } catch (...) {
    // body 不是 JSON：保留默认消息
  }

  // 解析 Retry-After
  std::optional<std::chrono::seconds> retry_after;
  if (!retry_after_header.empty()) {
    try {
      int seconds = std::stoi(retry_after_header);
      if (seconds >= 0) {
        retry_after = std::chrono::seconds(seconds);
      }
    } catch (...) {
      // 可能为 HTTP-date 格式（RFC 7231），暂不解析
    }
  }

  if (status_code == 401 || status_code == 403) {
    return LLMError{LLMError::Code::AuthenticationError, msg};
  }
  if (status_code == 429) {
    return LLMError{LLMError::Code::RateLimited, msg,
                    retry_after.value_or(std::chrono::seconds(1))};
  }
  if (status_code >= 500 && status_code < 600) {
    return LLMError{LLMError::Code::ServerError, msg};
  }
  if (status_code >= 400 && status_code < 500) {
    return LLMError{LLMError::Code::InvalidRequest, msg};
  }
  return LLMError{LLMError::Code::Unknown, msg};
}

// =====================================================================
// HTTP POST（含重试逻辑）
// =====================================================================

CloudLLMAdapter::HttpResponse CloudLLMAdapter::do_post(
    const std::string& endpoint, const std::string& json_body,
    bool stream, std::stop_token token) {

  HttpResponse result;
  httplib::Client cli(config_.api_url);
  cli.set_connection_timeout(config_.timeout_seconds);
  cli.set_read_timeout(config_.timeout_seconds);
  cli.set_write_timeout(config_.timeout_seconds);

  auto headers_vec = build_headers(stream);
  httplib::Headers headers(headers_vec.begin(), headers_vec.end());

  // 重试：指数退避（500ms → 8s），±25% 抖动
  const int max_retries = std::max(0, config_.max_retries);
  const int base_delay_ms = 500;
  const int max_delay_ms = 8000;
  std::mt19937 rng(std::random_device{}());

  for (int attempt = 0; attempt <= max_retries; ++attempt) {
    if (token.stop_requested()) {
      result.network_error = true;
      result.error_message = "Cancelled";
      return result;
    }

    auto response = cli.Post(endpoint, headers, json_body, "application/json");

    if (!response) {
      // 网络错误
      result.network_error = true;
      result.error_message = "Connection failed";
      result.status_code = 0;
      result.body.clear();

      // 重试
      if (attempt < max_retries) {
        int delay_ms = compute_backoff(attempt, base_delay_ms, max_delay_ms, rng);
        std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
        continue;
      }
      return result;
    }

    result.status_code = response->status;
    result.body = response->body;
    result.network_error = false;

    // 2xx 成功
    if (response->status >= 200 && response->status < 300) {
      return result;
    }

    // 5xx / 网络错误 → 重试
    if (response->status >= 500 && attempt < max_retries) {
      int delay_ms = compute_backoff(attempt, base_delay_ms, max_delay_ms, rng);
      std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
      continue;
    }

    // 4xx 等非重试错误 → 直接返回
    return result;
  }

  return result;
}

// =====================================================================
// ILLMProvider 接口实现
// =====================================================================

std::expected<GenerationResult, LLMError>
CloudLLMAdapter::generate(const GenerationRequest& req, std::stop_token token) {
  if (!is_available()) {
    return std::unexpected(std::move(
        LLMError{LLMError::Code::InvalidRequest, "API key not configured"}));
  }

  std::string body = build_request_body(req, /*stream=*/false);
  auto http_resp = do_post(config_.api_endpoint, body, false, token);

  if (http_resp.network_error) {
    return std::unexpected(std::move(
        LLMError{LLMError::Code::NetworkError, http_resp.error_message}));
  }
  if (http_resp.status_code < 200 || http_resp.status_code >= 300) {
    return std::unexpected(std::move(
        map_http_error(http_resp.status_code, http_resp.body, "")));
  }

  // 解析 OpenAI 响应
  try {
    auto j = nlohmann::json::parse(http_resp.body);
    GenerationResult result;
    if (j.contains("choices") && j["choices"].is_array() &&
        !j["choices"].empty()) {
      const auto& choice = j["choices"][0];
      if (choice.contains("message") && choice["message"].is_object()) {
        const auto& message = choice["message"];
        // ADR-0091 §一.1：原生 tool-calling 响应里 content 为 **null** ——
        // 旧代码无条件 get<std::string>() 会抛 type_error 并误报 InvalidRequest。
        if (message.contains("content") && !message["content"].is_null()) {
          if (message["content"].is_string()) {
            result.text = message["content"].get<std::string>();
          } else {
            result.text = message["content"].dump();
          }
        }
        // 原生 tool_calls（数组）逐条解析；arguments 保持 provider 给的 JSON 字符串。
        if (message.contains("tool_calls") && message["tool_calls"].is_array()) {
          for (const auto& tc : message["tool_calls"]) {
            ToolCall call;
            if (tc.contains("id") && tc["id"].is_string()) call.id = tc["id"].get<std::string>();
            if (tc.contains("function") && tc["function"].is_object()) {
              const auto& fn = tc["function"];
              if (fn.contains("name") && fn["name"].is_string()) call.name = fn["name"].get<std::string>();
              if (fn.contains("arguments")) {
                call.arguments = fn["arguments"].is_string()
                                     ? fn["arguments"].get<std::string>()
                                     : fn["arguments"].dump();
              }
            }
            result.tool_calls.push_back(std::move(call));
          }
        }
      }
      if (choice.contains("finish_reason") && choice["finish_reason"].is_string()) {
        result.finish_reason = choice["finish_reason"].get<std::string>();
      }
    }
    if (j.contains("usage") && j["usage"].is_object()) {
      if (j["usage"].contains("prompt_tokens")) {
        result.prompt_tokens = j["usage"]["prompt_tokens"].get<int>();
      }
      if (j["usage"].contains("completion_tokens")) {
        result.completion_tokens = j["usage"]["completion_tokens"].get<int>();
      }
    }
    return std::expected<GenerationResult, LLMError>{std::in_place, std::move(result)};
  } catch (const std::exception& e) {
    return std::unexpected(std::move(
        LLMError{LLMError::Code::InvalidRequest,
                 std::string("Response parse error: ") + e.what()}));
  }
}

std::vector<ILLMProvider::ModelInfo>
CloudLLMAdapter::available_models() const {
  // 实现：返回当前 config 声明的单个 ModelInfo (per REQ-ICC-004 + REQ-CLP-006)
  // capabilities: 4 种模型类型 (Chat + ToolUse + Vision + Completion)
  // context_window: 默认 4096 (cloud provider 通常提供大上下文)
  std::vector<ModelCapability> caps = {ModelCapability::Chat, ModelCapability::ToolUse};
  if (config_.provider == "anthropic") {
    // Anthropic 支持 vision
    caps.push_back(ModelCapability::Vision);
  }
  std::string model_name = config_.model.empty() ? std::string("unknown-cloud-model") : config_.model;
  // Phase 2.0 / Pi #51：窗口按目录查真实值（未收录 ⇒ 保守默认 16384）。
  //
  // ⚠️ NOT redundant: 原实现硬编码 ctx_window = 4096，而本函数自己的注释写的是
  //    「cloud provider 通常提供大上下文」—— 代码与注释自相矛盾。该占位值会让
  //    「provider 自述覆盖」把 qwen-plus 的窗口从 131072 压到 4096
  //    ⇒ 压缩阈值 4096 - 16384 < 0 ⇒ 压缩永远触发。
  //    详见 openspec/changes/2026-12-01-model-catalog-minimal/design.md D2。
  std::int64_t ctx_window = agenticdsl::lookup_model(model_name).context_window;
  return {ModelInfo(std::move(model_name), std::move(caps), ctx_window, config_.provider)};
}

std::unique_ptr<IGenerationStream>
CloudLLMAdapter::generate_stream(const GenerationRequest& req,
                                  std::stop_token token) {
  if (!is_available()) {
    // 返回空流（is_active()=false），调用方 next() 会立即得到 nullopt
    return std::make_unique<CloudGenerationStream>("", /*parse_sse=*/false);
  }

  std::string body = build_request_body(req, /*stream=*/true);
  auto http_resp = do_post(config_.api_endpoint, body, true, token);

  if (http_resp.network_error || http_resp.status_code < 200 ||
      http_resp.status_code >= 300) {
    // 出错时仍返回流实例，body 携带错误信息
    std::string err_body =
        "{\"error\":{\"message\":\"" + http_resp.error_message + "\"}}";
    return std::make_unique<CloudGenerationStream>(err_body, false);
  }

  return std::make_unique<CloudGenerationStream>(http_resp.body, true);
}

} // namespace agenticdsl
