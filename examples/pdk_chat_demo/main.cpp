// main.cpp - PDK Chat Demo 入口
// 关联: docs/examples/pdk_chat_demo/DESIGN.md
//      docs/adr/adr-0052 ~ adr-0065

#include <cctype>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <sstream>
#include <unistd.h>

#include <nlohmann/json.hpp>

#include <agenticdsl/pdk/chat_session.h>
#include "cli_args_parser.h"
#include "dsl_validator.h"
#include "event_handler.h"
#include "json_event_handler.h"   // Pi #66：`--mode json` 的协议输出
#include "rpc_handler.h"          // Pi #67/#68：`--mode rpc` 的命令面

#include <common/io/stderr_logger.h>
#include <common/io/stdin_input_source.h>

// HydraForge AgenticOS 核心
#include <core/engine.h>
#include <agenticdsl/types/layered_context.h>
#include <core/types/tool_result.h>
#include <core/types/budget.h>
#include <common/llm/llm_types.h>
#include <common/llm/turn_provider_adapter.h>   // harness turn 体的 provider 适配 (ADR-0090 §二.4)
#include <common/tools/tool_exposure_policy_file.h>  // 1.4b2: 暴露度策略文件
#include <common/llm/mock_provider.h>
#include <common/llm/llm_config.h>
#include <common/llm/llm_provider_factory.h>
#include <agenticdsl/contract/iinteraction_bus.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/contract/itool_registry.h>
#include <agenticdsl/contract/event_builder.h>
#include <agenticdsl/plugin/plugin_loader.h>
#include <modules/budget/budget_controller.h>

#include <agenticdsl/skill/skill_interpreter.h>

#include <core/session_manager.h>

// adr-0070: DECLARE_COMMAND 治理路径 (L4 用户输入层入口, 区别于 L2 Tool)
#include <common/tools/command_registry.h>
#include <pdk/chat_session/src/request_assembly.h>  // Pi #12：prompt 模板发现
#include <common/tools/coordinator_backend.h>
#include <common/tools/tool_coordinator.h>
#include <common/tools/tool_hook_registry.h>   // ADR-0069 §8.1：宿主拥有 hook registry
#include <common/extensions/extension_registry.h>  // Pi #53：宿主拥有扩展注册对象
#include <common/mcp/mcp_config.h>  // Phase 4.1 T6.1：宿主拥有 MCP 客户端（~/.hydraforge/mcp.json）
#include <common/mcp/mcp_manager.h>
#include <core/extension_state_store.h>  // Pi #55：扩展自定义状态（会话 entry 层）
#include <common/tools/hook_wiring.h>         // 装配自检（两种治理倒置）
#include <common/policy/agent_mode_policy.h>
#include "commands/command_globals.h"
#include "commands/help_command.h"
#include "commands/compact_command.h"
#include "commands/model_command.h"
#include "commands/tree_command.h"
#include "commands/fork_command.h"
#include "commands/branch_command.h"
#include "commands/clone_command.h"
#include "commands/cancel_command.h"
#include <agenticdsl/pdk/cancellation_globals.h>
#include "tools/session_fork.h"
#include "tools/session_branch.h"
#include "tools/session_clone.h"
#include "tools/tool_model_router.h"
#include "common/llm/routing_provider.h"  // Phase 4.2 / #47: make_routing_wrapper
#include "common/trust/project_trust.h"   // Pi 4.3 / #60 #61: 项目信任判定
#include "common/policy/approval_transport.h"  // Pi 4.3 / ADR-0092 D4: 审批 transport
#include "console_approval.h"                    // Pi 4.3: /dev/tty 独立通道
#include "agenticdsl/contract/model_catalog.h"  // builtin_virtual_models()

#include <fstream>
#include <optional>
#include <iterator>
#include <sstream>

namespace fs = std::filesystem;

namespace {

hydraforge::PluginLoader* g_loader = nullptr;
agenticdsl::IInteractionBus* g_bus = nullptr;

// Async-signal-safe shutdown flag. Set by signal_handler, observed by main loop.
// MUST be initialized before std::signal() is called at line 462-463.
std::atomic<bool> g_shutdown_requested{false};
// Pi #69 有序关闭：第一次信号 = 优雅退出；第二次信号 = 立即退出（`_Exit` 是
// async-signal-safe 的，不走析构 —— 用户已经在催了，就别再管 plugin 卸载顺序）。
volatile std::sig_atomic_t g_signal_count = 0;

void unload_all_plugins(hydraforge::PluginLoader& loader) {
    for (const auto& info : loader.list_loaded()) {
        loader.unload_plugin(std::string(info.name));
    }
}

void signal_handler(int /*sig*/) {
    // 仅设置 shutdown flag，触发由 main 线程在循环观察点执行。
    // 禁止调用 unload_all_plugins() / std::exit() —— 任何非 async-signal-safe
    // 操作都会绕过 engine.h:199-205 的成员析构顺序保证（plugin_loader_ 先于
    // tool_registry_ 声明 → 反向析构时 tool_registry_ 先析构 → ToolRegistry
    // 隐式析构 std::function 回调目标时 plugin .so 已被 dlclose() → SIGSEGV）。
    // 审计依据：docs/audits/2026-08-08-chat-async-io-steering-pre-approval.md
    if (++g_signal_count >= 2) {
        std::_Exit(130);
    }
    g_shutdown_requested.store(true, std::memory_order_release);
}

/// Pi #65/#66/#67：非交互模式的一次性 / 逐行 / RPC 执行。
///
/// - `print`：把 positional（或整个 stdin）当成**一条** prompt；stdout 只输出最终 assistant 文本；
/// - `json`：逐行读 stdin（一行一轮），stdout 只输出协议 JSONL（见 `JsonEventHandler`）；
/// - `rpc`：逐行读 stdin（每行一个 JSON 请求），stdout 只输出协议 JSONL（见 `RpcHandler`）。
///
/// 三种模式共用同一个 `ChatSession` / 事件总线 —— 接口只是「怎么喂输入、怎么出结果」的差异。
/// @return 进程退出码（0 成功 / 1 运行失败 / 2 用法错误）
int run_non_interactive(const std::string& mode, const pdk_chat_demo::CliOptions& cli,
                        hydraforge::pdk::ChatSession& session,
                        const std::shared_ptr<agenticdsl::IInteractionBus>& bus,
                        std::ostream* out, const std::string& provider,
                        const std::string& model,
                        const std::vector<pdk_chat_demo::RpcModel>& rpc_models) {
    if (mode == "print") {
        std::string prompt;
        for (const auto& part : cli.positional) {
            if (!prompt.empty()) prompt.push_back(' ');
            prompt += part;
        }
        if (prompt.empty()) {
            std::ostringstream oss;
            oss << std::cin.rdbuf();
            prompt = oss.str();
            // `echo "x" | demo -p` 的 prompt 不该带尾随换行
            while (!prompt.empty() && (prompt.back() == '\n' || prompt.back() == '\r')) {
                prompt.pop_back();
            }
        }
        if (prompt.empty()) {
            std::cerr << "[main] --print requires a prompt (positional argument or stdin)"
                      << std::endl;
            return 2;
        }
        const auto result = session.chat(prompt);
        if (!result.success) {
            std::cerr << "[main] " << result.error_message << std::endl;
            return 1;
        }
        (*out) << result.response << '\n';
        out->flush();
        return 0;
    }

    // rpc（Pi #67/#68）：stdin 命令 + stdout 响应/事件；`id` 原样回显。
    if (mode == "rpc") {
        pdk_chat_demo::RpcHandler rpc(
            session, bus, out,
            [] { return g_shutdown_requested.load(std::memory_order_acquire); },
            rpc_models, model);
        const int rc = rpc.run(std::cin);
        bus->wait_for_drain();
        return rc;
    }

    // json
    pdk_chat_demo::JsonEventHandler json(bus, out);
    json.emit_session_header(session.session_id(), provider, model,
                             std::filesystem::current_path().string());
    int exit_code = 0;
    std::string line;
    while (std::getline(std::cin, line)) {
        if (g_shutdown_requested.load(std::memory_order_acquire)) break;
        if (line.empty()) continue;
        json.emit_input(line);
        const auto result = session.chat(line);
        // 总线是**异步**派发的：不排空就写 `result`，会让 `message_update` 排到它后面
        // （消费方按顺序解析就会拿到「结果先于增量」）。`wait_for_drain` 是 ADR-0068 的
        // 既定契约（Pattern #9），这里用它保证「一轮的事件全部落地后才写结果行」。
        bus->wait_for_drain();
        json.emit_result(result.success, result.response, result.total_steps,
                         result.total_tokens, result.cost_usd, result.error_message);
        if (!result.success) exit_code = 1;
    }
    const bool by_signal = g_shutdown_requested.load(std::memory_order_acquire);
    bus->wait_for_drain();
    json.emit_shutdown(by_signal ? "signal" : "eof", exit_code);
    return exit_code;
}

struct StartupCleanupGuard {
    std::unique_ptr<agenticdsl::DSLEngine>* engine = nullptr;
    hydraforge::PluginLoader* loader = nullptr;
    bool active = true;

    void reset_engine() {
        if (!active || engine == nullptr || loader == nullptr) return;
        engine->reset();
        unload_all_plugins(*loader);
        active = false;
    }

    ~StartupCleanupGuard() {
        if (!active || engine == nullptr || loader == nullptr) return;
        engine->reset();
        unload_all_plugins(*loader);
    }
};

}  // namespace

/// 逗号分隔列表 → 去空白项（空项忽略）。
std::vector<std::string> split_csv(const std::string& text) {
  std::vector<std::string> out;
  std::string current;
  for (const char c : text) {
    if (c == ',') {
      if (!current.empty()) out.push_back(current);
      current.clear();
    } else if (!std::isspace(static_cast<unsigned char>(c))) {
      current.push_back(c);
    }
  }
  if (!current.empty()) out.push_back(current);
  return out;
}

int main(int argc, char* argv[]) {
    // === SkillInterpreter 子进程早期分支（在 DSLEngine 初始化之前） ===
    if (argc > 1 && std::string(argv[1]) == "--skill-child") {
        return agenticdsl::skill_child_main(argc, argv);
    }

    const auto cli = pdk_chat_demo::parse_cli_args(argc, argv);
    if (!cli.ok) { std::cerr << "[main] " << cli.error << std::endl; return 2; }
    if (cli.show_help) { std::cout << cli.help << std::endl; return 0; }
    const auto& cli_options = cli.options;
    // Pi #65/#66：输出模式（`--mode` > `--print` > stdin 是否 TTY；非 TTY 自动降级到 print）。
    // 三种模式共用同一个 ChatSession / 事件总线 —— 不是三套实现。
    const std::string mode =
        pdk_chat_demo::resolve_cli_mode(cli_options, ::isatty(STDIN_FILENO) != 0);
    const bool interactive_mode = (mode == "interactive");
    // print / json 模式下 stdout **只放协议**：诊断全部走 stderr。
    // `proto_out` 持有**原始** stdout 的 buffer，`std::cout` 被重定向到 stderr。
    std::ostream proto_out(std::cout.rdbuf());
    if (!interactive_mode) std::cout.rdbuf(std::cerr.rdbuf());
    const bool mock_mode = cli_options.mock;
    const std::string& session_id_to_load = cli_options.session_id;

    // ============================================================
    // Mock-mode hard rejection（spec Requirement: Mock-mode hard rejection）
    // mock 数据会污染蒸馏训练集 — --allow-training-capture 要求真实 LLM provider
    // ============================================================
    try {
      if (cli_options.allow_training_capture && mock_mode) {
        throw std::runtime_error(
            "--allow-training-capture requires real LLM provider (not mock). "
            "Mock-generated data would pollute the distillation training set.");
      }
    } catch (const std::exception& e) {
      std::cerr << "[main] " << e.what() << std::endl;
      return 1;
    }

    // ============================================================
    // 1.5. Session 选项早期校验 — 在 engine/validation 初始化之前失败快速
    //     --fork 需要 --session 指定源 session
    //     --name 与 --session 互斥（--name 仅用于新建 session）
    // ============================================================
    if (!cli_options.fork_node_id.empty()) {
        if (cli_options.session_id.empty()) {
            std::cerr << "[main] Error: --fork " << cli_options.fork_node_id
                      << " requires --session to specify source session" << std::endl;
            std::cerr << "Use --help for usage." << std::endl;
            return 1;
        }
        // fork_node_id 存在性在 SessionManager open 后检查（见后续逻辑）
    }
    if (!cli_options.session_name.empty() && !cli_options.session_id.empty()) {
        std::cerr << "[main] Error: --name cannot be used with --session (it only applies to new sessions)" << std::endl;
        std::cerr << "Use --help for usage." << std::endl;
        return 1;
    }

    // ============================================================
    // 1. 解析配置
    // ============================================================
    hydraforge::pdk::ChatConfig config;
    // 项目根（信任判定的锚点）。**必须在 main 作用域声明**：后面的插件加载要用它判
    // 「这个 .so 是不是项目级」（未信任 ⇒ 项目级 .so 不加载）。
    std::optional<fs::path> project_root;
    // Pi 4.4：项目**是否被信任**（与 `include_project_scope` **不**混用 —— 后者是
    // 「资源发现范围」的开关，语义不是「信任」）。由 4.3 的**同一次**信任决策填；
    // 4.4 的项目级 MCP 配置只读它 ⇒ 一次启动至多一次询问 / 一次落盘（design D6）。
    // ⚠️ 本变量与 `config.agent.include_project_scope` 当前**同源**（同一个决策表达式）
    //    ⇒ **改一处必须改另一处**；但语义不同（"信任" vs "资源发现范围"）⇒ 不共用一个变量。
    bool project_trusted = false;
    try {
        config = hydraforge::pdk::ChatConfig::from_json("config.json");
        if (!cli_options.provider.empty()) config.agent.provider = cli_options.provider;
        config.validate();
        if (mock_mode) {
            config.override_provider("mock", "test");
            std::cout << "[main] Mock mode: provider=mock, model=test" << std::endl;
        } else {
            std::cout << "[main] Live mode: provider=" << config.agent.provider
                      << ", model=" << config.agent.model << std::endl;
        }
        if (!cli_options.system_prompt.empty() || !cli_options.append_system_prompt.empty()) {
            config.override_system_prompt(cli_options.system_prompt,
                                           cli_options.append_system_prompt);
            std::cout << "[main] System prompt overridden (len="
                      << config.agent.system_prompt.size() << ")" << std::endl;
        }
        // Phase 2.1（Pi #9）：CLI 侧**默认**读上下文文件（AGENTS.md 族 + SYSTEM.md / APPEND_SYSTEM.md）；
        // 库侧 `AgentConfig::load_context_files` 默认 false（fail-safe：库不该在用户不知情时读文件）。
        config.agent.load_context_files = !cli_options.no_context_files;

        // === Pi 4.3 / #60 #61：项目信任判定（ADR-0092 之后）===
        // 判定顺序：CLI 显式 → 已存决策（$HOME/.hydraforge/trust.json）→ 交互询问
        //           （不可交互 ⇒ **不信任**，不挂起）。
        // ⚠️ 决策**不从项目内文件读** —— 那是被审对象自带通行证（design D4 硬约束 2）。
        // `project_root` 已在 main 作用域声明（见「1. 解析配置」）——
        // 后面的**插件加载**要用它判"这个 .so 是不是项目级"（未信任 ⇒ 不加载）。
        {
            // ⚠️ `--trust` 的**字面量校验先于**项目根探测：
            // 否则在无 `.git` 的目录里给非法值会被"顺手忽略"（两种处置口径）。
            std::optional<agenticdsl::trust::Decision> cli_decision;
            if (cli_options.trust == "trusted") {
                cli_decision = agenticdsl::trust::Decision::kTrusted;
            } else if (cli_options.trust == "untrusted") {
                cli_decision = agenticdsl::trust::Decision::kUntrusted;
            } else if (!cli_options.trust.empty()) {
                // ⚠️ 非法字面量 ⇒ **fail-fast**，不静默当成"没给"。
                // 静默忽略会让用户以为 `--trust yes` 生效了，实际走了默认不信任
                // （或反之）—— 那是"以为生效"与"实际没生效"不一致，本仓一贯穿 fail-fast。
                std::cerr << "[main] Error: --trust '" << cli_options.trust
                          << "' is not one of trusted|untrusted" << std::endl;
                return 1;
            }

            const fs::path trust_work_dir =
                config.agent.context_work_dir.empty() ? fs::current_path()
                                                      : fs::path(config.agent.context_work_dir);
            project_root = agenticdsl::trust::find_project_root(trust_work_dir);
            if (!project_root.has_value()) {
                // 无 .git ⇒ 失败即不信任（但项目级资源目录本来也不存在，行为等价）
                config.agent.include_project_scope = false;
                std::cerr << "[main] NOTE: no .git found above " << trust_work_dir.string()
                          << "; project-level skills/prompts/plugins are NOT loaded."
                          << std::endl;
                // ⚠️ `--trust trusted` 在这里**不可能生效**（没有项目可信任）⇒ 必须说出来。
                // 静默忽略正是本 change 反复要消除的"以为生效其实没生效"。
                if (cli_decision == agenticdsl::trust::Decision::kTrusted) {
                    std::cerr << "[main] WARNING: --trust trusted has NO EFFECT here — "
                                 "no project root (no .git) was found."
                              << std::endl;
                }
            } else {
                const bool interactive = ::isatty(STDIN_FILENO) != 0;
                // 用局部变量记录"用户**真的答复过**"：询问回调返回 nullopt
                // （/dev/tty 打不开 / 读失败）不是用户决策 ⇒ **不得持久化**
                // （否则一次 transport 故障会变成永久的 untrusted，用户失去再确认机会）。
                bool user_answered = false;
                const auto decision = agenticdsl::trust::resolve_project_trust(
                    *project_root, cli_decision, interactive,
                    [&user_answered](const fs::path& root)
                        -> std::optional<agenticdsl::trust::Decision> {
                        // 交互询问：**走 stderr + 独立读 /dev/tty**，不碰已被输入源占用的 stdin。
                        std::cerr << "[main] Trust this project? " << root.string()
                                  << "\n  [y] trust  [N] do not trust: " << std::flush;
                        std::ifstream tty("/dev/tty");
                        if (!tty) return std::nullopt;  // 拿不到答复（不是"用户说 N"）
                        std::string answer;
                        if (!std::getline(tty, answer)) return std::nullopt;  // 同上
                        user_answered = true;
                        return (!answer.empty() && (answer[0] == 'y' || answer[0] == 'Y'))
                                   ? agenticdsl::trust::Decision::kTrusted
                                   : agenticdsl::trust::Decision::kUntrusted;
                    });
                config.agent.include_project_scope =
                    (decision == agenticdsl::trust::Decision::kTrusted);
                // Pi 4.4：把**同一次**决策的结果带给后面的 MCP 装配段
                // ⇒ 不重跑 resolve_project_trust（否则用户被问两次）。
                project_trusted = (decision == agenticdsl::trust::Decision::kTrusted);
                if (!config.agent.include_project_scope) {
                    std::cerr << "[main] NOTE: project " << project_root->string()
                              << " is NOT trusted; project-level skills/prompts/plugins "
                                 "are NOT loaded (AGENTS.md is still read — it is basic input)."
                              << std::endl;
                }
                // 持久化只发生在**用户显式决策**时（CLI 或**真的答了**的交互），不自动写。
                if (cli_decision.has_value() || user_answered) {
                    agenticdsl::trust::save_decision(*project_root, decision);
                }
            }
        }
        // Pi #56：资源发现目录可扩展 —— 用户只要 export HYDRAFORGE_RESOURCE_DIRS=...
        // 就让新目录里的 prompts / skills 被扫描（**不改代码**）。
        config.agent.resource_roots = hydraforge::pdk::resource_roots_from_env();
        // 1.4b2：工具暴露度策略（$HOME/.hydraforge/tools.json）+ CLI 覆盖
        //   --tools    : 白名单（逗号分隔）覆盖 config.json 的 agent.tools
        //   --no-tools : 排除名单（逗号分隔，名字或 * 前缀）⇒ 视同 hidden
        // 策略文件非法 ⇒ **fail-fast**（不静默忽略：用户显式写的策略若没生效会误导）。
        {
            const std::string policy_path = agenticdsl::default_tool_exposure_policy_path();
            const auto loaded = agenticdsl::load_tool_exposure_policy_file(policy_path);
            if (!loaded.ok) {
                std::cerr << "[main] Invalid tool exposure policy: " << loaded.error
                          << std::endl;
                return 1;
            }
            auto policy = std::make_shared<agenticdsl::ToolExposurePolicy>(loaded.policy);
            if (!cli_options.no_tools.empty()) {
                for (const auto& item : split_csv(cli_options.no_tools)) {
                    policy->excludes.push_back(item);
                }
            }
            if (!cli_options.tools.empty()) {
                config.agent.tools = split_csv(cli_options.tools);
            }
            config.agent.exposure_policy = policy;
            if (loaded.file_exists || !cli_options.no_tools.empty() || !cli_options.tools.empty()) {
                std::cout << "[main] Tool exposure policy: "
                          << policy->exposure_rules.size() << " rule(s), "
                          << policy->excludes.size() << " exclusion(s)"
                          << (loaded.file_exists ? " (from " + policy_path + ")" : " (cli only)")
                          << std::endl;
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "[main] Failed to load config: " << e.what() << std::endl;
        return 1;
    }

    // ============================================================
    // 2. 初始化 AgenticOS (Option 2: 使用 engine 内部 ToolRegistry)
    // ============================================================
    auto engine = std::make_unique<agenticdsl::DSLEngine>(
        std::vector<agenticdsl::ParsedGraph>{});
    StartupCleanupGuard guard;
    guard.engine = &engine;
    guard.active = false;  // 初始化为 false，在 engine 完全就绪后开启
    auto bus = std::make_shared<agenticdsl::InMemoryBus>();

    // 使用 ExecutionBudget 配置预算
    agenticdsl::ExecutionBudget budget_cfg;
    budget_cfg.max_llm_calls = static_cast<int>(config.agent.budget_limit_usd * 1000);
    budget_cfg.max_duration_sec = config.agent.timeout_ms / 1000;
    engine->get_budget_controller().set_budget(std::move(budget_cfg));

    engine->set_interaction_bus(bus);
    g_bus = bus.get();

    // ============================================================
    // 3. 加载所有 Plugin
    // ============================================================

    static constexpr std::string_view kPluginPathPrefix = "/pdk/";
    {
        std::string plugin_root;
        for (const auto& plugin_cfg : config.plugins) {
            if (plugin_cfg.type == "so") {
                auto pos = plugin_cfg.path.find(kPluginPathPrefix);
                if (pos != std::string::npos) {
                    plugin_root = plugin_cfg.path.substr(0, pos + kPluginPathPrefix.size());
                    break;
                }
            }
        }
        if (!plugin_root.empty()) {
            setenv("HYDRAFORGE_PLUGIN_PATH", plugin_root.c_str(), 1);
            std::cout << "[main] HYDRAFORGE_PLUGIN_PATH=" << plugin_root << std::endl;
        }
    }

    hydraforge::PluginLoader loader;
    g_loader = &loader;
    guard.loader = &loader;
    // Pi 4.3 / #60：库侧**自动发现**的项目级目录（`./plugins/`）受同一个信任判定控制。
    // ⚠️ 这只影响 `get_search_paths()`（自动发现）；demo 实际加载走 `config.plugins[]`
    //    的显式路径 ⇒ 那条路在下面的循环里**单独**门控（`is_path_within_project`）。
    loader.set_include_project_scope(config.agent.include_project_scope);
    // ADR-0069 §8.1：hook registry 由宿主拥有（不是 loader、不是进程级单例）。
    // 同一个实例注入 loader（转发给插件）+ 每一个 ToolCoordinator（chat 后端 / engine）。
    // ⚠️ 声明在 loader **之后** ⇒ 先于 loader 析构（hook 是插件 .so 内的函数指针，
    //    必须在 dlclose 前销毁可调用体）。注入发生在插件加载之前。
    auto host_hook_registry = std::make_unique<agenticdsl::ToolHookRegistry>();
    loader.set_hook_registry(host_hook_registry.get());
    // Pi #53：扩展注册对象同样由**宿主**拥有（ADR-0069 §8.1 的归属规则对全部扩展面生效）。
    // 同一个实例注入 loader（转发给插件的 `pdk_register_extension`）+ chat 会话（派发点）。
    // ⚠️ 声明在 loader **之后** ⇒ 先于 loader 析构（扩展 handler 是插件 .so 内的可调用体）。
    auto host_extension_registry = std::make_unique<agenticdsl::ExtensionRegistry>();
    loader.set_extension_registry(host_extension_registry.get());
    // Pi #52：统一注册面 ⇒ 插件经**同一个对象**注册工具 / 命令 / provider。
    // 工具注册表在插件加载时已就绪；**命令注册表也必须提前就绪**（插件在加载期注册命令）
    // ⇒ 提前构造（coordinator 晚些再注入，见 `set_coordinator`）。
    agenticdsl::CommandRegistry command_registry;
    host_extension_registry->set_tool_registry(&engine->get_tool_registry());
    host_extension_registry->set_command_registry(&command_registry);

    for (const auto& plugin_cfg : config.plugins) {
        if (plugin_cfg.type == "so") {
            // === Pi 4.3 / #60：**项目级** `.so` 受项目信任门控 ===
            // demo 的插件来自 `config.json` 的 `plugins[]`（显式路径），不走
            // `get_search_paths()` 的自动发现 ⇒ `set_include_project_scope` 管不到这里。
            // 未信任时，**落在 `<root>/plugins/` 之内**的插件条目不加载（与 skills/prompts
            // 同一条门控：clone 一个仓库不该让它的 `.so` 直接进宿主进程）。
            //
            // 门控范围（关键）= **`<root>/plugins/`**，不是整个项目根：
            //   构建树（`build-*/pdk/**.so`）也在仓库里，但它**不是项目资源**，是开发产物
            //   ⇒ 把范围读成"项目根之内"会让本仓自己的 demo 在未信任时丢掉全部 PDK 插件
            //   （实测：`loop/run` 消失，demo 退 1）。
            // 指向 `<root>/plugins/` **之外**的显式路径不受此门控 —— 那由插件加载器的
            // 路径白名单/黑名单把关（见 `src/modules/plugin/plugin_loader.cpp`）。
            const fs::path project_plugins_dir = project_root.has_value()
                                                     ? (*project_root / "plugins")
                                                     : fs::path{};
            if (!config.agent.include_project_scope && !project_plugins_dir.empty() &&
                agenticdsl::trust::is_path_within_project(plugin_cfg.path, project_plugins_dir)) {
                std::cerr << "[main] NOTE: project plugin " << plugin_cfg.path
                          << " NOT loaded (project is not trusted; see --trust)" << std::endl;
                continue;
            }
            try {
                if (!fs::exists(plugin_cfg.path)) {
                    std::cerr << "[main] Plugin not found: " << plugin_cfg.path
                              << " (skipping, demo mode)" << std::endl;
                    continue;
                }
                if (!loader.load_so(plugin_cfg.path, engine->get_tool_registry())) {
                    std::cerr << "[main] FAILED to load plugin: " << plugin_cfg.id
                              << " from " << plugin_cfg.path
                              << " (see PluginLoader WARN/ERROR above)" << std::endl;
                    continue;
                }
                std::cout << "[main] Loaded plugin: " << plugin_cfg.id
                          << " from " << plugin_cfg.path << std::endl;
            } catch (const std::exception& e) {
                std::cerr << "[main] Failed to load plugin " << plugin_cfg.id
                          << ": " << e.what() << std::endl;
            }
        } else if (plugin_cfg.type == "skill") {
            // 检查文件后缀决定加载方式
            if (plugin_cfg.path.size() > 9 &&
                plugin_cfg.path.substr(plugin_cfg.path.size() - 9) == ".skill.md") {
                // 命令式 .skill.md — 使用 SkillInterpreter 真实加载
                static bool skill_interpreter_initialized = false;
                static std::unique_ptr<agenticdsl::SkillInterpreter> si;
                if (!skill_interpreter_initialized) {
                    si = std::make_unique<agenticdsl::SkillInterpreter>(
                        engine->get_tool_registry(),
                        *bus,
                        engine->get_llm_provider(),
                        nullptr);
                    skill_interpreter_initialized = true;
                }
                auto cap = agenticdsl::default_skill_capability();
                // Pi #57 / 3.2c：技能 frontmatter 的 `allowed-tools` ⇒ **执行期**的工具白名单
                // （未声明 ⇒ 保留默认白名单，**不放宽**既有沙箱；越权工具在子进程侧被拒）。
                {
                    std::ifstream skill_file(plugin_cfg.path);
                    if (skill_file) {
                        const std::string skill_content((std::istreambuf_iterator<char>(skill_file)),
                                                        std::istreambuf_iterator<char>());
                        cap = agenticdsl::skill_capability_from_frontmatter(skill_content, cap);
                    }
                }
                auto result = si->run(plugin_cfg.path, cap);
                if (result.success) {
                    std::cout << "[main] Skill executed: " << plugin_cfg.id
                              << " (output: " << result.output.dump() << ")"
                              << std::endl;
                } else {
                    std::cerr << "[main] Skill FAILED: " << plugin_cfg.id
                              << " (error=" << static_cast<int>(result.error_code)
                              << ", stderr=" << result.stderr_content << ")"
                              << std::endl;
                }
            } else {
                // 旧式 SKILL.md LLM prompt template — 保持 mock-only
                std::cout << "[main] Skill registered (mock-only, requires SkillInterpreter ADR-0055): "
                          << plugin_cfg.id << std::endl;
            }
        }
    }

    // ============================================================
    // 4. 注册 provider configs
    // ============================================================
    try {
        // provider/register handler 解析 args["args"] 为 JSON
        // 见 pdk/provider_agent/src/pdk_entry.cpp:70
        std::unordered_map<std::string, std::string> provider_map;
        provider_map["args"] = config.providers.dump();
        engine->get_tool_registry().call_tool("provider/register", provider_map);
    } catch (const std::exception& e) {
        std::cerr << "[main] provider/register failed: " << e.what() << std::endl;
    }

    // ============================================================
    // 5. 解析默认 provider → 设置 LLM
    // ============================================================
    std::unique_ptr<agenticdsl::ILLMProvider> llm_provider;

    if (mock_mode) {
        // 直接使用 MockLLMProvider
        llm_provider = std::make_unique<agenticdsl::MockLLMProvider>();
        std::cout << "[main] Using MockLLMProvider" << std::endl;
        // ── mock fixture 注入（2026-12-15）──
        // 用途：**跨输出模式等价守卫**（objective §6.2 P2 门禁「--print 与 --mode json
        // 跑同一任务产出等价结果」）需要一个**确定性且可区分**的响应 ⇒ 默认空 mock 不够
        // （空响应 ⇒ 文本与工具序列都为空 ⇒ 任何实现都能「通过」⇒ 恒绿断言）。
        // 环境变量 `HYDRAFORGE_DEMO_MOCK_RESPONSE` = JSON：
        //   {"text":"...","tool_calls":[{"id":"c1","name":"<tool>","arguments":"{...}"}]}
        //   或 `{"error":"msg"}` / `{"error":{"code":"server_error","message":"msg"}}`
        //   （provider 错误注入 ⇒ `MockLLMProvider::set_simulate_error`，后续 generate 全失败）
        // ⚠️ 仅 `--mock` 模式生效；解析失败 ⇒ 响亮报错并退出（不静默回退到空响应）。
        if (const char* fixture = std::getenv("HYDRAFORGE_DEMO_MOCK_RESPONSE"); fixture && *fixture) {
            try {
                nlohmann::json j = nlohmann::json::parse(fixture);
                // 接受**对象**（一条响应）或**数组**（按顺序入队多条 ⇒ 多 turn 场景）
                nlohmann::json list = j.is_array() ? j : nlohmann::json::array({j});
                if (list.empty()) {
                    throw std::runtime_error("fixture array is empty");
                }
                auto* mock = dynamic_cast<agenticdsl::MockLLMProvider*>(llm_provider.get());
                for (const auto& item : list) {
                    if (item.contains("error")) {
                        // provider 错误注入项（`--print` 错误退出码 AC 的守卫用）。
                        const auto& err = item.at("error");
                        std::string message = "mock provider error";
                        std::string code_name = "server_error";
                        if (err.is_string()) {
                            message = err.get<std::string>();
                        } else if (err.is_object()) {
                            message = err.value("message", message);
                            code_name = err.value("code", code_name);
                        }
                        auto code = agenticdsl::LLMError::Code::ServerError;
                        if (code_name == "network_error") code = agenticdsl::LLMError::Code::NetworkError;
                        else if (code_name == "rate_limited") code = agenticdsl::LLMError::Code::RateLimited;
                        else if (code_name == "authentication_error") code = agenticdsl::LLMError::Code::AuthenticationError;
                        else if (code_name == "cancelled") code = agenticdsl::LLMError::Code::Cancelled;
                        else if (code_name == "invalid_request") code = agenticdsl::LLMError::Code::InvalidRequest;
                        else if (code_name == "context_overflow") code = agenticdsl::LLMError::Code::ContextOverflow;
                        else if (code_name == "unknown") code = agenticdsl::LLMError::Code::Unknown;
                        mock->set_simulate_error(code, message);
                        continue;
                    }
                    agenticdsl::GenerationResult r;
                    r.text = item.value("text", std::string{});
                    if (item.contains("tool_calls")) {
                        for (const auto& tc : item.at("tool_calls")) {
                            agenticdsl::ToolCall call;
                            call.id = tc.value("id", std::string{});
                            call.name = tc.value("name", std::string{});
                            call.arguments = tc.value("arguments", std::string{});
                            r.tool_calls.push_back(std::move(call));
                        }
                    }
                    mock->enqueue_response(std::move(r));
                }
                std::cout << "[main] Mock fixture injected (HYDRAFORGE_DEMO_MOCK_RESPONSE, "
                          << list.size() << " response(s))" << std::endl;
            } catch (const std::exception& e) {
                std::cerr << "[main] invalid HYDRAFORGE_DEMO_MOCK_RESPONSE: " << e.what() << std::endl;
                return 2;
            }
        }
    } else {
        // 通过 provider/resolve 工具获取 LLMConfig
        try {
            std::unordered_map<std::string, std::string> resolve_args;
            resolve_args["provider_id"] = config.agent.provider;
            resolve_args["model_id"] = config.agent.model;
            auto llm_cfg_json = engine->get_tool_registry().call_tool("provider/resolve", resolve_args);

            // 手动构造 LLMConfig（LLMConfig::from_json 不存在）
            agenticdsl::LLMConfig llm_cfg;
            llm_cfg.provider = llm_cfg_json.value("provider", config.agent.provider);
            llm_cfg.model = llm_cfg_json.value("model", config.agent.model);
            if (llm_cfg_json.contains("api_url"))
                llm_cfg.api_url = llm_cfg_json["api_url"].get<std::string>();
            if (llm_cfg_json.contains("api_key"))
                llm_cfg.api_key = llm_cfg_json["api_key"].get<std::string>();
            // 某些 provider (如百度千帆) 使用非标准 endpoint，需手动指定
            if (llm_cfg_json.contains("api_endpoint"))
                llm_cfg.api_endpoint = llm_cfg_json["api_endpoint"].get<std::string>();

            agenticdsl::LLMProviderFactory factory;
            llm_provider = factory.create(llm_cfg);
        } catch (const std::exception& e) {
            std::cerr << "[main] LLM setup failed: " << e.what() << std::endl;
            std::cerr << "[main] Falling back to MockLLMProvider" << std::endl;
            llm_provider = std::make_unique<agenticdsl::MockLLMProvider>();
        }
    }

    // === Phase 4.2 / #47：虚拟模型路由接线 ===
    // 若宿主加载了路由策略插件（`model_router/<strategy>`），把它适配成 IModelRouter 并装到
    // engine 的**整链最外**（`set_provider_wrapper`）⇒ 构造函数与 `set_llm_provider`
    // 两个装配点都覆盖（HC-1）；虚拟模型名（`auto-chat` / `auto-fast` / `auto-mock`）
    // 也会出现在 `available_models()` 里（⇒ RPC `get_available_models` 可选）。
    // ⚠️ 经**工具**复用策略实现（不 include 插件内部头 ⇒ 不违反架构文档 §2.4 R1），
    //    见 `tools/tool_model_router.h`。
    for (const char* router_tool : {"model_router/cost", "model_router/latency",
                                    "model_router/quality"}) {
        if (!engine->get_tool_registry().has_tool(router_tool)) {
            continue;
        }
        auto router = std::make_shared<pdk_chat_demo::ToolModelRouter>(
            engine->get_tool_registry(), router_tool);
        engine->set_provider_wrapper(agenticdsl::make_routing_wrapper(
            std::move(router), agenticdsl::builtin_virtual_models()));
        std::cout << "[main] Virtual model routing enabled via " << router_tool << std::endl;
        break;
    }

    engine->set_llm_provider(std::move(llm_provider));

    if (mock_mode) {
        auto* mock = dynamic_cast<agenticdsl::MockLLMProvider*>(
            engine->get_llm_provider());
        if (mock) {
            mock->enqueue_response(
                R"({"content":"I'll write a hello world in C++ for you.","tool_calls":[]})");
            mock->enqueue_response(
                R"({"content":"Here's the C++ code:\n\n```cpp\n#include <iostream>\nint main(){ std::cout << \"Hello, World!\" << std::endl; return 0; }\n```","tool_calls":[]})");
        }
    }

    // ============================================================
    // 5.5. 传递 LLM provider 给 Loop Agent (loop-agent-dsl-execution)
    // ============================================================
    {
        auto* provider = engine->get_llm_provider();
        if (provider) {
            std::stringstream ss;
            ss << reinterpret_cast<uintptr_t>(provider);
            std::unordered_map<std::string, std::string> set_provider_args;
            set_provider_args["provider_ptr"] = ss.str();
            auto result = engine->get_tool_registry().call_tool(
                "loop/set_parent_provider", set_provider_args);
            if (result.value("success", false)) {
                std::cout << "[main] Loop Agent provider configured" << std::endl;
            }
        }
    }

        guard.active = true;  // 开启 cleanup guard（后续 early return 会正确清理）

    // ============================================================
    // 5.6. T2: DSL Schema 校验 — 加载 .agent.md → DslValidator → 失败退出
    //     Plugin 已加载完毕, registry 含全部工具; 路径与 pdk_entry.cpp 一致
    //     (lib/loop/<loop_type>.agent.md)
    //
    //     跳过条件：当前 lib/loop/*.agent.md 使用 YAML 格式，validator 仅支持
    //     Markdown bold (**key**: value) 格式 — 见 T2 follow-up:
    //     需扩展 validator 支持 YAML，或统一 .agent.md 格式。
    //     注意：T2 9 个测试 fixture 均使用 Markdown bold 格式，与生产 YAML 不同。
    // ============================================================
    {
#ifndef AGENTICDSL_PROJECT_SOURCE_DIR
#define AGENTICDSL_PROJECT_SOURCE_DIR "."
#endif
        const std::vector<std::string> candidates = {
            "lib/loop/" + config.agent.loop_type + ".agent.md",
            "../lib/loop/" + config.agent.loop_type + ".agent.md",
            std::string(AGENTICDSL_PROJECT_SOURCE_DIR) + "/lib/loop/" +
                config.agent.loop_type + ".agent.md"
        };

        std::string markdown_content;
        std::string agent_md_path;
        for (const auto& path : candidates) {
            std::ifstream md_file(path);
            if (md_file.is_open()) {
                std::stringstream ss;
                ss << md_file.rdbuf();
                markdown_content = ss.str();
                md_file.close();
                agent_md_path = path;
                break;
            }
        }

        if (markdown_content.empty()) {
            std::cerr << "[main] DSL Schema Validation skipped: "
                      << "lib/loop/" << config.agent.loop_type
                      << ".agent.md not found" << std::endl;
        } else if (mock_mode) {
            // Mock mode skips DSL validation — mock provider doesn't need DSL validation
            std::cout << "[main] DSL Schema Validation skipped (mock mode)" << std::endl;
        } else {
            // fix-markdown-parser-yaml: 双格式自动检测 (bold + yaml fenced)
            const agenticdsl::IToolRegistry* registry =
                &engine->get_tool_registry();
            pdk_chat_demo::DslValidator validator;
            auto vr = validator.validate(markdown_content, registry);

            if (!vr.valid) {
                std::cerr << "[main] DSL Schema Validation FAILED for "
                          << agent_md_path << " ("
                          << vr.errors.size() << " errors):" << std::endl;
                for (const auto& e : vr.errors) {
                    std::cerr << "  - [" << e.type << "] " << e.node_path
                              << ": " << e.message << std::endl;
                }
                // Early cleanup: reset engine (destroys ToolRegistry properly) then unload plugins.
                // guard.active=true 确保 guard destructor 不会重复 cleanup (engine 已 reset).
                engine.reset();
                unload_all_plugins(loader);
                guard.active = false;
                return 1;
            }
            std::cout << "[main] DSL Schema Validation OK: " << agent_md_path
                      << std::endl;
        }
    }

    // ============================================================
    // 6. 订阅事件 → 终端输出
    // ============================================================
    // chat-session-static-logger-injection: 启动期 set 进程级 default logger,
    // 覆盖 ensure_dir_0700 与 cleanup_stale 的 4 处 std::cerr (lift 残余)。
    // 必须在 cleanup_stale (L476) 与 ChatSession 构造 (L478) 之前调用。
    hydraforge::pdk::ChatSession::set_default_logger(
        std::make_unique<agenticdsl::StderrLogger>());

    // interactive：人类可读事件日志走 stdout；print/json：事件日志走 stderr（stdout 留给协议）
    std::unique_ptr<pdk_chat_demo::EventHandler> handler;
    if (mode == "interactive") {
        handler = std::make_unique<pdk_chat_demo::EventHandler>(bus);
    } else {
        handler = std::make_unique<pdk_chat_demo::EventHandler>(bus, &std::cerr);
    }

    // ============================================================
    // 7. ChatSession 初始化（使用 engine 内部 registry）
    // §4.0.3 + §7.1: enable_input_thread 永远为 true（single-reader 模式）
    //                 撤销 c30b2b3 的 isatty 守卫 — race 已通过 single-reader 消除
    // §4.0.3: 设 g_cancellation_registry (shared with loop_agent)
    // ============================================================
    auto session_manager = std::make_unique<agenticdsl::SessionManager>(
        fs::path(config.session.persist_dir));
    // --session <id> 优先，否则使用 "default" session
    const std::string resolved_session_id =
        session_id_to_load.empty() ? std::string("default") : session_id_to_load;
    if (!session_id_to_load.empty() &&
        (session_id_to_load.find('/') != std::string::npos ||
         session_id_to_load.find('\\') != std::string::npos ||
         session_id_to_load == "." || session_id_to_load == "..")) {
        std::cerr << "[main] Error: --session '" << session_id_to_load
                  << "' is not a valid session id" << std::endl;
        std::cerr << "Use --help for usage." << std::endl;
        return 1;
    }
    try {
        session_manager->open(resolved_session_id);
    } catch (const std::exception& e) {
        std::cerr << "[main] Failed to open session '" << resolved_session_id
                  << "': " << e.what() << std::endl;
        return 1;
    }
    pdk_chat_demo::g_session_manager = session_manager.get();

    // Pi #65：只有 interactive 模式需要 stdin 读线程（print/json 由 main 自己读，
    // 两处同时读 stdin 会互相偷行）。
    config.session.enable_input_thread = interactive_mode;
    // §4.0.3: 共享 CancellationRegistry（ChatSession + loop_agent）。
    // ⚠️ 2026-12-03 缺陷 B 修复：全局改成**非拥有观察指针**（裸指针）⇒ 所有权留在**宿主**
    // （本局部 shared_ptr + ChatSession 的成员副本）⇒ 消除「libLoopAgent.so 的 dlclose
    // 析构器 + 宿主 atexit 把同一个 shared_ptr 各析构一次」的 heap-use-after-free
    // （根因见 `.rddf/reviews/chat-session-impl-dtor-race.md` §2）。
    // **声明顺序**：本局部变量**早于** `session` ⇒ 析构**晚于**它 ⇒ registry 覆盖
    // 插件使用期（插件在 `unload_all_plugins` 时才 dlclose，那时 registry 仍存活）。
    auto cancellation_registry = std::make_shared<hydraforge::pdk::CancellationRegistry>();
    hydraforge::pdk::g_cancellation_registry = cancellation_registry.get();

    // #34 / ADR-0091 §二.2.3+§二.2.4：把 ToolCoordinator 接进 **chat 主路径**。
    // 之后工具调用的 4 步校验（schema/coercion/required/business）、layer check、审批、审计与
    // `tool.execution.*` 事件全部由 Coordinator 负责；执行回路不再自己发事件（单点发射）。
    // 生命周期：必须在 session 之前声明 ⇒ 晚于 session 析构。
    std::unique_ptr<agenticdsl::CoordinatorBackend> tool_backend;
    // T1.9: 启动时清理 >24h 的 stale session 文件（1.5：覆盖 .jsonl 树 + legacy .json 快照）
    // 排除本次正在使用的会话 —— 否则「--session <旧 id>」会把它自己的文件删掉。
    // ⚠️ transcript 落在 <persist_dir>/transcripts/（子目录），不在此清理范围（扩展名 .v1.jsonl 也不匹配）。
    hydraforge::pdk::ChatSession::cleanup_stale(config.session.persist_dir, 86400,
                                                resolved_session_id);

    // --transcript：显式 opt-in（默认关，与库默认一致）
    config.session.enable_transcript = cli_options.transcript;

    // ===== Phase 4.1 T6.1：MCP 客户端装配（ADR-0069 §8.1 的「宿主拥有」模式）=====
    // 生命周期：必须**早于** session / tool_backend 声明 ⇒ 晚于它们析构
    // （工具 handler 捕获的是 manager 持有的 McpClient ⇒ manager 先亡就是悬空指针）。
    // registry 由 engine 持有、声明在更前面 ⇒ 满足 manager 析构时注销工具的所有权契约。
    //
    // 未配置 / 无 server ⇒ 零影响：不 spawn、不注册、不报错（硬约束 13）。
    agenticdsl::mcp::McpManager host_mcp;
    {
      // ===== Pi 4.4 / #42：全局配置 + （可信项目的）项目级配置 =====
      agenticdsl::mcp::McpConfig effective;
      auto mcp_load = agenticdsl::mcp::load_mcp_config_file(
          agenticdsl::mcp::default_mcp_config_path());
      if (!mcp_load.ok) {
        // 配置损坏**不**阻断启动，但必须响亮：静默忽略会让用户以为自己的 server 生效了。
        std::cerr << "[main] MCP config ignored: " << mcp_load.error << std::endl;
      } else {
        effective = mcp_load.config;
      }
      // 项目级：`<项目根>/.hydraforge/mcp.json`。
      // ⚠️ **不重跑信任判定** —— 用 4.3 的同一次决策（`project_trusted`）⇒ 一次启动
      //    至多一次询问 / 一次落盘（design D6）。
      if (project_root.has_value()) {
        const std::string project_path =
            agenticdsl::mcp::project_mcp_config_path(*project_root);
        if (project_trusted) {
          auto project_load = agenticdsl::mcp::load_project_mcp_config_file(*project_root);
          if (!project_load.ok) {
            // 项目级坏 ⇒ **只降级项目级**（全局照常）；不静默忽略（design D5）。
            std::cerr << "[main] project MCP config ignored: " << project_load.error << std::endl;
          } else if (project_load.file_exists) {
            // 同名 server ⇒ 项目级**整条**覆盖（design D2）；异名 ⇒ 并集。
            // ⚠️ 被取代的 server 名必须**可见**（critic SHOULD_FIX 1）：
            //    「用户级的 server 被项目级顶掉了」与「用户级本来就没配」在输出上
            //    必须可区分 —— 否则用户级配置被项目级静默停用（enabled:false）不可察。
            std::vector<std::string> overridden;
            effective = agenticdsl::mcp::merge_mcp_configs(effective, project_load.config,
                                                           &overridden);
            std::cout << "[main] project MCP config loaded: " << project_path
                      << " (project trusted)" << std::endl;
            for (const auto& name : overridden) {
              std::cerr << "[main] project MCP config overrides global server '" << name
                        << "' (whole entry replaced)" << std::endl;
            }
          }
        } else {
          // 未信任 ⇒ **不加载**，而且**不解析**（被审对象没有资格产生错误信息；
          // 也不能用一个坏 JSON 刷用户的 stderr —— design D4）。
          std::error_code fs_ec;
          if (std::filesystem::exists(project_path, fs_ec) && !fs_ec) {
            std::cerr << "[main] project MCP config exists but project is NOT trusted; "
                         "IGNORED: "
                      << project_path << std::endl;
          }
        }
      }
      if (!effective.servers.empty()) {
        auto report = host_mcp.start(engine->get_tool_registry(), effective, 8000);
        for (const auto& name : report.ready) {
          std::cout << "[main] MCP server ready: " << name << std::endl;
        }
        for (const auto& site : report.failed) {
          std::cerr << "[main] MCP server unavailable: " << site.first << " (" << site.second
                    << ")" << std::endl;
        }
        if (report.tools_registered > 0) {
          std::cout << "[main] MCP tools registered: " << report.tools_registered << std::endl;
          // Pi 4.3 / ADR-0092：审批门**已接线**（不再是空 gate）。
          // MCP 工具一律 `kModelOnly` ⇒ 走 `CoordinatorBackend` 的 `gate_` 分支；
          // 而它们的 `force_approval_always = true` ⇒ 即使 `--yolo` 也**仍然要问**
          // （ADR-0092 §后果 1：「yolo 用户对 MCP 工具也要逐次批」）。
          // headless（无 TTY / CI / 管道）拿不到答复 ⇒ **立即拒绝**（不是等 5 分钟）。
          std::cerr << "[main] NOTE: MCP tools always require approval (even with --yolo). "
                       "Without an interactive TTY (/dev/tty) they are denied immediately; "
                       "this is by design (ADR-0092 D4)."
                    << std::endl;
          // critic S2 订正：**默认配置**（`enable_turn_loop=false`，见 chat_session.h:155）上，
          // 工具是在 legacy `loop/run` 的 **child engine** 里执行的，child registry 里没有宿主工具
          // ⇒ 失败原因是「工具未注册」，**不是**「审批被拒」。归因写错会把用户引去查审批配置。
          // ⚠️ 真实开关是 `config.json` 的 `agent.enable_turn_loop`（demo **没有** `--turn-loop` flag）。
          std::cerr << "[main] NOTE: with the turn loop off (the default: agent.enable_turn_loop=false), "
                       "MCP tool calls fail as \"tool not registered\" inside the legacy loop path — "
                       "that is a legacy child-engine registry limitation, not an approval denial."
                    << std::endl;
          // critic S5 订正：404 重握手后**工具集可能变**，机制与守卫都在（resync/
          // take_pending_resync），但**本 demo 从不调用它们**（自动重注册会在工作线程里
          // 改无锁读的注册表 = data race）。⇒ 陈旧工具集是**已知边界**：调用已消失的工具
          // 会得到可读的协议级错误，不会崩。
          std::cerr << "[main] NOTE: after an MCP session reset this demo keeps the stale tool set "
                       "(resync is not auto-run; calls to removed tools fail readably)."
                    << std::endl;
        }
      }
    }

    hydraforge::pdk::ChatSession session(
        engine.get(), bus, &engine->get_tool_registry(),
        config.agent, config.session,
        cancellation_registry,                    // §4.0.3 shared registry（宿主持有所有权）
        nullptr,                                  // timer: D9 lazy (main loop 不自注册 periodic)
        std::make_unique<agenticdsl::StdinInputSource>(),
        std::make_unique<agenticdsl::StderrLogger>(),
        session_manager.get()  // Change 2: JSONL 持久化/恢复 (观察者, 不持有)
    );

    // T1.4: --session <id> 从磁盘恢复
    if (!session_id_to_load.empty()) {
        if (session.load_from_disk(session_id_to_load)) {
            std::cout << "[main] Session restored: " << session.session_id()
                      << " (" << session.history().size() << " messages)" << std::endl;
        } else {
            std::cout << "[main] Session not found/corrupted, starting new: "
                      << session.session_id() << std::endl;
        }
    }

    // #34 / ADR-0091 §二.2.3+§二.2.4：把 ToolCoordinator 接进 **chat 主路径**。
    // ⚠️ 必须在 `load_from_disk` **之后**构造：恢复会话会改写 `session_id_`，而 transcript
    //    的会话隔离按 session_id 过滤 ⇒ Coordinator 的 id 必须与 ChatSession 一致，否则
    //    `tool.execution.*` 行会被 transcript 丢弃。
    {
        auto backend_policy = std::make_shared<agenticdsl::AgentModePolicy>();
        // Pi 4.3 / ADR-0092 §D1 + §D4：gate 与裸 ToolCoordinator 同一套语义
        //   - 非 yolo ⇒ 走 `/dev/tty`；拿不到答复 ⇒ **立即拒绝**
        //   - `--yolo` ⇒ **只**对没有安全底线的工具放行；有底线的（`force_approval_always`，
        //     含**全部 MCP 工具**）仍然要问 —— ADR-0092 §D1 的 yolo 档写的是
        //     「除 `force_approval_always` 全放行」，§后果 1 明写「yolo 用户对 MCP 工具也要逐次批」。
        //     ⚠️ 早先的实现是 `--yolo ⇒ return true`，那会让 `--yolo` 同时绕过
        //     ADR-0004 §7 的危险度底线与 ADR-0092 的外部来源底线（已修正）。
        const auto ask = pdk_chat_demo::make_console_ask();
        agenticdsl::ToolApprovalGate gate =
            pdk_chat_demo::make_demo_approval_gate(cli_options.yolo, ask);
        tool_backend = std::make_unique<agenticdsl::CoordinatorBackend>(
            engine->get_tool_registry(), std::move(backend_policy),
            /*gate=*/gate,
            bus, session.session_id(),
            /*caller_layer=*/"workflow",
            // `host_callback`：**非** `kModelOnly` 工具的审批回调。
            // 默认 null ⇒ 内部走 `return true`（放行）—— 那会让 `shell/exec` / `fs/write`
            // 这类 **`kDirect` + `force_approval_always`** 的工具在 harness 路径上
            // **永不询问**（ADR-0092 §D2 已把它登记为缺口）。
            // 本 change 一并接上，语义与上面的 `gate` 一致：
            //   yolo 只跳过无底线工具；有底线的仍问；拿不到答复即拒。
            /*host_callback=*/pdk_chat_demo::make_demo_host_callback(cli_options.yolo, ask));
        // ADR-0069 §8.1：chat 主路径的 coordinator 在 backend 内部，外部不可达 ⇒
        // 必须经这个入口注入宿主 registry，否则 chat 路径永远没有 hook（治理倒置）。
        tool_backend->set_hook_registry(host_hook_registry.get());
    }
    // #34：把执行后端注入 harness（仅 enable_turn_loop 时生效；关闭时走 legacy loop/run）
    session.set_tool_backend(tool_backend.get());
    // Pi #53：把**同一个**扩展注册对象注入 chat 会话（派发点）。
    // ⚠️ 必须与注入 loader 的是同一个实例 ⇒ 否则插件订阅的 handler 与派发点不在同一张表上。
    session.set_extension_registry(host_extension_registry.get());
    // Pi #55：扩展自定义状态的读写器（落在会话 entry 层 ⇒ 与会话同生命周期）。
    auto extension_state_store =
        std::make_unique<agenticdsl::ExtensionStateStore>(session_manager.get());
    host_extension_registry->set_extension_state_store(extension_state_store.get());

    // 7.1 harness turn 体 provider 注入 (ADR-0090 §二.4)
    //     同一实例：engine 持有且**已装饰** CostTrackingDecorator ⇒
    //     - 用量经 BudgetController 记账（§二.5 的前提：装饰器 record_llm_call 已生效）；
    //     - 与 loop/run 的 DSL 路径共用一个 provider ⇒ 不双计、不分裂 mock 脚本。
    //     开关 enable_turn_loop 默认关闭 ⇒ 注入本身无行为影响。
    if (auto* provider = engine->get_llm_provider()) {
        session.set_provider(std::make_shared<agenticdsl::TurnProviderAdapter>(
            *provider, /*enable_streaming=*/cli_options.enable_streaming));
        // ADR-0091 §二.7.4：**装配期能力位** = 能力表（`available_models()`）的投影。
        // 宿主在这里读能力表并把结论交给 ChatSession ⇒ harness 据此决定走原生协议
        // （true）还是自由文本 fallback（false）。
        // ⚠️ 不设置 ⇒ harness run 启动即 fail-fast（这是刻意的：避免「有能力却静默
        //    退化成 free_text」的静默退化）。⚠️ 不得从配置文件 / env 直填本值。
        session.set_model_capabilities(
            agenticdsl::native_tool_capability(provider->available_models()));
    }

    std::cout << "[main] Session started: " << session.session_id() << std::endl;
    std::cout << "[main] Type 'exit' or Ctrl-D to quit" << std::endl;

    // ============================================================
    // 7.5 adr-0070: ToolCoordinator 注入 + CommandRegistry 治理路径
    //     Command 层经 ToolCoordinator::execute() 调用工具, 触发 layer check /
    //     ApprovalHandler / audit (ADR-0068) / hook (ADR-0069) 治理路径
    // ============================================================
    // Pi 4.3 / ADR-0092 §D4：审批不再恒 true。
    //   - `--yolo` ⇒ **只**放行没有安全底线的工具；有底线的（`force_approval_always`，
    //     含全部 MCP 工具）仍然要问（ADR-0092 §D1 / §后果 1）
    //   - 否则走**独立通道** `/dev/tty`；拿不到答复 ⇒ **立即拒绝**（不等 300s）
    //   - 绝不裸读 stdin（被 StdinInputSource 占着）
    const auto approval_cb =
        pdk_chat_demo::make_demo_host_callback(cli_options.yolo, pdk_chat_demo::make_console_ask());
    auto coordinator = std::make_unique<agenticdsl::ToolCoordinator>(
        engine->get_tool_registry(),
        std::make_shared<agenticdsl::AgentModePolicy>(),
        approval_cb);
    // ADR-0069 §8.1：command / DSL 路径的 coordinator 也注入**同一个**宿主 registry。
    coordinator->set_hook_registry(host_hook_registry.get());
    auto* coord_ptr = coordinator.get();
    engine->set_tool_coordinator(std::move(coordinator));
    if (engine->get_tool_coordinator() == nullptr) {
        std::cerr << "fatal: ToolCoordinator injection failed" << std::endl;
        return 1;
    }
    std::cout << "[main] tool_coordinator: enabled" << std::endl;

    // ADR-0069 §8.1「可观测性」：装配后自检。两个触发条件都要覆盖 ——
    //   ① 插件导出 pdk_register_hooks 但 registry 未注入；
    //   ② registry 已注入但 chat / command 某路径没有 coordinator（静默治理倒置）。
    // 只打 WARN，不 fail（不注入 registry 是合法的「零 hook」配置）。
    {
        agenticdsl::HookWiringState wiring;
        wiring.has_host_registry = true;   // 本宿主总是构造并注入
        wiring.loaded_plugin_exports_hooks = loader.any_loaded_plugin_exports_hooks();
        wiring.chat_path_has_tool_backend = (tool_backend != nullptr);
        wiring.command_path_has_coordinator = (engine->get_tool_coordinator() != nullptr);
        for (const auto& warning : agenticdsl::check_hook_wiring(wiring)) {
            std::cerr << "[main] WARN: " << warning << std::endl;
        }
    }

    // 命令注册表已在插件加载前构造（Pi #52）⇒ 此处只注入 coordinator。
    command_registry.set_coordinator(coord_ptr);
    pdk_chat_demo::g_command_coordinator = coord_ptr;
    pdk_chat_demo::g_command_session = &session;
    pdk_chat_demo::g_command_registry = &command_registry;

    pdk_chat_demo::register_session_fork_tool(engine->get_tool_registry());
    // Pi #71：`/fork` = 新会话（Pi 语义）⇒ 会话内开分支另起 `session/branch`（名字不重叠）。
    pdk_chat_demo::register_session_branch_tool(engine->get_tool_registry());
    pdk_chat_demo::register_session_clone_tool(engine->get_tool_registry());
    // ADR-0092 B1：命令侧取**注册元数据**的唯一入口（必须在上面注册之后注入）。
    pdk_chat_demo::g_command_tool_registry = &engine->get_tool_registry();

    command_registry.register_command(pdk_chat_demo::make_help_command_spec());
    command_registry.register_command(pdk_chat_demo::make_compact_command_spec());
    command_registry.register_command(pdk_chat_demo::make_model_command_spec());
    command_registry.register_command(pdk_chat_demo::make_tree_command_spec());
    command_registry.register_command(pdk_chat_demo::make_fork_command_spec());
    // Pi #71：会话内开分支 = `/branch`（`/fork` 已是 Pi 语义「创建新会话」）。
    command_registry.register_command(pdk_chat_demo::make_branch_command_spec());
    command_registry.register_command(pdk_chat_demo::make_clone_command_spec());
    command_registry.register_command(pdk_chat_demo::make_cancel_command_spec());  // §7.7

    // ============================================================
    // 7.9. 验证 --fork node_id 是否存在于已加载 session
    // ============================================================
    if (!cli_options.fork_node_id.empty() && !session_id_to_load.empty()) {
        auto* node = session_manager->find_node(cli_options.fork_node_id);
        if (node == nullptr) {
            std::cerr << "[main] Error: --fork node '" << cli_options.fork_node_id
                      << "' not found in session '" << session_id_to_load << "'" << std::endl;
            std::cerr << "Use --help for usage." << std::endl;
            return 1;
        }
    }

    // ============================================================
    // 8. 信号处理 + 按模式分派（Pi #65：interactive / print / json 共用同一 session）
    // §7.3: interactive 用 pop_next_input (single-reader 模式) 替代 std::getline
    //        main loop 只从 queue 消费，input thread 是 stdin 唯一 reader
    // ============================================================
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    int exit_code = 0;
    if (!interactive_mode) {
        // RPC 的模型目录（Pi `get_available_models` / `cycle_model`）= **装配期**从 provider
        // 的 `available_models()` 取快照（RPC 模式不持有 provider 指针）。
        std::vector<pdk_chat_demo::RpcModel> rpc_models;
        if (auto* prov = engine->get_llm_provider()) {
            for (const auto& mi : prov->available_models()) {
                pdk_chat_demo::RpcModel m;
                m.name = mi.name;
                m.provider = mi.provider;
                m.context_window = mi.context_window;
                for (const auto cap : mi.capabilities) {
                    switch (cap) {
                        case agenticdsl::ILLMProvider::ModelCapability::Chat: m.capabilities.push_back("chat"); break;
                        case agenticdsl::ILLMProvider::ModelCapability::Completion: m.capabilities.push_back("completion"); break;
                        case agenticdsl::ILLMProvider::ModelCapability::Embedding: m.capabilities.push_back("embedding"); break;
                        case agenticdsl::ILLMProvider::ModelCapability::ToolUse: m.capabilities.push_back("tool_use"); break;
                        case agenticdsl::ILLMProvider::ModelCapability::Vision: m.capabilities.push_back("vision"); break;
                        case agenticdsl::ILLMProvider::ModelCapability::ToolUseStreaming: m.capabilities.push_back("tool_use_streaming"); break;
                    }
                }
                rpc_models.push_back(std::move(m));
            }
        }
        exit_code = run_non_interactive(mode, cli_options, session, bus, &proto_out,
                                        config.agent.provider, config.agent.model, rpc_models);
    } else {
    std::cout << std::endl << "User> " << std::flush;

    while (true) {
        // §7.4: distinguish timeout vs shutdown explicitly
        if (g_shutdown_requested.load(std::memory_order_acquire)) {
            break;
        }
        auto msg = session.pop_next_input(std::chrono::milliseconds(500));
        if (!msg) {
            // nullopt = timeout OR shutdown. Shutdown exits; timeout re-checks shutdown + retries.
            if (session.is_input_thread_shutdown()) {
                break;
            }
            continue;
        }
        const std::string& input = msg->text;

        // §7.5.1: Steering → command path (e.g. /cancel, /help, /model)
        if (msg->kind == hydraforge::pdk::QueueKind::Steering) {
            if (input == pdk_chat_demo::kExitCommand ||
                input.rfind(std::string(pdk_chat_demo::kExitCommand) + " ", 0) == 0) {
                break;
            }
            auto spec = command_registry.resolve_command(input);
            if (spec) {
                std::string output;
                try {
                    agenticdsl::ToolCallContext tool_ctx;
                    output = spec->handler(tool_ctx);
                } catch (const std::exception& e) {
                    output = std::string("[command error] ") + e.what();
                }
                if (output == pdk_chat_demo::kCommandExitSentinel) {
                    break;
                }
                std::cout << output << std::endl;
                std::cout << std::endl << "User> " << std::flush;
                continue;
            }
            // 非内建命令：若是 prompt 模板（`.hydraforge/prompts/*.md`）⇒ 交给 chat
            // （模板在「变成 user message 前」展开，Pi #12）；否则报未知命令。
            {
                hydraforge::pdk::PromptTemplateOptions tpl_opts;
                tpl_opts.extra_roots = config.agent.resource_roots;   // Pi #56：与 chat 主路径同源
                const auto templates = hydraforge::pdk::discover_prompt_templates(tpl_opts);
                if (!hydraforge::pdk::expand_prompt_template(input, templates).has_value()) {
                    std::string name;
                    auto pos = input.find(' ');
                    auto part = (pos == std::string::npos) ? input.substr(1)
                                                           : input.substr(1, pos - 1);
                    if (!part.empty()) name = part;
                    std::cout << "unknown command: /" << name
                              << ". Type /help for list of commands." << std::endl;
                    std::cout << std::endl << "User> " << std::flush;
                    continue;
                }
            }
            // fall through 到下面的 session.chat(input)（chat 内部展开模板）
        }

        // §7.5.2: FollowUp → chat(input)
        auto result = session.chat(input);

        if (session.consume_budget_alert()) {
            std::cerr << std::endl << "[⚠ Budget exceeded] cost limit reached" << std::endl;
        }

        if (result.success) {
            std::cout << std::endl << "Assistant: " << result.response << std::endl;
            std::cout << "  [steps=" << result.total_steps
                      << ", tokens=" << result.total_tokens
                      << ", cost=$" << result.cost_usd << "]" << std::endl;
        } else {
            std::cerr << std::endl << "[error] " << result.error_message << std::endl;
        }

        // #6：run 未 settled 就结束时，把仍排在队列里的消息**回吐**给输入侧（不静默吞掉）
        for (const auto& pending : result.pending_messages) {
            std::cerr << "[queued, not sent] " << pending << std::endl;
        }

        std::cout << std::endl << "User> " << std::flush;
    }
    }  // end of interactive-only loop

    // T1.3.3: shutdown 前显式检查 budget alert flag (防止 dispatch 未完成)
    if (session.consume_budget_alert()) {
        std::cerr << std::endl << "[⚠ Budget exceeded] final check on shutdown" << std::endl;
    }

    // 1.5 JSONL 单写者：会话已由 SessionManager 逐轮写入 <persist_dir>/<id>.jsonl
    //（flush_append 内部 fsync）⇒ 这里**不再**写 legacy JSON 快照。
    // 未注入 SessionManager 的宿主才需要 save_to_disk() —— demo 注入了，故无需调用。

    // ============================================================
    // 9. 优雅退出 — 先销毁 ChatSession + DSLEngine（释放 ToolRegistry
    //    中的 plugin function ptr），再 unload plugin .so，避免
    //    dangling function pointer → SIGSEGV
    // ============================================================
    bus->emit(agenticdsl::EventBuilder("app.shutdown").build());
    // Pi #70 SDK 边界：显式释放会话持有的运行时引用（harness / provider）——
    // 它们可能持有 plugin 内的 function pointer，必须先于 dlclose 释放。
    session.dispose();
    // ADR-0069 §7 条件 6：hook 是插件 .so 内的函数指针 ⇒ 必须在 **任何 dlclose 之前**清空。
    // ⚠️ 顺序：`guard.reset_engine()` 内部就会 unload 插件（见 StartupCleanupGuard），
    //    所以 clear 必须放在它**之前**，否则是在已卸载代码上销毁 std::function。
    host_hook_registry->clear();
    // Pi #53：扩展 handler 同样是插件 .so 内的可调用体 ⇒ 同样必须在任何 dlclose 之前清空。
    host_extension_registry->clear();
    guard.reset_engine();
    unload_all_plugins(loader);
    std::cout << std::endl << "[main] Goodbye!" << std::endl;

    return exit_code;
}
