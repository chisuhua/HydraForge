// tests/test_real_llm_env_helper.cpp
// real-llm-core-coverage Phase 0.2: 项目级 helper 自测
//
// 验证 helper 自身契约 (独立于真实 LLM 调用), 与 sibling change
// (chat-real-llm-coverage) 的 examples/pdk_chat_demo/tests/test_real_llm_env_helper.cpp
// 同源 (4 cases 复用, namespace 改为 agenticdsl::test):
//   - skip flag set → 静默 return
//   - no key no skip → FAIL 行为由真实 LLM 测试验证 (本测试仅标记)
//   - DEEPSEEK_API_KEY set → real_llm_config 字段正确
//   - MINIMAX fallback / DEEPSEEK 优先

#include <catch_amalgamated.hpp>

#include <cstdlib>
#include <string>
#include <utility>

#include "test_helpers/real_llm_env.h"

// RAII guard: save/restore env (env 是进程全局, 防止 case 间污染)
class EnvGuard {
  std::string key_;
  std::string saved_;

 public:
  EnvGuard(std::string key, std::string new_value)
      : key_(std::move(key)) {
    if (const char* p = std::getenv(key_.c_str())) {
      saved_ = p;
    }
    if (new_value.empty()) {
      unsetenv(key_.c_str());
    } else {
      setenv(key_.c_str(), new_value.c_str(), 1);
    }
  }
  ~EnvGuard() {
    if (saved_.empty()) {
      unsetenv(key_.c_str());
    } else {
      setenv(key_.c_str(), saved_.c_str(), 1);
    }
  }
};

// ===== helper 自测: skip flag silence =====

TEST_CASE("helper: skip flag set → silent return",
          "[real-llm-core-coverage][helper]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "1");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "");  // 显式 unset
  EnvGuard mm_guard("MINIMAX_API_KEY", "");

  // 应静默 return, 不 FAIL
  agenticdsl::test::require_real_llm_env();
  SUCCEED("helper silently returned on skip=1");
}

TEST_CASE("helper: no key + no skip → resolver reports a readable reason",
          "[real-llm-core-coverage][helper]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "");
  EnvGuard override_guard("HYDRAFORGE_REAL_LLM_PROVIDER", "");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "");
  EnvGuard mm_guard("MINIMAX_API_KEY", "");
  EnvGuard dashscope_guard("DASHSCOPE_API_KEY", "");

  // 直接查 resolver（调 require_real_llm_env() 会触发 Catch2 FAIL，无法在本 case 内断言）
  const auto resolved = agenticdsl::test::resolve_real_llm_env();
  REQUIRE_FALSE(resolved.ok);
  REQUIRE(resolved.provider.empty());
  REQUIRE(resolved.error.find("DASHSCOPE_API_KEY") != std::string::npos);
}

// ===== helper 自测: real_llm_config 字段正确 =====

TEST_CASE("helper: real_llm_config fields correct with DEEPSEEK_API_KEY",
          "[real-llm-core-coverage][helper]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "");
  EnvGuard override_guard("HYDRAFORGE_REAL_LLM_PROVIDER", "");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "test_deepseek_key_xyz");
  EnvGuard mm_guard("MINIMAX_API_KEY", "");  // 强制走 deepseek

  // skip 不需调用, key 已 set → 直接调用 config
  auto cfg = agenticdsl::test::real_llm_config();
  REQUIRE(cfg.provider == "deepseek");
  // ⚠️ 模型名变更 2026-09: deepseek-v4-flash → deepseek-chat. 详见
  //   tests/test_helpers/real_llm_env.h 注释 (DeepSeek reasoning mode 规避).
  REQUIRE(cfg.model == "deepseek-chat");
  REQUIRE(cfg.api_url == "https://api.deepseek.com");
  REQUIRE(cfg.api_key == "test_deepseek_key_xyz");
  REQUIRE(cfg.api_key_env == "DEEPSEEK_API_KEY");
  REQUIRE(cfg.env_used == "DEEPSEEK_API_KEY");
}

TEST_CASE("helper: real_llm_config falls back to MINIMAX",
          "[real-llm-core-coverage][helper]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "");
  EnvGuard override_guard("HYDRAFORGE_REAL_LLM_PROVIDER", "");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "");  // 强制 fallback
  EnvGuard mm_guard("MINIMAX_API_KEY", "test_minimax_key_abc");

  auto cfg = agenticdsl::test::real_llm_config();
  REQUIRE(cfg.provider == "minimax");
  // 2026-12-18：对齐 ~/.config/opencode/opencode.jsonc 的 minimax-cn-openai
  // （baseURL https://api.minimaxi.com/v1，模型 MiniMax-M3.1-Flash）——
  // 旧值 minimax-text-01 + api.minimax.chat 是 placeholder，真打不通。
  REQUIRE(cfg.model == "MiniMax-M3.1-Flash");
  REQUIRE(cfg.api_url == "https://api.minimaxi.com");
  REQUIRE(cfg.api_endpoint == "/v1/chat/completions");
  REQUIRE(cfg.api_key == "test_minimax_key_abc");
  REQUIRE(cfg.api_key_env == "MINIMAX_API_KEY");
}

TEST_CASE("helper: real_llm_config prefers DEEPSEEK when both set",
          "[real-llm-core-coverage][helper]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "");
  EnvGuard override_guard("HYDRAFORGE_REAL_LLM_PROVIDER", "");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "deepseek_wins");
  EnvGuard mm_guard("MINIMAX_API_KEY", "minimax_loses");

  auto cfg = agenticdsl::test::real_llm_config();
  REQUIRE(cfg.provider == "deepseek");
  REQUIRE(cfg.api_key == "deepseek_wins");
}
// ===== provider 显式覆盖 / qwen 回退（2026-11-30）=====

TEST_CASE("helper: HYDRAFORGE_REAL_LLM_PROVIDER=qwen 选中 DashScope",
          "[real-llm-core-coverage][helper][qwen]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "");
  EnvGuard override_guard("HYDRAFORGE_REAL_LLM_PROVIDER", "qwen");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "deepseek_present_but_overridden");
  EnvGuard dashscope_guard("DASHSCOPE_API_KEY", "test_dashscope_key_q1");

  const auto cfg = agenticdsl::test::real_llm_config();
  REQUIRE(cfg.provider == "qwen");
  REQUIRE(cfg.model == "qwen-plus");
  REQUIRE(cfg.api_url == "https://dashscope.aliyuncs.com");
  REQUIRE(cfg.api_endpoint == "/compatible-mode/v1/chat/completions");
  REQUIRE(cfg.api_key == "test_dashscope_key_q1");
  REQUIRE(cfg.api_key_env == "DASHSCOPE_API_KEY");
}

TEST_CASE("helper: 显式覆盖缺 key 时不回退到别家",
          "[real-llm-core-coverage][helper][qwen]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "");
  EnvGuard override_guard("HYDRAFORGE_REAL_LLM_PROVIDER", "qwen");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "deepseek_would_work_but_must_not_be_used");
  EnvGuard dashscope_guard("DASHSCOPE_API_KEY", "");

  const auto resolved = agenticdsl::test::resolve_real_llm_env();
  REQUIRE_FALSE(resolved.ok);
  REQUIRE(resolved.error.find("DASHSCOPE_API_KEY") != std::string::npos);
}

TEST_CASE("helper: 未知的 provider 覆盖 → 报出合法取值",
          "[real-llm-core-coverage][helper][qwen]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "");
  EnvGuard override_guard("HYDRAFORGE_REAL_LLM_PROVIDER", "openai-ish");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "ds_key");

  const auto resolved = agenticdsl::test::resolve_real_llm_env();
  REQUIRE_FALSE(resolved.ok);
  REQUIRE(resolved.error.find("valid: deepseek | minimax | minimax-cn | opencode-go | qwen") !=
          std::string::npos);
}

TEST_CASE("helper: 隐式链不含 qwen（只有 DashScope 时必须显式 opt-in）",
          "[real-llm-core-coverage][helper][qwen]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "");
  EnvGuard override_guard("HYDRAFORGE_REAL_LLM_PROVIDER", "");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "");
  EnvGuard mm_guard("MINIMAX_API_KEY", "");
  EnvGuard dashscope_guard("DASHSCOPE_API_KEY", "test_dashscope_key_q2");

  // 既有 12 个 must_realllm binary 是对着 deepseek 调校的 ⇒ 不允许静默换 provider。
  const auto resolved = agenticdsl::test::resolve_real_llm_env();
  REQUIRE_FALSE(resolved.ok);
  REQUIRE(resolved.error.find("HYDRAFORGE_REAL_LLM_PROVIDER=qwen") != std::string::npos);
}

// ===== minimax-cn / opencode-go 显式 provider（2026-12-18，对齐 ~/.config/opencode）=====

TEST_CASE("helper: HYDRAFORGE_REAL_LLM_PROVIDER=minimax-cn 选中 minimaxi OpenAI 兼容端点",
          "[real-llm-core-coverage][helper][minimax-cn]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "");
  EnvGuard override_guard("HYDRAFORGE_REAL_LLM_PROVIDER", "minimax-cn");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "deepseek_would_work_but_must_not_be_used");
  EnvGuard mm_guard("MINIMAX_API_KEY", "test_minimax_cn_key");

  const auto cfg = agenticdsl::test::real_llm_config();
  REQUIRE(cfg.provider == "minimax-cn");
  REQUIRE(cfg.model == "MiniMax-M3.1-Flash");
  REQUIRE(cfg.api_url == "https://api.minimaxi.com");
  REQUIRE(cfg.api_endpoint == "/v1/chat/completions");
  REQUIRE(cfg.api_key == "test_minimax_cn_key");
  REQUIRE(cfg.api_key_env == "MINIMAX_API_KEY");
}

TEST_CASE("helper: HYDRAFORGE_REAL_LLM_PROVIDER=opencode-go 选中 opencode 网关 + 必需请求头",
          "[real-llm-core-coverage][helper][opencode-go]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "");
  EnvGuard override_guard("HYDRAFORGE_REAL_LLM_PROVIDER", "opencode-go");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "deepseek_would_work_but_must_not_be_used");
  EnvGuard go_guard("OPENCODE_GO_KEY", "test_opencode_go_key");

  const auto cfg = agenticdsl::test::real_llm_config();
  REQUIRE(cfg.provider == "opencode-go");
  REQUIRE(cfg.model == "deepseek-v4.1-flash");
  REQUIRE(cfg.api_url == "https://opencode.ai");
  REQUIRE(cfg.api_endpoint == "/inference/go/openai/v1/chat/completions");
  REQUIRE(cfg.api_key == "test_opencode_go_key");
  REQUIRE(cfg.api_key_env == "OPENCODE_GO_KEY");
  // 网关硬要求：x-opencode-session（缺失 ⇒ 400）+ 非默认 User-Agent（缺失 ⇒ Cloudflare 403）
  bool has_session = false;
  bool has_ua = false;
  for (const auto& [k, v] : cfg.custom_headers) {
    if (k == "x-opencode-session" && !v.empty()) has_session = true;
    if (k == "User-Agent" && !v.empty()) has_ua = true;
  }
  REQUIRE(has_session);
  REQUIRE(has_ua);
}

TEST_CASE("helper: opencode-go 显式覆盖缺 OPENCODE_GO_KEY 时不回退",
          "[real-llm-core-coverage][helper][opencode-go]") {
  EnvGuard skip_guard("HYDRAFORGE_SKIP_REAL_LLM", "");
  EnvGuard override_guard("HYDRAFORGE_REAL_LLM_PROVIDER", "opencode-go");
  EnvGuard ds_guard("DEEPSEEK_API_KEY", "deepseek_would_work_but_must_not_be_used");
  EnvGuard go_guard("OPENCODE_GO_KEY", "");

  const auto resolved = agenticdsl::test::resolve_real_llm_env();
  REQUIRE_FALSE(resolved.ok);
  REQUIRE(resolved.error.find("OPENCODE_GO_KEY") != std::string::npos);
}
