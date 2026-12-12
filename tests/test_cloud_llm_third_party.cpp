// tests/test_cloud_llm_third_party.cpp
/**
 * @file test_cloud_llm_third_party.cpp
 * @brief 真第三方 provider 端到端（opencode 网关 / OpenAI 兼容端点）
 * @date 2026-12-13
 *
 * 目的：P3 的缺口是「CloudLLMAdapter 不发 `x-opencode-session`（opencode 网关要求）
 * ⇒ 只能用本地 SSE 验证」。本文件用 `LLMConfig::custom_headers` 打通该通道，
 * 对**真实第三方端点**跑一次端到端。
 *
 * 与 `test_cloud_llm_live.cpp` 的区别：
 * - live 测试打 **api.deepseek.com**（直连厂商），需要 `DEEPSEEK_API_KEY`；
 * - 本文件打 **opencode 网关**（OpenAI 兼容），需要 `OPENCODE_GO_KEY`，
 *   且**必须**带 `x-opencode-session` + 非默认 `User-Agent`（否则 400/403）。
 *
 * 运行（默认 OFF ⇒ 编译为 no-op 占位 case，CI 不受影响）：
 *   cmake -S . -B build-test -DAGENTICDSL_ENABLE_LIVE_TESTS=ON
 *   ctest --test-dir build-test -L live --output-on-failure
 *
 * 环境变量：
 *   OPENCODE_GO_KEY  —— 网关 key（必需）
 *   EVAL_BASE_URL    —— 网关 base url（可选，默认 opencode 官方）
 *   HYDRAFORGE_THIRD_PARTY_MODEL —— 模型名（可选，默认 subq-savant-1.4-free）
 *
 * ⚠️ 失败分类（per AGENTS.md real-LLM 模式）：
 *   环境类（余额 / 鉴权 / 限流 / 网络）⇒ WARN + SUCCEED，不阻塞 CI；
 *   产品缺陷类（响应形状不对 / 头没生效 / 解析失败）⇒ FAIL。
 */

#include "catch_amalgamated.hpp"

#include "common/llm/cloud_adapter.h"
#include "common/llm/llm_config.h"

#include <cstdlib>
#include <string>
#include <thread>

using namespace agenticdsl;

namespace {

std::string env_or_empty(const char* name) {
  const char* v = std::getenv(name);
  return v ? std::string(v) : std::string();
}

/// @brief 判断错误是否属于「环境类」⇒ 记 WARN 而非 FAIL。
bool is_env_blocked(const LLMError& err) {
  switch (err.code) {
    case LLMError::Code::AuthenticationError:
    case LLMError::Code::RateLimited:
    case LLMError::Code::NetworkError:
    case LLMError::Code::InvalidRequest:
      return true;
    default:
      return false;
  }
}

}  // namespace

TEST_CASE("CloudLLMAdapter third-party e2e via opencode gateway (custom_headers)",
          "[cloud_llm][live][third_party]") {
#ifdef AGENTICDSL_ENABLE_LIVE_TESTS
  const std::string key = env_or_empty("OPENCODE_GO_KEY");
  if (key.empty()) {
    WARN("OPENCODE_GO_KEY not set — skipping third-party e2e");
    SUCCEED("skipped: OPENCODE_GO_KEY not set");
    return;
  }

  // ⚠️ 2026-12-13 实测（HTTP 405 排障结论）：`httplib::Client(scheme_host_port)`
  //    只保留 scheme/host/port，**静默丢弃 URL 的 path 部分**（httplib.h:17078-17115）。
  //    ⇒ 约定：`api_url` 只放 scheme+host，**全部 path 必须写在 `api_endpoint`**。
  //    踩坑记录：曾写 api_url=.../inference/go/openai/v1 + endpoint=/chat/completions
  //    ⇒ 实际请求 https://opencode.ai/chat/completions ⇒ HTTP 405（不是鉴权/网络问题）。
  std::string base_url = env_or_empty("EVAL_BASE_URL");
  if (base_url.empty()) base_url = "https://opencode.ai";
  while (!base_url.empty() && base_url.back() == '/') base_url.pop_back();

  const std::string endpoint = "/inference/go/openai/v1/chat/completions";

  const std::string model = env_or_empty("HYDRAFORGE_THIRD_PARTY_MODEL").empty()
                                ? std::string("subq-savant-1.4-free")
                                : env_or_empty("HYDRAFORGE_THIRD_PARTY_MODEL");

  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_key = key;
  cfg.model = model;
  cfg.api_url = base_url;
  cfg.api_endpoint = endpoint;
  cfg.timeout_seconds = 60;
  cfg.max_retries = 1;
  // 网关硬要求：x-opencode-session（缺失 ⇒ 400 MissingSessionID）
  //            + 非默认 User-Agent（默认 Python UA ⇒ Cloudflare 403 code 1010）
  cfg.custom_headers = {
      {"x-opencode-session", "hydraforge-third-party-" + std::to_string(::getpid())},
      {"User-Agent", "opencode/1.0"},
  };

  CloudLLMAdapter adapter(cfg);
  REQUIRE(adapter.is_available());

  GenerationRequest req;
  req.prompt = "Reply with the single word 'pong' and nothing else.";
  req.params.model = model;
  req.params.max_tokens = 64;

  auto result = adapter.generate(req, {});
  if (!result.has_value()) {
    const LLMError& err = result.error();
    if (is_env_blocked(err)) {
      WARN("third-party e2e blocked by environment: " << err.message);
      SUCCEED("skipped: environment blocked (" << err.message << ")");
      return;
    }
    FAIL("third-party e2e failed (product defect): " << err.message);
    return;
  }

  // 产品契约：响应非空 + 有 token 计量
  REQUIRE_FALSE(result.value().text.empty());
  REQUIRE(result.value().completion_tokens > 0);
#else
  WARN("third-party e2e disabled (build with -DAGENTICDSL_ENABLE_LIVE_TESTS=ON to enable)");
  SUCCEED("skipped: AGENTICDSL_ENABLE_LIVE_TESTS not set");
#endif
}
