// cloud_adapter.cpp
// 功能描述：云端 LLM 适配器实现（OpenAI 兼容协议）
//          同步 generate() + 流式 generate_stream() + 错误映射 + 重试
// 设计依据：track-01-cloud-llm.md M1.5
// 作者：AgenticDSL Track 0.1
// 最后修改日期：2026-06-07

#include "cloud_adapter.h"
#include "sse_stream.h"
#include "tool_call_stream.h"

#include "agenticdsl/contract/model_catalog.h"
#include "common/log/log.h"  // Phase 2.0 / Pi #51：窗口按目录查真实值

// HTTPS 支持由**全局编译定义** CPPHTTPLIB_OPENSSL_SUPPORT 提供（见根 CMakeLists）。
// ⚠️ 不要在本 TU 里 #define：httplib 是 header-only，宏只在一个 TU 生效会造成
//    inline 符号的 ODR 违例（实测 ClientImpl 析构 SIGSEGV，2026-11-28）。
#include <httplib.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <random>
#include <sstream>
#include <stop_token>
#include <thread>
#include <utility>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>

namespace agenticdsl {

// 头名大小写不敏感比较（HTTP 头名按 RFC 7230 不区分大小写）。
// 用于 custom_headers 的「同名覆盖」判定 —— 自定义头必须能覆盖内建头。
static bool iequals_ci(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    const unsigned char ca = static_cast<unsigned char>(a[i]);
    const unsigned char cb = static_cast<unsigned char>(b[i]);
    if (std::tolower(ca) != std::tolower(cb)) return false;
  }
  return true;
}

// 取 URL 中 scheme+host 之后的部分（含前导 '/'）；无 path 时返回空串。
static std::string url_path_part(const std::string& url) {
  const size_t scheme_end = url.find("://");
  const size_t host_start = (scheme_end == std::string::npos) ? 0 : scheme_end + 3;
  const size_t slash = url.find('/', host_start);
  if (slash == std::string::npos) return {};
  return url.substr(slash);
}

// api_url 带 path 时报警（**不改请求行为**，纯诊断）。
//
// 为什么必须报：`httplib::Client(scheme_host_port)` 只保留 scheme/host/port，
// **静默丢弃 path**（httplib.h:17078-17115）⇒ 用户把网关基址
// （如 https://host/inference/go/openai/v1）填进 api_url 时，那截 path 不生效，
// 请求会打到 api_endpoint 单独给出的路径上 ⇒ 只得到 404/405，**且毫无提示**。
// 2026-12-13 排障实录：为此烧了 3 轮（先怀疑网关、再怀疑产品，最后才发现是
// 这里丢弃 path）。
static void warn_if_api_url_has_path(const std::string& api_url) {
  const std::string path = url_path_part(api_url);
  if (path.empty() || path == "/") return;
  LOG_WARN("[llm] LLMConfig::api_url contains a path ('"
           << path
           << "') but it is IGNORED: httplib::Client keeps only scheme/host/port. "
              "Move the full path into LLMConfig::api_endpoint (otherwise requests "
              "hit the wrong URL, typically HTTP 404/405).");
}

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
// Phase 4.2：流式路径的「立即失败」载体 —— 选项解析失败时返回它，
// 调用方 next() 得到 nullopt，再读 error() 拿到可读原因（不静默吞掉）。
namespace {
class ErrorStream : public IGenerationStream {
 public:
  explicit ErrorStream(LLMError err) : err_(std::move(err)) {}
  std::optional<std::string> next(std::stop_token) override { return std::nullopt; }
  bool is_active() const override { return false; }
  std::optional<LLMError> error() const override { return err_; }

 private:
  LLMError err_;
};
}  // namespace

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
      // ADR-0001：「Cancelled 区分用户主动取消 vs 错误取消」⇒ 取消必须可被调用方识别。
      // 此前只置 active_=false ⇒ error() 恒 nullopt ⇒ 调用方误判为正常 EOF
      // （change 2026-12-11-dsl-call-realtime-streaming 的 B3/C1 端到端验证发现）。
      err_ = LLMError{LLMError::Code::Cancelled, "cancelled by caller"};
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

  std::optional<LLMError> error() const override { return err_; }

private:
  std::string response_body_;
  bool parse_sse_;
  bool active_;
  std::optional<LLMError> err_;
  std::unique_ptr<SSEDecoder> decoder_;
};

namespace {

/// 流式路径的状态码 → LLMError 映射。
///
/// 与 `map_http_error` 的差别：流式路径的响应体已被 ContentReceiver 消费，
/// 拿不到 body 做 message 提取 ⇒ 只按状态码分类（错误码语义与 map_http_error 一致）。
LLMError llm_error_for_status(int status_code) {
  const std::string msg = "HTTP " + std::to_string(status_code);
  if (status_code == 401 || status_code == 403) {
    return LLMError{LLMError::Code::AuthenticationError, msg};
  }
  if (status_code == 429) {
    return LLMError{LLMError::Code::RateLimited, msg};
  }
  if (status_code >= 500) {
    return LLMError{LLMError::Code::ServerError, msg};
  }
  return LLMError{LLMError::Code::InvalidRequest, msg};
}

}  // namespace

// =====================================================================
// Phase 2.3：真增量流（接管 adr-0072-d1-stream-v2-true-streaming）
//
// 与 `CloudGenerationStream` 的区别：后者先把**完整响应体**下载下来，再把 body
// 当 SSE 文本切片回放 —— 用户感知是「等完 → 突然全出」。本类用 httplib 的
// `ContentReceiver` 在**字节到达时**就喂给 SSEDecoder 并吐出 delta。
//
// 线程模型：`IGenerationStream::next()` 是 pull 语义，而 httplib 的同步 POST 会在
// 调用线程里阻塞读完整个响应 ⇒ 请求必须跑在 worker 线程，`next()` 从共享缓冲取
// （mutex + cv）。receiver 把到达的字节追加进 `pending_` 并通知。
//
// 取消：`next()` 观察到 stop_token ⇒ 置 `cancel_` ⇒ receiver 返回 false ⇒
// httplib 中止读取 ⇒ worker 退出。析构同样置 `cancel_` 并 join（先取消后 join，
// 与 TimerService 的同族坑一致：**顺序不能反**）。
//
// 重试：**流式路径不重试** —— 一旦吐过 delta，重放会产生重复内容。失败以
// `error()` 暴露（非流式路径仍有 `do_post` 的指数退避重试）。
// =====================================================================
class CloudLLMAdapter::CloudStreamingGenerationStream
    : public IGenerationStream,
      public IToolCallChunkStream,
      public IToolCallChunkStreamListener {
 public:
  CloudStreamingGenerationStream(LLMConfig config, std::string endpoint,
                                 httplib::Headers headers, std::string body)
      : config_(std::move(config)),
        endpoint_(std::move(endpoint)),
        headers_(std::move(headers)),
        body_(std::move(body)),
        decoder_(std::make_unique<SSEDecoder>()) {
    worker_ = std::thread([this]() { worker_main(); });
  }

  ~CloudStreamingGenerationStream() override {
    // ⚠️ 顺序：先置取消再 join（反了会等满 read timeout 才返回）。
    cancel_.store(true);
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
  }

  std::optional<std::string> next(std::stop_token token) override {
    std::unique_lock<std::mutex> lk(mu_);
    for (;;) {
      if (token.stop_requested()) {
        cancel_.store(true);
        // 同 CloudGenerationStream：取消必须是**可识别**的终态（ADR-0001）；
        // 否则调用方只看到 nullopt ⇒ 误判正常 EOF（B3/C1 端到端验证发现）。
        err_ = LLMError{LLMError::Code::Cancelled, "cancelled by caller"};
        active_ = false;
        cv_.notify_all();
        return std::nullopt;
      }
      if (!active_) return std::nullopt;

      // 把新到的原始字节喂给增量解码器（feed/next 都只在 consumer 线程调用）。
      if (!pending_.empty()) {
        std::string chunk = std::move(pending_);
        pending_.clear();
        lk.unlock();
        decoder_->feed(chunk);
        lk.lock();
      }

      while (auto ev = decoder_->next()) {
        std::vector<ToolCallChunk> arrived;
        auto delta = process_event(ev->data, &arrived);
        if (!arrived.empty()) {
          // 实时片段回调：必须在**释放锁之后**调用（不得持锁调外部回调）。
          auto listener = chunk_listener_;
          lk.unlock();
          bool listener_failed = false;
          if (listener) {
            for (const auto& chunk : arrived) {
              try {
                listener(chunk);
              } catch (...) {
                listener_failed = true;
                break;
              }
            }
          }
          lk.lock();
          if (listener_failed) {
            err_ = LLMError{LLMError::Code::ServerError,
                            "tool_call chunk listener exception"};
            active_ = false;
            return std::nullopt;
          }
        }
        if (delta.has_value()) return delta;
        if (!active_) return std::nullopt;
      }

      if (finished_) {
        active_ = false;
        return std::nullopt;
      }
      // 用带超时的等待轮询 stop_token（stop_token 不参与 cv 的谓词）。
      cv_.wait_for(lk, std::chrono::milliseconds(20));
    }
  }

  bool is_active() const override {
    std::lock_guard<std::mutex> lk(mu_);
    return active_;
  }

  std::optional<LLMError> error() const override {
    std::lock_guard<std::mutex> lk(mu_);
    return err_;
  }

  // === IToolCallChunkStream（L1 私有 SPI）===
  std::optional<ToolCallChunk> next_chunk() override {
    std::lock_guard<std::mutex> lk(mu_);
    if (tool_chunks_.empty()) return std::nullopt;
    auto chunk = std::move(tool_chunks_.front());
    tool_chunks_.pop_front();
    return chunk;
  }
  bool supports_tool_call_chunks() const override { return true; }
  std::optional<std::string> finish_reason() const override {
    std::lock_guard<std::mutex> lk(mu_);
    return finish_reason_;
  }

  // === IToolCallChunkStreamListener（L1 私有可选实时回调）===
  bool supports_tool_call_chunk_listener() const override { return true; }
  void set_tool_call_chunk_listener(
      std::function<void(const ToolCallChunk&)> listener) override {
    std::lock_guard<std::mutex> lk(mu_);
    chunk_listener_ = std::move(listener);
  }

 private:
  /// 处理一条 SSE data 载荷：
  ///  - `[DONE]` ⇒ 结束；
  ///  - `{"error": ...}` ⇒ 记 err_ + active_=false；
  ///  - `choices[0].delta.tool_calls[]` ⇒ 入队 tool_chunks_（同时收集到 `arrived`）；
  ///  - `choices[0].finish_reason` ⇒ 记 finish_reason_（尾块不丢）；
  ///  - `choices[0].delta.content` ⇒ 返回文本增量。
  std::optional<std::string> process_event(const std::string& data,
                                           std::vector<ToolCallChunk>* arrived = nullptr) {
    if (data.empty()) return std::nullopt;
    if (data == "[DONE]") {
      active_ = false;
      return std::nullopt;
    }
    try {
      const auto j = nlohmann::json::parse(data);
      if (j.contains("error")) {
        std::string msg = "provider stream error";
        if (j["error"].is_object()) {
          if (j["error"].contains("message") && j["error"]["message"].is_string()) {
            msg = j["error"]["message"].get<std::string>();
          } else {
            msg = j["error"].dump();
          }
        } else if (j["error"].is_string()) {
          msg = j["error"].get<std::string>();
        }
        err_ = LLMError{LLMError::Code::ServerError, msg};
        active_ = false;
        return std::nullopt;
      }
      if (j.contains("choices") && j["choices"].is_array() &&
          !j["choices"].empty()) {
        const auto& choice = j["choices"][0];
        if (choice.contains("finish_reason") &&
            choice["finish_reason"].is_string()) {
          finish_reason_ = choice["finish_reason"].get<std::string>();
        }
        if (choice.contains("delta") && choice["delta"].is_object()) {
          const auto& delta = choice["delta"];
          if (delta.contains("tool_calls") && delta["tool_calls"].is_array()) {
            for (const auto& tc : delta["tool_calls"]) {
              if (!tc.is_object()) continue;
              ToolCallChunk chunk;
              if (tc.contains("index") && tc["index"].is_number_integer()) {
                chunk.index = tc["index"].get<int>();
                chunk.has_index = true;
              } else {
                chunk.index = 0;
                chunk.has_index = false;
              }
              if (tc.contains("id") && tc["id"].is_string()) {
                chunk.id = tc["id"].get<std::string>();
              }
              if (tc.contains("function") && tc["function"].is_object()) {
                const auto& fn = tc["function"];
                if (fn.contains("name") && fn["name"].is_string()) {
                  chunk.name = fn["name"].get<std::string>();
                }
                if (fn.contains("arguments")) {
                  chunk.arguments = fn["arguments"].is_string()
                                        ? fn["arguments"].get<std::string>()
                                        : fn["arguments"].dump();
                }
              }
              if (arrived != nullptr) arrived->push_back(chunk);
              tool_chunks_.push_back(std::move(chunk));
            }
          }
          if (delta.contains("content") && delta["content"].is_string()) {
            return delta["content"].get<std::string>();
          }
        }
      }
    } catch (...) {
      return std::nullopt;
    }
    return std::nullopt;
  }

  void worker_main() {
    httplib::Client cli(config_.api_url);
    cli.set_connection_timeout(config_.timeout_seconds);
    cli.set_read_timeout(config_.timeout_seconds);
    cli.set_write_timeout(config_.timeout_seconds);

    // 真正的增量读取：receiver 在每个网络分片上被调用（而不是等 build 完 body）。
    auto res = cli.Post(
        endpoint_, headers_, body_, "application/json",
        [this](const char* data, size_t data_length) {
          if (cancel_.load()) return false;
          {
            std::lock_guard<std::mutex> lk(mu_);
            pending_.append(data, data_length);
          }
          cv_.notify_all();
          return true;
        });

    std::lock_guard<std::mutex> lk(mu_);
    if (!res) {
      if (!cancel_.load()) {
        err_ = LLMError{LLMError::Code::NetworkError, "stream connection failed"};
      }
    } else if (res->status < 200 || res->status >= 300) {
      err_ = llm_error_for_status(res->status);
    }
    finished_ = true;
    cv_.notify_all();
  }

  LLMConfig config_;
  std::string endpoint_;
  httplib::Headers headers_;
  std::string body_;
  std::unique_ptr<SSEDecoder> decoder_;  ///< 仅 consumer 线程访问

  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::string pending_;      ///< 未喂给解码器的原始字节
  bool finished_ = false;    ///< worker 已结束（成功或失败）
  bool active_ = true;
  std::optional<LLMError> err_;
  std::deque<ToolCallChunk> tool_chunks_;
  std::function<void(const ToolCallChunk&)> chunk_listener_;
  std::optional<std::string> finish_reason_;
  std::atomic<bool> cancel_{false};
  std::thread worker_;
};

// =====================================================================
// CloudLLMAdapter 构造与配置
// =====================================================================
CloudLLMAdapter::CloudLLMAdapter(LLMConfig config)
    : config_(std::move(config)),
      resolved_api_key_(config_.resolve_api_key()) {
  warn_if_api_url_has_path(config_.api_url);
}

CloudLLMAdapter::~CloudLLMAdapter() = default;

void CloudLLMAdapter::update_config(const LLMConfig& new_config) {
  config_ = new_config;
  resolved_api_key_ = config_.resolve_api_key();
  warn_if_api_url_has_path(config_.api_url);
}

bool CloudLLMAdapter::is_available() const {
  // API key 解析成功且 provider 已配置即视为可用
  return !resolved_api_key_.empty() && !config_.provider.empty();
}

// =====================================================================
// 请求构造
// =====================================================================

std::optional<LLMError> CloudLLMAdapter::validate_multimodal(
    const GenerationRequest& req) const {
  for (const auto& m : req.messages) {
    if (m.content_blocks.empty()) continue;
    if (auto err = validate_content_blocks(m.content_blocks); err.has_value()) {
      return LLMError{LLMError::Code::InvalidRequest, *err};
    }
  }
  return std::nullopt;
}

std::expected<RequestOptions, LLMError> CloudLLMAdapter::resolve_options(
    const GenerationRequest& req) const {
  const std::string model_id =
      req.params.model.empty() ? config_.model : req.params.model;
  // provider 以 adapter 的 config_ 为准（见头文件注记）。
  LLMConfig effective = req.params;
  if (!config_.provider.empty()) {
    effective.provider = config_.provider;
  }
  RequestOptionsInput in{effective, agenticdsl::lookup_model(model_id),
                         config_.top_p};
  auto resolved = agenticdsl::resolve_request_options(in, [](const std::string& msg) {
    LOG_WARN("[llm] " + msg);
  });
  if (!resolved.has_value()) {
    return std::unexpected(
        LLMError{LLMError::Code::InvalidRequest, resolved.error()});
  }
  return *resolved;
}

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
  // ── 自定义请求头（additive，零行为变更）────────────────────────────
  // 用途：opencode 网关要求 `x-opencode-session`（缺失 ⇒ 400 MissingSessionID）
  // 与非默认 User-Agent（Cloudflare 1010）；CloudLLMAdapter 无 User-Agent 字段。
  //
  // 语义：
  // - **未配置 ⇒ 请求头与改动前逐字节相同**（本段是纯追加，默认路径零影响）。
  // - **同名头覆盖**：自定义条目覆盖内建同名头（Authorization / Accept /
  //   OpenAI-Organization）⇒ 调用方显式指定即视为覆盖意图。
  // - **顺序**：内建在前、自定义在后（httplib 按 vector 顺序发出）。
  // - ⚠️ **Content-Type 被显式排除**：httplib 的 content_type 参数会再写一条 ⇒
  //   两条同名 Content-Type ⇒ HTTP 415（2026-11-28 实测）。此处拦掉避免误配。
  const auto apply_custom = [&headers](
                                 const std::vector<std::pair<std::string, std::string>>& extra) {
    for (const auto& kv : extra) {
      const std::string& key = kv.first;
      const std::string& value = kv.second;
      if (key.empty()) continue;
      // Content-Type 由 httplib 的 content_type 参数统一管理 ⇒ 不接受自定义覆盖。
      if (iequals_ci(key, "Content-Type")) continue;
      auto it = std::find_if(
          headers.begin(), headers.end(),
          [&key](const std::pair<std::string, std::string>& kv2) {
            return iequals_ci(kv2.first, key);
          });
      if (it != headers.end()) {
        it->second = value;  // 同名覆盖
      } else {
        headers.emplace_back(key, value);
      }
    }
  };

  apply_custom(config_.custom_headers);

  // 环境变量来源（每行一条 `Key: Value`）—— 便于把 secret 头留在环境里。
  if (config_.custom_headers_env.has_value() && !config_.custom_headers_env->empty()) {
    if (const char* env_val = std::getenv(config_.custom_headers_env->c_str())) {
      std::vector<std::pair<std::string, std::string>> from_env;
      std::string line;
      std::istringstream iss(env_val);
      while (std::getline(iss, line)) {
        // 跳过空行与以 # 开头的注释行。
        const size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        if (line[start] == '#') continue;
        const size_t sep = line.find(':', start);
        if (sep == std::string::npos) continue;
        const std::string key = line.substr(start, sep - start);
        size_t vstart = line.find_first_not_of(" \t", sep + 1);
        if (vstart == std::string::npos) continue;
        const std::string value = line.substr(vstart);
        if (key.empty()) continue;
        from_env.emplace_back(key, value);
      }
      apply_custom(from_env);  // 环境变量条目在后 ⇒ 同名时覆盖 custom_headers
    }
  }
  return headers;
}

std::string CloudLLMAdapter::build_request_body(const GenerationRequest& req,
                                                 bool stream,
                                                 const RequestOptions& opts) const {
  // OpenAI /v1/chat/completions 请求体格式（兼容 DeepSeek/Qwen/月之暗面）
  nlohmann::json j;
  j["model"] = req.params.model.empty() ? config_.model : req.params.model;
  // ADR-0091 §二.1：messages 数组是原生工具协议的**必需承载**。
  // 有 messages（原生路径）时逐条下发；否则回落到旧的单条 user 消息。
  if (!req.messages.empty()) {
    nlohmann::json msgs = nlohmann::json::array();
    for (const auto& m : req.messages) {
      // Phase 4.2 / #13：内容块**非空** ⇒ 多模态形态（`content: [...]`）；
      // 为空 ⇒ 既有字符串路径（逐字节不变）。
      nlohmann::json msg = {{"role", m.role},
                            {"content", m.content_blocks.empty()
                                            ? nlohmann::json(m.content)
                                            : encode_content_blocks(m.content_blocks)}};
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
        // OpenAI 兼容：tool_calls 消息 content 可为 null。
        // ⚠️ 有内容块时**不得**覆盖成 null（内容块优先，见上）。
        if (m.content.empty() && m.content_blocks.empty()) msg["content"] = nullptr;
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
  // Phase 4.2：采样四档 + thinking 字段（未启用 ⇒ 与既有实现逐字相同）。
  apply_request_options(j, opts);
  j["stream"] = stream;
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

  if (auto multi_err = validate_multimodal(req); multi_err.has_value()) {
    return std::unexpected(std::move(*multi_err));
  }
  const auto opts = resolve_options(req);
  if (!opts.has_value()) {
    return std::unexpected(std::move(opts.error()));
  }
  std::string body = build_request_body(req, /*stream=*/false, *opts);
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
  std::vector<ModelCapability> caps = {ModelCapability::Chat, ModelCapability::ToolUse,
                                       ModelCapability::ToolUseStreaming};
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
    // 不得返回 ok=true + 空文本（AC-6）：用带 error() 的空流暴露原因。
    return std::make_unique<ErrorStream>(
        LLMError{LLMError::Code::InvalidRequest, "API key not configured"});
  }

  if (auto multi_err = validate_multimodal(req); multi_err.has_value()) {
    return std::make_unique<ErrorStream>(std::move(*multi_err));
  }
  const auto opts = resolve_options(req);
  if (!opts.has_value()) {
    // 流式接口无法返回 expected ⇒ 用一个**带 error() 的空流**表达（调用方读 error()）。
    return std::make_unique<ErrorStream>(opts.error());
  }
  std::string body = build_request_body(req, /*stream=*/true, *opts);
  // Phase 2.3：真增量传输（边到边解析 SSE）——
  // 不再走 `do_post` 下全文再切片；首 token 在第一个网络分片到达时就能吐出。
  auto headers_vec = build_headers(/*stream=*/true);
  httplib::Headers headers(headers_vec.begin(), headers_vec.end());
  return std::make_unique<CloudStreamingGenerationStream>(
      config_, config_.api_endpoint, std::move(headers), std::move(body));
}

} // namespace agenticdsl
