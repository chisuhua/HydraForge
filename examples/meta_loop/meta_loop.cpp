// examples/meta_loop/meta_loop.cpp
// 功能描述：generate_subgraph 元循环（meta-loop）示例。
//           默认 MockLLMProvider 模式（无模型权重依赖）：
//             主图 start → assign → generate_subgraph → end；
//             每次生成调用消费一条预设响应（一整张 /dynamic/** DAG），调度器注册并执行它；
//             生成的图里含 tool_call（calculate）与再生成节点（gen2）继续下一 hop，
//             直到模型不再出图（自然停止）；第二个场景用 max_subgraph_depth: 1 演示
//             预算耗尽 = 优雅收尾（terminated_by_budget）。
//           --real-llm 模式：用真实 LLM provider（环境变量选 minimax-cn / opencode-go /
//             deepseek / qwen）跑同一份 meta_loop.agent.md，模型自己写 /dynamic 图（含工具调用）。
//           prompt 里的工具清单来自引擎注入的 available_tools（Phase 2 D5），不再手写；
//           本示例把内置 calculate 重注册为带 input_schema 的工具，让注入 schema 可见参数。
// 设计依据：docs/architecture/meta-loop-architecture-2026-12.md
//          openspec/changes/generate-subgraph-min-support/（Phase 4 真实消费者 / Phase 2 注入）
// 作者：build agent (general 模式)
// 最后修改日期：2026-12-19

#include "core/engine.h"
#include "common/llm/mock_provider.h"
#include "common/llm/llm_config.h"
#include "common/llm/llm_provider_factory.h"
#include "agenticdsl/contract/i_llm_provider_decorator.h"
#include "core/types/context.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <unistd.h>  // getpid() — opencode-go 网关要求每个客户端带 x-opencode-session

namespace {

// 生成一个 /dynamic/<id> 子图块，作为 generate_subgraph 的模型响应。
std::string dynamic_graph(const std::string& id, const std::string& nodes) {
  return "### AgenticDSL `/dynamic/" + id +
         "`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" +
         nodes + "\n# --- END AgenticDSL ---\n```\n";
}

// set_llm_provider / 构造器必定用 CostTrackingDecorator 包装 ⇒ 先解装饰层再取 mock。
// 直接 dynamic_cast<MockLLMProvider*> 会失败（与 examples/agent_loop 同一坑）。
agenticdsl::MockLLMProvider* get_mock(agenticdsl::ILLMProvider* provider) {
  if (auto* m = dynamic_cast<agenticdsl::MockLLMProvider*>(provider)) return m;
  if (auto* deco = dynamic_cast<agenticdsl::ILLMProviderDecorator*>(provider)) {
    return dynamic_cast<agenticdsl::MockLLMProvider*>(deco->inner());
  }
  return nullptr;
}

// 内置 calculate 的 ToolMetadata 没有 input_schema（注入的 available_tools 只有名字）。
// 示例把同名 calculate 重注册为带参数 schema 的工具，让 prompt 注入的 schema 能看到 a / b / op。
void register_typed_calculate(agenticdsl::DSLEngine& engine) {
  auto& registry = engine.get_tool_registry();
  registry.unregister_tool_function("calculate");

  agenticdsl::ToolMetadata meta;
  meta.name = "calculate";
  meta.description = "Evaluate a op b (op is one of + - * /)";
  meta.domain = "builtin";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.approval = agenticdsl::ApprovalPolicy{true, true, false, false};
  meta.input_schema = nlohmann::json{
      {"type", "object"},
      {"properties",
       {{"a", {{"type", "string"}}},
        {"b", {{"type", "string"}}},
        {"op", {{"type", "string"}, {"enum", nlohmann::json::array({"+", "-", "*", "/"})}}}}},
      {"required", nlohmann::json::array({"a", "b", "op"})}};

  engine.register_tool(
      "calculate", meta,
      [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
        auto a_it = args.find("a");
        auto b_it = args.find("b");
        auto op_it = args.find("op");
        if (a_it == args.end() || b_it == args.end() || op_it == args.end()) {
          return nlohmann::json{{"error", "Missing arguments: a, b, op"}};
        }
        try {
          double a = std::stod(a_it->second);
          double b = std::stod(b_it->second);
          const std::string& op = op_it->second;
          if (op == "/" && b == 0.0) return nlohmann::json{{"error", "Division by zero"}};
          double result = 0.0;
          if (op == "+") result = a + b;
          else if (op == "-") result = a - b;
          else if (op == "*") result = a * b;
          else if (op == "/") result = a / b;
          else return nlohmann::json{{"error", "Unsupported operator: " + op}};
          return nlohmann::json{{"result", result}};
        } catch (const std::exception&) {
          return nlohmann::json{{"error", "Invalid number format"}};
        }
      });
}

std::vector<std::string> dynamic_trace_paths(const agenticdsl::DSLEngine& engine) {
  std::vector<std::string> out;
  for (const auto& t : engine.get_last_traces()) {
    if (t.node_path.rfind("/dynamic/", 0) == 0) out.push_back(t.node_path);
  }
  return out;
}

// 场景 1：meta-loop 两 hop（生成的图里有 tool_call + 再生成）后自然停止。
int run_generation_demo(const std::string& dsl_path) {
  auto engine = agenticdsl::DSLEngine::from_file(dsl_path);
  if (!engine) {
    std::cerr << "[ERROR] DSLEngine::from_file returned null: " << dsl_path << "\n";
    return 1;
  }

  auto* mock = get_mock(engine->get_llm_provider());
  if (!mock) {
    std::cerr << "[ERROR] engine is not using MockLLMProvider\n";
    return 1;
  }
  register_typed_calculate(*engine);

  // hop 1：动态图 d1 = start → tool_call(calculate 2+3) → assign → 再生成(gen2)。
  mock->enqueue_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/calc"]}
    - {id: calc, type: tool_call, tool: calculate, arguments: {a: "2", b: "3", op: "+"}, output_keys: ["sum"], next: ["/dynamic/d1/prep"]}
    - {id: prep, type: assign, assign: {hop1_seen: "yes"}, next: ["/dynamic/d1/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "hop2", output_keys: ["next_path"]}
)"));
  // hop 2：叶子动态图 d2（也有一次 tool_call），不再含生成节点 ⇒ 自然停止。
  mock->enqueue_response(dynamic_graph("d2", R"(
    - {id: start, type: start, next: ["/dynamic/d2/calc"]}
    - {id: calc, type: tool_call, tool: calculate, arguments: {a: "2", b: "3", op: "*"}, output_keys: ["product"], next: ["/dynamic/d2/finish"]}
    - {id: finish, type: assign, assign: {hop2_done: "yes"}}
)"));
  // 兜底：模型不再出图 = 主动停止（本图没有第三轮生成节点，不会用到）。
  mock->set_fixed_response("");

  agenticdsl::Context ctx;
  ctx["task"] = std::string("decompose a task with the meta-loop");

  auto r = engine->run(ctx);
  const auto dyn_paths = dynamic_trace_paths(*engine);

  std::cout << "[INFO] generation demo: success=" << (r.success ? "true" : "false")
            << " message=" << r.message << "\n";
  for (const auto& p : dyn_paths) std::cout << "  [TRACE] " << p << "\n";

  const bool hop1 = r.final_context.value("hop1_seen", "") == "yes";
  const bool hop2 = r.final_context.value("hop2_done", "") == "yes";
  const bool sum_ok = r.final_context.contains("sum") &&
                      r.final_context["sum"].value("result", 0.0) == 5.0;
  const bool product_ok = r.final_context.contains("product") &&
                          r.final_context["product"].value("result", 0.0) == 6.0;
  const bool generated_path_is_string =
      r.final_context.contains("generated_path") &&
      r.final_context["generated_path"].is_string() &&
      r.final_context["generated_path"].get<std::string>() == "/dynamic/d1";
  const bool next_path_is_string =
      r.final_context.contains("next_path") && r.final_context["next_path"].is_string() &&
      r.final_context["next_path"].get<std::string>() == "/dynamic/d2";
  // d1: start/calc/prep/gen2 + d2: start/calc/finish = 7
  const bool dynamic_nodes = dyn_paths.size() == 7;
  // prompt 注入守卫：渲染给 generate_subgraph 的 prompt 含工具 schema（input_schema）与剩余预算。
  const std::string first_prompt =
      mock->call_history().empty() ? std::string() : mock->call_history().front().prompt;
  const bool prompt_injected =
      first_prompt.find("\"subgraph_depth_left\"") != std::string::npos &&
      first_prompt.find("\"input_schema\"") != std::string::npos &&
      first_prompt.find("\"calculate\"") != std::string::npos;

  std::cout << "[INFO] tool_call: calculate(2+3) -> sum.result=5.0=" << (sum_ok ? "yes" : "no")
            << ", calculate(2*3) -> product.result=6.0=" << (product_ok ? "yes" : "no") << "\n";
  std::cout << "[INFO] output_keys: generated_path='/dynamic/d1' (string)="
            << (generated_path_is_string ? "yes" : "no")
            << ", next_path='/dynamic/d2' (string)=" << (next_path_is_string ? "yes" : "no")
            << ", dynamic_nodes=" << dyn_paths.size() << "\n";
  std::cout << "[INFO] prompt_injection: available_tools(schema)+remaining_budget="
            << (prompt_injected ? "yes" : "no") << "\n";

  return (r.success && hop1 && hop2 && sum_ok && product_ok && generated_path_is_string &&
          next_path_is_string && dynamic_nodes && prompt_injected)
             ? 0
             : 1;
}

// 场景 2：max_subgraph_depth 耗尽 ⇒ 优雅收尾（success + terminated_by_budget），
// 而不是硬失败（dsl-generator-loop-hardening D3）。
const char* kBudgetCappedDsl = R"(### AgenticDSL `/__meta__`
```yaml
# --- BEGIN AgenticDSL ---
execution_budget:
  max_nodes: 30
  max_llm_calls: 8
  max_subgraph_depth: 1
# --- END AgenticDSL ---
```

### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - id: start
    type: start
    next: ["/main/gen"]
  - id: gen
    type: generate_subgraph
    prompt_template: "next"
    output_keys: ["generated_path"]
# --- END AgenticDSL ---
```
)";

int run_budget_demo() {
  auto engine = agenticdsl::DSLEngine::from_markdown(kBudgetCappedDsl);
  if (!engine) {
    std::cerr << "[ERROR] DSLEngine::from_markdown returned null\n";
    return 1;
  }
  auto* mock = get_mock(engine->get_llm_provider());
  if (!mock) {
    std::cerr << "[ERROR] engine is not using MockLLMProvider\n";
    return 1;
  }

  // 模型一直生成自繁殖图 ⇒ 深度预算先耗尽。固定响应用同一张图即可（不会重复注册：
  // 第 2 次生成在消费预算时就被拦下，没进 parser/callback）。
  mock->set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "again", output_keys: ["p"]}
)"));

  auto r = engine->run();

  std::cout << "[INFO] budget demo: success=" << (r.success ? "true" : "false")
            << " terminated_by_budget=" << (r.terminated_by_budget ? "true" : "false")
            << " message=" << r.message << "\n";

  return (r.success && r.terminated_by_budget) ? 0 : 1;
}

// ── --real-llm 模式：真实 provider 选择（规则与 tests/test_helpers/real_llm_env.h 对齐）──
// 例子里不 include tests 的 Catch helper（带 Catch2 依赖）⇒ 这里自带一个精简解析：
//   HYDRAFORGE_REAL_LLM_PROVIDER = deepseek | minimax | minimax-cn | opencode-go | qwen
//   隐式链：DEEPSEEK_API_KEY > MINIMAX_API_KEY（qwen / opencode-go 必须显式）。
struct EnvProviderCfg {
  std::string provider_label;  // 选择名（日志用）
  std::string backend;         // LLMConfig.provider（保留后端名：openai/minimax/deepseek/qwen）
  std::string model;
  std::string api_url;
  std::string api_endpoint;
  std::string api_key;
  std::vector<std::pair<std::string, std::string>> custom_headers;
};

std::string env_or_empty(const char* name) {
  const char* v = std::getenv(name);
  return (v && v[0] != '\0') ? std::string(v) : std::string();
}

bool resolve_env_provider(EnvProviderCfg& out, std::string& err) {
  auto lower = [](std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
      return static_cast<char>(std::tolower(c));
    });
    return s;
  };
  const std::string want = lower(env_or_empty("HYDRAFORGE_REAL_LLM_PROVIDER"));
  std::string label = want;
  std::string key;
  if (!want.empty()) {
    if (want == "deepseek") {
      key = env_or_empty("DEEPSEEK_API_KEY");
    } else if (want == "minimax" || want == "minimax-cn") {
      key = env_or_empty("MINIMAX_API_KEY");
    } else if (want == "opencode-go") {
      key = env_or_empty("OPENCODE_GO_KEY");
    } else if (want == "qwen") {
      key = env_or_empty("DASHSCOPE_API_KEY");
    } else {
      err = "unknown HYDRAFORGE_REAL_LLM_PROVIDER='" + want +
            "' (valid: deepseek | minimax | minimax-cn | opencode-go | qwen)";
      return false;
    }
    if (key.empty()) {
      err = "HYDRAFORGE_REAL_LLM_PROVIDER=" + want + " requires its API key env var to be set";
      return false;
    }
  } else {
    if (!env_or_empty("DEEPSEEK_API_KEY").empty()) {
      label = "deepseek";
      key = env_or_empty("DEEPSEEK_API_KEY");
    } else if (!env_or_empty("MINIMAX_API_KEY").empty()) {
      label = "minimax";
      key = env_or_empty("MINIMAX_API_KEY");
    } else {
      err = "real LLM env required: set DEEPSEEK_API_KEY or MINIMAX_API_KEY, or set "
            "HYDRAFORGE_REAL_LLM_PROVIDER=minimax-cn|opencode-go|qwen with its key env var";
      return false;
    }
  }

  out.provider_label = label;
  out.api_key = key;
  if (label == "opencode-go") {
    // 对齐 ~/.config/opencode/opencode.jsonc 的 opencode-go provider：
    // baseURL https://opencode.ai/inference/go/openai/v1，模型 deepseek-v4.1-flash。
    // 网关硬要求：x-opencode-session + 非默认 User-Agent（缺失 ⇒ 400/403）。
    out.backend = "openai";
    out.model = "deepseek-v4.1-flash";
    out.api_url = "https://opencode.ai";
    out.api_endpoint = "/inference/go/openai/v1/chat/completions";
    out.custom_headers = {
        {"x-opencode-session", "hydraforge-meta-loop-" + std::to_string(::getpid())},
        {"User-Agent", "opencode/1.0"},
    };
  } else if (label == "minimax" || label == "minimax-cn") {
    // 对齐 minimax-cn-openai（OpenAI 兼容端点）：https://api.minimaxi.com/v1
    out.backend = "minimax";
    out.model = "MiniMax-M3.1-Flash";
    out.api_url = "https://api.minimaxi.com";
    out.api_endpoint = "/v1/chat/completions";
  } else if (label == "qwen") {
    out.backend = "qwen";
    out.model = "qwen-plus";
    out.api_url = "https://dashscope.aliyuncs.com";
    out.api_endpoint = "/compatible-mode/v1/chat/completions";
  } else {
    out.backend = "deepseek";
    out.model = "deepseek-chat";
    out.api_url = "https://api.deepseek.com";
    out.api_endpoint = "/chat/completions";
  }
  return true;
}

// 场景 3（--real-llm）：真实 provider + 同一份 meta_loop.agent.md。
// 模型自己写 /dynamic/llm_step 图（含 tool_call calculate）；断言工具调用真的发生。
int run_real_llm_demo(const std::string& dsl_path) {
  EnvProviderCfg p;
  std::string err;
  if (!resolve_env_provider(p, err)) {
    std::cerr << "[ERROR] " << err << "\n";
    return 1;
  }
  std::cout << "[INFO] real llm demo: provider=" << p.provider_label << " model=" << p.model
            << "\n";

  auto engine = agenticdsl::DSLEngine::from_file(dsl_path);
  if (!engine) {
    std::cerr << "[ERROR] DSLEngine::from_file returned null: " << dsl_path << "\n";
    return 1;
  }
  register_typed_calculate(*engine);

  agenticdsl::LLMConfig llm_cfg;
  llm_cfg.provider = p.backend;
  llm_cfg.model = p.model;
  llm_cfg.api_url = p.api_url;
  llm_cfg.api_endpoint = p.api_endpoint;
  llm_cfg.api_key = p.api_key;
  llm_cfg.custom_headers = p.custom_headers;
  agenticdsl::LLMProviderFactory factory;
  engine->set_llm_provider(factory.create(llm_cfg));

  agenticdsl::Context ctx;
  ctx["task"] =
      std::string("emit a minimal subgraph that calls calculate(a=2, b=3, op=+) and sets "
                  "llm_generated=yes");

  auto r = engine->run(ctx);
  const auto dyn_paths = dynamic_trace_paths(*engine);

  std::cout << "[INFO] real llm demo: success=" << (r.success ? "true" : "false")
            << " message=" << r.message << "\n";
  for (const auto& path : dyn_paths) std::cout << "  [TRACE] " << path << "\n";

  // 工具调用发生的最硬证据：calculate 的 output key `sum` 在上下文里且 result == 5
  // （assign 节点算不出 5；只有 tool_call 真的执行了才会写出 sum）。
  const bool tool_call_happened = r.final_context.contains("sum") &&
                                  r.final_context["sum"].value("result", 0.0) == 5.0;
  const bool generated_yes = r.final_context.value("llm_generated", "") == "yes";
  const bool generated_path_ok =
      r.final_context.contains("generated_path") &&
      r.final_context["generated_path"].is_string() &&
      r.final_context["generated_path"].get<std::string>().rfind("/dynamic/", 0) == 0;

  std::cout << "[INFO] real llm demo: tool_call_happened=" << (tool_call_happened ? "yes" : "no")
            << " (sum.result==5.0), llm_generated=" << (generated_yes ? "yes" : "no")
            << ", generated_path_ok=" << (generated_path_ok ? "yes" : "no")
            << ", dynamic_nodes=" << dyn_paths.size() << "\n";

  return (r.success && tool_call_happened && generated_yes && generated_path_ok) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  bool real_llm = false;
  std::string dsl_path = "meta_loop.agent.md";
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--real-llm") {
      real_llm = true;
    } else {
      dsl_path = arg;
    }
  }

  try {
    if (real_llm) {
      std::cout << "[INFO] meta_loop: real LLM mode\n";
      const int rc = run_real_llm_demo(dsl_path);
      std::cout << "[SUMMARY] meta_loop real_llm " << (rc == 0 ? "PASS" : "FAIL") << "\n";
      return rc;
    }

    std::cout << "[INFO] meta_loop: MockLLMProvider mode (no model weights required)\n";
    const int gen_rc = run_generation_demo(dsl_path);
    const int budget_rc = run_budget_demo();
    const bool ok = (gen_rc == 0) && (budget_rc == 0);
    std::cout << "[SUMMARY] meta_loop " << (ok ? "PASS" : "FAIL")
              << " generation_demo=" << (gen_rc == 0 ? "ok" : "fail")
              << " budget_demo=" << (budget_rc == 0 ? "ok" : "fail") << "\n";
    return ok ? 0 : 1;
  } catch (const std::exception& e) {
    std::cerr << "[FATAL] " << e.what() << "\n";
    return 1;
  }
}
