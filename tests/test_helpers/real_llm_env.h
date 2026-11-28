// tests/test_helpers/real_llm_env.h
// real-llm-core-coverage Phase 0: 项目级真实 LLM env helper
//
// 从 sibling change (chat-real-llm-coverage) 的
// examples/pdk_chat_demo/tests/test_helpers/real_llm_env.h 提升到项目级,
// 供 core 测试树 (tests/) 各路径复用。API 与 sibling 一致 (额外新增
// real_llm_env_skipped() — 供 core 树测试在 CI 下 short-circuit),
// namespace 从 pdk_chat_demo::testing 改为 agenticdsl::test (与 http_mock_server.h 一致)。
//
// API:
//   - require_real_llm_env() — 直接调 Catch2 FAIL (无 try/catch 多余样板)
//   - real_llm_config()       — 从 env 构造 LLMConfig (deepseek 优先)
//   - real_llm_provider()     — factory.create() wrapper
//
// 行为变更 (env var 真值表):
//   HYDRAFORGE_SKIP_REAL_LLM=1     → 静默 return (opt-in skip)
//   else + key set (DEEPSEEK/MINIMAX) → run
//   else + no key                   → FAIL (硬失败)
//
// 设计依据 (Oracle 审查 sibling change + design.md §helper 迁移):
//   - ILLMProvider: common/llm/llm_types.h (非 include/agenticdsl/llm/...)
//   - Header-only inline (与 tests/test_helpers/http_mock_server.h 一致)
//   - pdk_chat_demo helper 保留为内联副本 (便于参考), 本项目级 helper 独立演进
//
// 用法 (per test):
//   #include "test_helpers/real_llm_env.h"
//   TEST_CASE("...real LLM test...", "[realllm]") {
//     agenticdsl::test::require_real_llm_env();
//     // ... test body (API key guaranteed non-empty below) ...
//   }

#pragma once

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <memory>
#include <string>

#include <catch_amalgamated.hpp>

#include "common/llm/llm_types.h"            // ILLMProvider (src/common/llm/llm_types.h)
#include "common/llm/llm_provider_factory.h" // LLMProviderFactory
#include "common/llm/llm_config.h"           // LLMConfig

namespace agenticdsl::test {

// ===== env var 真值表 =====
//
// 单一路径 — 直接调 Catch2 FAIL:
//   - skip flag set      → 静默 return
//   - key set (deepseek) → return, key is DEEPSEEK_API_KEY
//   - key set (minimax)  → return, key is MINIMAX_API_KEY
//   - no key + no skip   → FAIL("real LLM env required: ...")
//
// 调用方不需要 try/catch (Catch2 FAIL 内部抛异常, Catch2 标记当前 TEST_CASE 为 FAIL).
inline void require_real_llm_env() {
  // 1. opt-in skip
  if (const char* skip = std::getenv("HYDRAFORGE_SKIP_REAL_LLM");
      skip && std::string(skip) == "1") {
    return;  // 静默 skip — 测试应自行 short-circuit
  }
  // 2. DEEPSEEK_API_KEY set → ok
  if (const char* ds = std::getenv("DEEPSEEK_API_KEY");
      ds && ds[0] != '\0') {
    return;
  }
  // 3. MINIMAX_API_KEY set → ok
  if (const char* mm = std::getenv("MINIMAX_API_KEY");
      mm && mm[0] != '\0') {
    return;
  }
  // 4. 无 key + 无 skip → 硬失败
  FAIL("real LLM env required: set DEEPSEEK_API_KEY or MINIMAX_API_KEY, "
       "or set HYDRAFORGE_SKIP_REAL_LLM=1 to opt-in skip");
}

inline void must_require_real_llm_env() {
  if (const char* skip = std::getenv("HYDRAFORGE_SKIP_REAL_LLM");
      skip && std::string(skip) == "1") {
    FAIL("[must_realllm] test cannot opt-in skip via HYDRAFORGE_SKIP_REAL_LLM=1; "
         "real LLM validation is REQUIRED. Unset the env var and provide "
         "DEEPSEEK_API_KEY or MINIMAX_API_KEY (e.g. via CI secret).");
    return;
  }
  if (const char* ds = std::getenv("DEEPSEEK_API_KEY");
      ds && ds[0] != '\0') {
    return;
  }
  if (const char* mm = std::getenv("MINIMAX_API_KEY");
      mm && mm[0] != '\0') {
    return;
  }
  FAIL("[must_realllm] test requires DEEPSEEK_API_KEY or MINIMAX_API_KEY. "
       "Real LLM validation is REQUIRED (no mock-only fallback).");
}

// 查询 skip flag — 供测试主体在 require_real_llm_env() 后 short-circuit:
//   require_real_llm_env();
//   if (real_llm_env_skipped()) { SUCCEED("skipped: HYDRAFORGE_SKIP_REAL_LLM=1"); return; }
// 必要性: skip=1 时 require 静默 return, 但测试主体若不提前返回,
// 会用空 api_key 构造 provider → generate 失败 → 测试误 FAIL (CI 必红).
// sibling (pdk_chat_demo) 测试无需此函数 (examples=OFF 时 CI 不构建),
// 但 core 树测试 (CI 默认构建) 必须显式 short-circuit.
inline bool real_llm_env_skipped() {
  const char* skip = std::getenv("HYDRAFORGE_SKIP_REAL_LLM");
  return skip && std::string(skip) == "1";
}

// ===== 真实 LLM 失败的「环境阻断」分类 =====
//
// 目的：把「环境 / 账户条件导致的失败」与「产品缺陷导致的失败」分开 ——
//   前者（余额不足 / 鉴权失效 / 限流 / 网络不可达）不该让 CI 红；
//   后者（parse / schema / tool_call / 参数错误）必须红。
//
// 依据：docs/audits/METHODOLOGY.md §7「Mock vs Real LLM 区分原则」的 5 类 Real FAIL 模式：
//   Insufficient Balance / Auth / Network → 环境；Parse / Schema / tool_call → 产品缺陷。
//
// ⚠️ 刻意**不**匹配 parse / schema / tool-call / 参数错误 —— 那些是产品缺陷，必须失败。
//
// 注：本仓 sibling 副本（examples/pdk_chat_demo/tests/test_helpers/real_llm_env.h）
//     按 AGENTS.md 治理层模式 #5 保持 frozen，不同步本节；本文件是唯一权威。

// 纯消息版（供只拿到 error_message 字符串的测试使用，如 worker pool 的 meta）
inline bool real_llm_env_blocked_message(const std::string& message) {
  std::string m = message;
  std::transform(m.begin(), m.end(), m.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  static const char* kBlocked[] = {
      "insufficient balance",   // DeepSeek 402
      "quota exceeded",
      "billing",
      "invalid api key",
      "authentication",
      "unauthorized",
      "connection failed",
      "connection reset",
      "timed out",
      "timeout",
      "resolve host",
      "name resolution",
      "certificate",
      "ssl error",
      "ssl connect",
  };
  for (const char* needle : kBlocked) {
    if (m.find(needle) != std::string::npos) return true;
  }
  return false;
}

// 结构化版（拿到 LLMError 时优先看错误码，再看消息）
inline bool real_llm_env_blocked(const agenticdsl::LLMError& err) {
  switch (err.code) {
    case agenticdsl::LLMError::Code::NetworkError:
    case agenticdsl::LLMError::Code::AuthenticationError:
    case agenticdsl::LLMError::Code::RateLimited:
      return true;
    default:
      break;
  }
  return real_llm_env_blocked_message(err.message);
}

// 环境阻断时：WARN 留痕 + SUCCEED（不算失败）。用法（必须在 TEST_CASE 内）：
//   REAL_LLM_ENV_BLOCKED_SKIP(result.error());
// 或（只有消息时）：
//   REAL_LLM_ENV_BLOCKED_SKIP_MSG(meta["error_message"]);
#define REAL_LLM_ENV_BLOCKED_SKIP(err)                                         \
  do {                                                                          \
    if (::agenticdsl::test::real_llm_env_blocked(err)) {                        \
      WARN("real LLM environment blocked: " << (err).message);                 \
      SUCCEED("skipped: real LLM environment blocked (balance/auth/network)");  \
      return;                                                                   \
    }                                                                           \
  } while (0)

#define REAL_LLM_ENV_BLOCKED_SKIP_MSG(message)                                  \
  do {                                                                          \
    const std::string _hf_msg = (message);                                     \
    if (::agenticdsl::test::real_llm_env_blocked_message(_hf_msg)) {           \
      WARN("real LLM environment blocked: " << _hf_msg);                       \
      SUCCEED("skipped: real LLM environment blocked (balance/auth/network)");  \
      return;                                                                   \
    }                                                                           \
  } while (0)

// Helper struct — 暴露从 env 解析后的 provider config
struct RealLLMConfig {
  std::string provider;       // "deepseek" | "minimax"
  std::string model;          // e.g. "deepseek-v4-flash"
  std::string api_url;        // provider endpoint
  std::string api_endpoint;   // path
  std::string api_key;        // 取自 env (helper 内部绝不 log 此字段)
  std::string api_key_env;    // "DEEPSEEK_API_KEY" | "MINIMAX_API_KEY"
  std::string env_used;       // 同 api_key_env (冗余, 便于日志)
};

// 从 env 构造配置 (deepseek 优先, fallback minimax)
// 假定 require_real_llm_env() 已调用 (key 非空已保证)
inline RealLLMConfig real_llm_config() {
  RealLLMConfig cfg;
  if (const char* ds = std::getenv("DEEPSEEK_API_KEY");
      ds && ds[0] != '\0') {
    cfg.provider = "deepseek";
    // ⚠️ NOT redundant: 使用 "deepseek-chat" 别名（非 "deepseek-v4-flash"）
    // 原因：DeepSeek API 行为变更（2026-09 实证）—— model 名 "deepseek-v4-flash"
    // 触发 reasoning mode（response.reasoning_content 耗光所有 token，
    // response.content 永远 ""），"deepseek-chat" 映射到同一 v4-flash 引擎
    // 但不触发 reasoning（response.content 直接返回 DSL）。curl 实证：
    //   deepseek-v4-flash + plan prompt + max_tokens=4096 → content=""
    //     (reasoning_tokens=4096/4096, finish_reason=None)
    //   deepseek-chat   + plan prompt + max_tokens=2048 → content="```markdown..."
    //     (reasoning_tokens=0, content=80 tokens)
    // 影响：test_plan_execute_realllm.cpp C.1/C.2/C.3 (plan/verify phase
    // 用 .text.empty() 判断空响应) 之前 deepseek-v4-flash 永远 FAIL。
    // 修复后：content 正常返回 → .text 非空 → plan_phase 成功。
    cfg.model = "deepseek-chat";
    cfg.api_url = "https://api.deepseek.com";
    cfg.api_endpoint = "/chat/completions";
    cfg.api_key = ds;
    cfg.api_key_env = "DEEPSEEK_API_KEY";
  } else if (const char* mm = std::getenv("MINIMAX_API_KEY");
             mm && mm[0] != '\0') {
    cfg.provider = "minimax";
    cfg.model = "minimax-text-01";
    cfg.api_url = "https://api.minimax.chat";  // placeholder URL, 当前未使用
    cfg.api_endpoint = "/v1/text/chatcompletion_v2";
    cfg.api_key = mm;
    cfg.api_key_env = "MINIMAX_API_KEY";
  }
  cfg.env_used = cfg.api_key_env;
  return cfg;
}

// 构造 LLMProvider 实例 (返回 unique_ptr, 调用方持有)
inline std::unique_ptr<agenticdsl::ILLMProvider> real_llm_provider() {
  auto cfg = real_llm_config();
  agenticdsl::LLMConfig llm_cfg;
  llm_cfg.provider = cfg.provider;
  llm_cfg.model = cfg.model;
  llm_cfg.api_url = cfg.api_url;
  llm_cfg.api_endpoint = cfg.api_endpoint;
  llm_cfg.api_key = cfg.api_key;
  llm_cfg.api_key_env = cfg.api_key_env;

  agenticdsl::LLMProviderFactory factory;
  return factory.create(llm_cfg);
}

}  // namespace agenticdsl::test