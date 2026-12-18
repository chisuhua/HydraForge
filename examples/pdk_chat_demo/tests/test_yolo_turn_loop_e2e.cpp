// examples/pdk_chat_demo/tests/test_yolo_turn_loop_e2e.cpp
// 功能描述：`--yolo` / `host_callback_` 的**真 turn-loop e2e**（证据补齐）。
//
// 为什么需要本文件（交接 §三.2）：`enable_turn_loop` 默认 false ⇒ demo 默认走 legacy
// `loop/run` 的 child engine，宿主工具没注册 ⇒ 失败在「tool not registered」之前
// ⇒ `CoordinatorBackend` 的 `host_callback_` 分支**从未被真实 turn loop 跑过**。
//
// 本用例用**真实产品件**组装真 turn loop（不写 test double 替代执行链）：
//   MockLLMProvider::enqueue_tool_calls（原生工具调用响应）
//   → TurnProviderAdapter（L1 → L3）
//   → AgentHarness（turn 循环持有者，ADR-0090）
//   → CoordinatorBackend + AgentModePolicy（真执行 + 真审批）
//   → demo 的**真接线** make_demo_approval_gate / make_demo_host_callback（Phase 4.3 抽取）。
//
// 断言口径：每个场景同时记录「被问次数」（注入 ask 的调用计数）与「工具是否真执行」
// （测试工具 handler 的调用计数）—— 二者合起来才能区分「被问但没答复」与「压根没问」。
//
// ⚠️ 审批路由由 CoordinatorBackend 的优先级决定：host_callback 优先于 gate（均在
//    策略判定「需要审批」后才被调用；exposure 不参与审批，ADR-0092 §D2 解耦完成）。
// ⚠️ 拒绝断言用 backend 路径文案 `Approval denied by policy for tool: <name>`
//    （`tool_coordinator.cpp:719-720`），不是 executor 本地 gate 的文案。
#include "catch_amalgamated.hpp"

#include "agent_harness.h"
#include "console_approval.h"

#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/contract/llm_protocol.h>

#include "common/llm/mock_provider.h"
#include "common/llm/turn_provider_adapter.h"
#include "common/policy/agent_mode_policy.h"
#include "common/tools/coordinator_backend.h"
#include "common/tools/registry.h"

#include <nlohmann/json.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

namespace {

struct ProbeResult {
  int ask_count = 0;         ///< 注入的 ask 被调用次数（「被问次数」）
  int gate_calls = 0;        ///< `gate_` 分支被调用次数（**应为 0**：工具是 kDirect）
  int executed = 0;          ///< 测试工具 handler 被调用次数（「真执行」）
  bool run_ok = false;       ///< harness run 是否 ok（拒绝单个工具不必然让整个 run 失败）
  int turns = 0;             ///< provider 响应次数
  bool tool_msg_found = false;
  bool tool_ok = false;      ///< role:"tool" 回填信封的 ok
  std::string error_code;
  std::string error_message;
};

/// 跑一次「原生工具调用」场景。`ask` 恒返回 nullopt（headless）：任何走到询问的路径都会拒绝
/// ⇒ 「放行」只可能来自 yolo 分支（不调用 ask），于是 ask 计数同时是「是否走询问」的证据。
ProbeResult run_case(bool yolo, const std::string& tool_name,
                     agenticdsl::ToolCategory category, bool requires_agent,
                     bool force_always) {
  ProbeResult out;

  agenticdsl::ToolRegistry registry;
  agenticdsl::ToolMetadata meta{};
  meta.name = tool_name;
  meta.description = "yolo/turn-loop e2e probe tool";
  meta.domain = "test";
  meta.category = category;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.approval.requires_approval_in_agent = requires_agent;
  meta.approval.force_approval_always = force_always;
  // exposure 保持默认 kDirect（见文件头）⇒ CoordinatorBackend 的 host_callback_ 分支。
  meta.input_schema = nlohmann::json{
      {"type", "object"},
      {"properties", {{"path", {{"type", "string"}}}}}};

  int* executed = &out.executed;
  registry.register_tool(tool_name, meta,
                         [executed](const std::unordered_map<std::string, std::string>& args) {
                           ++(*executed);
                           return nlohmann::json{
                               {"ok", true},
                               {"echo", args.count("path") ? args.at("path") : std::string{}}};
                         });

  // 原生工具调用 → 再一轮纯文本收尾（turns == 2）。
  agenticdsl::MockLLMProvider mock;
  mock.enqueue_tool_calls({agenticdsl::ToolCall{"c1", tool_name, R"({"path":"a"})"}});
  mock.enqueue_response("done");

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  agenticdsl::ApprovalAskFn ask = [&out](const agenticdsl::ApprovalRequest&,
                                         int) -> std::optional<bool> {
    ++out.ask_count;
    return std::nullopt;  // headless：拿不到答复
  };

  // demo 的真接线（生产与测试共用同一对函数）。
  // ⚠️ 两个回调语义等价 ⇒ 单看结果无法区分「走了哪个分支」。这里在 gate 外层包一层**计数**
  //    （不是改语义）：工具是 kDirect ⇒ gate 计数必须恒 0，否则说明路由反了
  //    （coordinator_backend.cpp 的分支判据被破）。这是判别 `host_callback_` 分支的廉价证据。
  auto demo_gate = pdk_chat_demo::make_demo_approval_gate(yolo, ask);
  int* gate_calls = &out.gate_calls;
  agenticdsl::ToolApprovalGate counting_gate =
      [demo_gate = std::move(demo_gate), gate_calls](const agenticdsl::ToolCall& call,
                                                     const agenticdsl::ToolMetadata& meta) {
        ++(*gate_calls);
        return demo_gate(call, meta);
      };

  auto backend = std::make_unique<agenticdsl::CoordinatorBackend>(
      registry, std::make_shared<agenticdsl::AgentModePolicy>(),
      std::move(counting_gate), bus, "sess-yolo-turn-loop", "workflow",
      pdk_chat_demo::make_demo_host_callback(yolo, ask));

  auto provider = std::make_shared<agenticdsl::TurnProviderAdapter>(mock);
  hydraforge::pdk::AgentHarness harness(registry, bus.get());
  harness.set_provider(provider);

  hydraforge::pdk::HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;  // 原生工具协议（nullopt ⇒ run 启动即 fail-fast）
  harness.set_config(cfg);
  // ⚠️ 必须在 set_config 之后：set_config 会整份覆盖 config_，先设 backend 会被清掉。
  harness.set_tool_backend(backend.get());

  const auto result = harness.run("please call the probe tool", {}, "sess-yolo-turn-loop");
  bus->wait_for_drain();

  out.run_ok = result.ok;
  out.turns = result.turns;
  // 从第 2 次 provider 请求的上下文里取 role:"tool" 回填消息并解析信封。
  const auto& history = mock.call_history();
  for (const auto& request : history) {
    for (const auto& message : request.messages) {
      if (message.role != "tool") continue;
      const auto envelope = nlohmann::json::parse(message.content, nullptr, false);
      if (envelope.is_discarded()) continue;
      out.tool_msg_found = true;
      out.tool_ok = envelope.value("ok", false);
      if (envelope.contains("meta") && envelope["meta"].is_object()) {
        const auto& meta_json = envelope["meta"];
        if (meta_json.contains("error_code")) {
          out.error_code = meta_json["error_code"].get<std::string>();
        }
        if (meta_json.contains("error_message")) {
          out.error_message = meta_json["error_message"].get<std::string>();
        }
      }
    }
  }
  return out;
}

}  // namespace
TEST_CASE("yolo turn-loop: floor tool is denied and asked once even with --yolo on",
          "[yolo][turn-loop][e2e][approval][floor]") {
  const std::string name = "probe/floor";
  const auto r = run_case(/*yolo=*/true, name, agenticdsl::ToolCategory::WriteFile,
                          /*requires_agent=*/true, /*force_always=*/true);
  INFO("ask_count=" << r.ask_count << " executed=" << r.executed
                    << " error=" << r.error_message);
  REQUIRE(r.tool_msg_found);
  CHECK_FALSE(r.tool_ok);
  CHECK(r.error_code == "PermissionDenied");
  CHECK(r.error_message == "Approval denied by policy for tool: " + name);
  CHECK(r.ask_count == 1);  // 底线工具仍被问
  CHECK(r.executed == 0);   // 且未被绕过执行
  CHECK(r.turns == 2);      // 真 turn loop：工具调用轮 + 收尾轮（AC-5）
  CHECK(r.gate_calls == 0); // kDirect ⇒ 审批走 host_callback_，gate_ 不该被调用（AC-5）
}

TEST_CASE("yolo turn-loop: floor tool is denied and asked once with --yolo off",
          "[yolo][turn-loop][e2e][approval][floor]") {
  const std::string name = "probe/floor";
  const auto r = run_case(/*yolo=*/false, name, agenticdsl::ToolCategory::WriteFile,
                          /*requires_agent=*/true, /*force_always=*/true);
  INFO("ask_count=" << r.ask_count << " error=" << r.error_message);
  REQUIRE(r.tool_msg_found);
  CHECK_FALSE(r.tool_ok);
  CHECK(r.error_code == "PermissionDenied");
  CHECK(r.ask_count == 1);
  CHECK(r.executed == 0);
}

TEST_CASE("yolo turn-loop: needs-approval-no-floor tool is rejected when --yolo is off",
          "[yolo][turn-loop][e2e][approval][surface]") {
  const std::string name = "probe/needs_approval";
  const auto r = run_case(/*yolo=*/false, name, agenticdsl::ToolCategory::WriteFile,
                          /*requires_agent=*/true, /*force_always=*/false);
  INFO("ask_count=" << r.ask_count << " error=" << r.error_message);
  REQUIRE(r.tool_msg_found);
  CHECK_FALSE(r.tool_ok);
  CHECK(r.error_code == "PermissionDenied");
  CHECK(r.error_message == "Approval denied by policy for tool: " + name);
  CHECK(r.ask_count == 1);
  CHECK(r.executed == 0);
}

TEST_CASE("yolo turn-loop: needs-approval-no-floor tool runs without asking when --yolo is on",
          "[yolo][turn-loop][e2e][approval][surface]") {
  const std::string name = "probe/needs_approval";
  const auto r = run_case(/*yolo=*/true, name, agenticdsl::ToolCategory::WriteFile,
                          /*requires_agent=*/true, /*force_always=*/false);
  INFO("ask_count=" << r.ask_count << " executed=" << r.executed);
  REQUIRE(r.tool_msg_found);
  CHECK(r.tool_ok);          // 放行
  CHECK(r.ask_count == 0);   // 且压根没问（yolo 分支直接放行）
  CHECK(r.executed == 1);    // 真执行
  CHECK(r.turns == 2);       // 真 turn loop（AC-5）
  CHECK(r.gate_calls == 0);  // 同上：走的是 host_callback_（AC-5）
}

TEST_CASE("yolo turn-loop: approval route is host_callback, not gate_ (kDirect tools)",
          "[yolo][turn-loop][e2e][approval][routing]") {
  // 结构性判别：底线工具被问（ask_count==1）而 gate_ 从未被调用 ⇒ 审批确实由 host_callback_ 决定。
  // 若 coordinator_backend 的「host_callback_ 优先于 gate_」判据被反转，
  // 本 case 的 gate_calls 会 > 0 或 ask_count 变 0，从而与「结果一致」解耦。
  const auto r = run_case(/*yolo=*/false, "probe/floor", agenticdsl::ToolCategory::WriteFile,
                          /*requires_agent=*/true, /*force_always=*/true);
  INFO("gate_calls=" << r.gate_calls << " ask_count=" << r.ask_count);
  CHECK(r.gate_calls == 0);
  CHECK(r.ask_count == 1);
}

TEST_CASE("yolo turn-loop: read-only tool never asks and always runs",
          "[yolo][turn-loop][e2e][approval][readonly]") {
  for (const bool yolo : {false, true}) {
    const std::string name = "probe/readonly";
    const auto r = run_case(yolo, name, agenticdsl::ToolCategory::ReadOnly,
                            /*requires_agent=*/false, /*force_always=*/false);
    INFO("yolo=" << yolo << " ask_count=" << r.ask_count << " executed=" << r.executed);
    REQUIRE(r.tool_msg_found);
    CHECK(r.tool_ok);
    CHECK(r.ask_count == 0);  // ReadOnly 走 can_skip ⇒ 从不进询问
    CHECK(r.executed == 1);
  }
}
