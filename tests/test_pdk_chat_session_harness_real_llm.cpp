// tests/test_pdk_chat_session_harness_real_llm.cpp
// Phase 1 出口判据「真实 LLM 的 ctest case ≥ 2」的落地（`2026-11-30-phase1-real-llm-ctest`）。
//
// 为什么放在 ctest 而不是只靠 `scripts/acceptance/phase1-coding-agent.sh`：
//   验收脚本是**端到端**证据（demo 二进制 + 夹具仓库），但它不是可回归的 ctest case，
//   失败时也无法定位到具体契约。本文件把 Phase 1 的两条**协议契约**钉在真实模型上：
//
//   1) turn 循环（ADR-0090 §二.1/§二.10）：一次 run 走完 provider 往返、turn 计数 = 响应次数、
//      settled 终态、usage 非零、请求里带完整消息且**未**下发未声明的工具。
//   2) 原生工具协议（ADR-0091 §二.1/§二.5 + ADR-0090 V2）：声明的工具带完整 schema 下发；
//      若模型发起调用，则工具被执行**且结果以 `role:"tool"` 回填进下一轮请求**。
//
// 断言强度分层（AGENTS.md §测试断言分层）：
//   - 我方契约（请求内容 / 回填 / 计数 / 终态）= 严格断言；
//   - 模型行为（是否愿意调用工具）= 能力断言（分支内断言，失败原因写明是环境还是产品缺陷）。
//
// 环境：`test_helpers/real_llm_env.h`（显式 provider 覆盖 `HYDRAFORGE_REAL_LLM_PROVIDER`，
// 或 DEEPSEEK / MINIMAX / DASHSCOPE 隐式回退）。标签 `must_realllm` ⇒ 默认套件不跑，
// `ctest -L must_realllm` 显式跑；`HYDRAFORGE_SKIP_REAL_LLM=1` 时**失败**（不允许 mock 冒充）。
#include "catch_amalgamated.hpp"

#include "agent_harness.h"  // hydraforge::pdk::AgentHarness / HarnessConfig / HarnessRunResult

#include "agenticdsl/contract/inmemory_bus.h"
#include "common/llm/turn_provider_adapter.h"  // ILLMProvider → ITurnProvider（唯一跨层点）
#include "common/policy/execution_policy.h"    // ToolMetadata
#include "common/tools/registry.h"
#include "test_helpers/real_llm_env.h"

#include <algorithm>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

using hydraforge::pdk::AgentHarness;
using hydraforge::pdk::HarnessConfig;
using hydraforge::pdk::HarnessRunResult;

namespace {

/// 记录每次 turn 请求/响应的透明代理（委托真实 provider，不改任何内容）。
///
/// 存在理由：真实模型的行为不可控，但**我方发出去的东西**（messages / tools / model）
/// 与**我方回填的东西**（role:"tool"）是可以严格断言的 —— 这层用来取证。
class SpyTurnProvider : public agenticdsl::ITurnProvider {
 public:
  explicit SpyTurnProvider(std::shared_ptr<agenticdsl::ITurnProvider> inner)
      : inner_(std::move(inner)) {}

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest& request,
                                    std::stop_token token) override {
    {
      std::lock_guard<std::mutex> lock(mu_);
      requests_.push_back(request);
    }
    auto response = inner_->generate(request, token);
    {
      std::lock_guard<std::mutex> lock(mu_);
      responses_.push_back(response);
    }
    return response;
  }

  std::vector<agenticdsl::TurnRequest> requests() const {
    std::lock_guard<std::mutex> lock(mu_);
    return requests_;
  }

  std::vector<agenticdsl::TurnResponse> responses() const {
    std::lock_guard<std::mutex> lock(mu_);
    return responses_;
  }

 private:
  std::shared_ptr<agenticdsl::ITurnProvider> inner_;
  mutable std::mutex mu_;
  std::vector<agenticdsl::TurnRequest> requests_;
  std::vector<agenticdsl::TurnResponse> responses_;
};

/// 把"一次 provider 层的失败"翻译成 ctest 结论：
/// 环境类（余额/鉴权/限流/网络）⇒ WARN + SUCCEED（不让 CI 红）；其余 ⇒ 产品缺陷，必须红。
#define REQUIRE_NOT_ENV_BLOCKED(message)                                  \
  do {                                                                    \
    const std::string _msg = (message);                                    \
    REAL_LLM_ENV_BLOCKED_SKIP_MSG(_msg);                                   \
    FAIL("real LLM call failed (not an environment block): " << _msg);     \
  } while (0)

bool has_role(const std::vector<agenticdsl::ChatMessage>& messages,
              const std::string& role) {
  return std::any_of(messages.begin(), messages.end(),
                     [&role](const agenticdsl::ChatMessage& m) { return m.role == role; });
}

const agenticdsl::ToolSpec* find_tool(const std::vector<agenticdsl::ToolSpec>& tools,
                                      const std::string& name) {
  for (const auto& t : tools) {
    if (t.name == name) return &t;
  }
  return nullptr;
}

}  // namespace

// ===== Case 1：turn 循环（无工具）=====

TEST_CASE("harness: 一次 run 在真实 LLM 上走到 settled（无工具）",
          "[must_realllm][realllm][harness][pi-phase1][turn_loop]") {
  agenticdsl::test::must_require_real_llm_env();
  const auto cfg = agenticdsl::test::real_llm_config();

  auto provider = agenticdsl::test::real_llm_provider();
  REQUIRE(provider != nullptr);
  // 适配器持有引用 ⇒ provider 必须比它活得久（局部 unique_ptr，声明在前）
  auto spy = std::make_shared<SpyTurnProvider>(
      std::make_shared<agenticdsl::TurnProviderAdapter>(*provider));

  agenticdsl::ToolRegistry registry;  // 默认会注册内置工具（见下一行注释）
  // `ToolRegistry` 的默认构造会注册内置工具（web_search / get_weather / calculate …）。
  // 本 case 要的是「无工具」的纯 turn 循环 ⇒ 显式清空（`hc.tools` 为空 = 全部已注册工具）。
  for (const auto& builtin : registry.list_tools()) {
    registry.unregister_tool_function(builtin);
  }
  REQUIRE(registry.list_tools().empty());
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  AgentHarness harness(registry, bus.get());

  HarnessConfig hc;
  hc.max_turns = 3;
  // ADR-0091 §二.7.4：装配期能力位（真实 provider 宣告 ToolUse ⇒ 原生协议路径）。
  hc.supports_native_tool_calls = true;
  hc.model = cfg.model;
  hc.tools = {};  // 空 = 全部已注册工具（此处 registry 为空）
  harness.set_config(hc);
  harness.set_provider(spy);

  const auto out = harness.run("请只回答一个阿拉伯数字，不要解释：2 + 3 = ?",
                               /*history=*/{}, "real-llm-turn-loop");
  INFO("provider=" << cfg.provider << " model=" << cfg.model
                   << " turns=" << out.turns << " tokens=" << out.tokens_used
                   << " stop_reason=" << out.stop_reason
                   << " response='" << out.response << "'");
  if (!out.ok) {
    REQUIRE_NOT_ENV_BLOCKED(out.error_message);
  }

  // --- 我方契约（严格）---
  REQUIRE(out.ok);
  REQUIRE(out.stop_reason == "settled");
  REQUIRE(out.turns >= 1);
  REQUIRE(out.tokens_used > 0);  // 用量口径（ADR-0090 §二.5）：真实值或估算值，但不得为 0
  REQUIRE_FALSE(out.response.empty());

  // 请求取样：turn 计数 = provider 响应次数；无工具 ⇒ 请求里不得出现 tools 声明
  const auto requests = spy->requests();
  REQUIRE(requests.size() == static_cast<std::size_t>(out.turns));
  REQUIRE_FALSE(requests.front().messages.empty());
  REQUIRE(requests.front().messages.back().role == "user");
  REQUIRE(requests.front().tools.empty());
  REQUIRE(requests.front().model == cfg.model);
  // 无工具时不应产生任何工具调用（否则是「模型凭空调工具」或声明集泄漏）
  REQUIRE(out.tool_calls == 0);
}

// ===== Case 2：原生工具协议（声明 → 调用 → 回填）=====

TEST_CASE("harness: 工具声明带 schema 下发，调用结果以 role:tool 回填（真实 LLM）",
          "[must_realllm][realllm][harness][pi-phase1][tool_protocol]") {
  agenticdsl::test::must_require_real_llm_env();
  const auto cfg = agenticdsl::test::real_llm_config();

  auto provider = agenticdsl::test::real_llm_provider();
  REQUIRE(provider != nullptr);
  auto spy = std::make_shared<SpyTurnProvider>(
      std::make_shared<agenticdsl::TurnProviderAdapter>(*provider));

  agenticdsl::ToolRegistry registry;
  agenticdsl::ToolMetadata meta{};
  meta.name = "echo";
  meta.description =
      "Echo back the given text. Use this tool whenever the user asks you to echo "
      "something or to look up a word.";
  meta.domain = "test";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.exposure = agenticdsl::ToolExposure::kDirect;  // 明确：直接下发完整 schema
  meta.input_schema = nlohmann::json{
      {"type", "object"},
      {"properties", {{"text", {{"type", "string"}, {"description", "text to echo"}}}}},
      {"required", nlohmann::json::array({"text"})},
  };
  int echo_calls = 0;
  std::string last_text;
  registry.register_tool_function(
      "echo", meta,
      [&echo_calls, &last_text](
          const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
        ++echo_calls;
        auto it = args.find("text");
        last_text = (it == args.end()) ? std::string{} : it->second;
        return nlohmann::json{{"echoed", last_text}};
      });

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  AgentHarness harness(registry, bus.get());

  HarnessConfig hc;
  hc.max_turns = 4;
  // ADR-0091 §二.7.4：装配期能力位（真实 provider 宣告 ToolUse ⇒ 原生协议路径）。
  hc.supports_native_tool_calls = true;
  hc.model = cfg.model;
  hc.tools = {"echo"};
  harness.set_config(hc);
  harness.set_provider(spy);

  const auto out = harness.run(
      "请调用 echo 工具，把 text 参数设为 \"ping\"，然后用一句话告诉我工具返回了什么。",
      /*history=*/{}, "real-llm-tool-protocol");
  INFO("provider=" << cfg.provider << " model=" << cfg.model
                   << " turns=" << out.turns << " tool_calls=" << out.tool_calls
                   << " stop_reason=" << out.stop_reason
                   << " response='" << out.response << "'");
  if (!out.ok) {
    REQUIRE_NOT_ENV_BLOCKED(out.error_message);
  }
  REQUIRE(out.ok);

  const auto requests = spy->requests();
  REQUIRE(requests.size() == static_cast<std::size_t>(out.turns));
  REQUIRE_FALSE(requests.empty());

  // --- 我方契约 1（严格）：声明集下发，且带完整 input_schema（ADR-0091 §二.5/V10）---
  const auto* echo_spec = find_tool(requests.front().tools, "echo");
  REQUIRE(echo_spec != nullptr);
  REQUIRE(echo_spec->input_schema.contains("properties"));
  REQUIRE(echo_spec->input_schema["properties"].contains("text"));
  REQUIRE_FALSE(echo_spec->description.empty());

  // --- 我方契约 2（严格，条件于模型真的调了工具）：结果以 role:"tool" 回填下一轮 ---
  if (out.tool_calls > 0) {
    INFO("echo_calls=" << echo_calls << " last_text='" << last_text << "'");
    REQUIRE(echo_calls >= 1);  // 声明集里只有 echo ⇒ 被调用的就是它
    REQUIRE(last_text == "ping");
    REQUIRE(requests.size() >= 2);  // 工具轮之后必然还有一轮（除非 max_turns 恰好截断）
    if (requests.size() >= 2) {
      REQUIRE(has_role(requests[1].messages, "tool"));
    }
    if (out.stop_reason == "settled") {
      REQUIRE_FALSE(out.response.empty());
    }
  } else {
    // 模型选择直接回答（未调用工具）—— 这是模型行为，不是产品缺陷；
    // 但必须仍是合法终态，且我方不得伪造工具结果。
    WARN("real LLM answered without calling the declared tool "
         "(model behavior, not a product defect); declaration path still verified");
    REQUIRE(out.stop_reason == "settled");
    REQUIRE_FALSE(out.response.empty());
    REQUIRE(echo_calls == 0);
  }
}
