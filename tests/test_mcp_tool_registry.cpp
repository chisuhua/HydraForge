// tests/test_mcp_tool_registry.cpp
// 功能描述：工具拉取 / 命名 / 元数据映射 / 注册进宿主表的守卫（Phase 4.1 T4.1–T4.6）。
// 关键断言对象（§三 治理链）：**声明集** `build_tool_declarations`，不是 registry ——
// 拿 registry 断言会让覆盖变弱（裸 DSLEngine 上注册的工具本来就「模型看得见」）。
// T4.6⑤ 必须**自建拒绝型 coordinator**：demo 的审批 handler 是 auto-approve，
// 用它断言等于什么都没断言（且改它是未授权的行为变更）。
// 作者：Phase 4.1 T4.6
// 最后修改日期：2026-12-05
#include "catch_amalgamated.hpp"

#include <memory>
#include <string>
#include <vector>

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "agenticdsl/tools/tool_declarations.h"
#include "common/mcp/mcp_client.h"
#include "common/mcp/mcp_registry.h"
#include "common/mcp/mcp_tool_naming.h"
#include "common/policy/policy_factory.h"
#include "common/tools/coordinator_backend.h"
#include "common/tools/registry.h"
#include "test_helpers/mcp_fake.h"

#include <algorithm>

using namespace agenticdsl;
using namespace agenticdsl::test;
using mcp::McpServerConfig;
using mcp::McpToolDef;
using mcp::McpTransportKind;
using nlohmann::json;

namespace {

McpServerConfig probe_config(ToolExposure exposure = ToolExposure::kModelOnly) {
  McpServerConfig cfg;
  cfg.name = "fs";
  cfg.transport = McpTransportKind::kStdio;
  cfg.command = "true";
  cfg.timeout_ms = 1234;
  cfg.exposure = exposure;
  return cfg;
}

/// 一个能同时提供「列表」与「调用」注入点的 fake client 夹具。
struct RegistryFixture {
  std::unique_ptr<FakeMcpTransport> fake = std::make_unique<FakeMcpTransport>();
  FakeMcpTransport* handle = nullptr;
  std::unique_ptr<mcp::McpClient> client;
  ToolRegistry registry;

  RegistryFixture() {
    handle = fake.get();
    client = std::make_unique<mcp::McpClient>(
        std::unique_ptr<mcp::McpTransport>(std::move(fake)));
    REQUIRE(client->open().has_value());
    REQUIRE(client->handshake().has_value());
  }

  /// tools/call 的注入点：把 params 记下来，回一个 text 块。
  struct LastCall {
    std::string method;
    json params;
    std::int64_t timeout_ms = 0;
  };
};

json text_result(const std::string& text) {
  json result;
  result["content"] = json::array({{{"type", "text"}, {"text", text}}});
  return result;
}

}  // namespace

// ===== T4.2 命名：纯函数面 =====

TEST_CASE("MCP naming: illegal characters are replaced, valid ones kept", "[mcp][naming]") {
  CHECK(mcp::sanitize_name_part("read-file") == "read-file");
  CHECK(mcp::sanitize_name_part("a.b_c-9") == "a.b_c-9");
  CHECK(mcp::sanitize_name_part("has space") == "has_space");
  CHECK(mcp::sanitize_name_part("a,b;c") == "a_b_c");
  CHECK(mcp::sanitize_name_part("é") == "__");  // 非 ASCII 按**字节**替换（é = 2 字节 ⇒ 2 个 _）
  CHECK(mcp::sanitize_name_part("") == "tool");  // 空名不能透传出去
}

TEST_CASE("MCP naming: long names get a reproducible hash suffix (T4.6-3)",
          "[mcp][naming][ac7]") {
  const std::string long_tool(200, 'x');
  mcp::McpNameInput input{"server1", long_tool};
  const auto first = mcp::base_tool_name(input);
  const auto second = mcp::base_tool_name(input);

  CHECK(first.hashed);
  CHECK(first.name == second.name);  // **可复现**：同输入同输出
  CHECK(first.name.size() <= mcp::kMaxRegisteredToolNameLength);
  CHECK(first.name.rfind("mcp__server1__", 0) == 0);

  // 只有 tool 名不同 ⇒ hash 必须不同（否则两个工具会塌成一个）。
  const auto other = mcp::base_tool_name(mcp::McpNameInput{"server1", std::string(200, 'y')});
  CHECK(other.name != first.name);
}

TEST_CASE("MCP naming: hash input is pre-sanitization and delimiter-separated",
          "[mcp][naming][ac7]") {
  // ("a_b", "c") 与 ("a", "b_c") 清洗后拼出的**基础名完全相同**（mcp__a_b__c），
  // 但 (server,tool) 是两个不同工具 ⇒ hash 必须区分它们。
  // 这一条锁死「hash 输入用清洗前的原始值 + \\0 分隔」这个决策。
  const std::string h1 = mcp::tool_name_hash("a_b", "c");
  const std::string h2 = mcp::tool_name_hash("a", "b_c");
  CHECK(h1 != h2);
  CHECK(h1.size() == 8);

  // 确定性 + 稳定位宽
  CHECK(mcp::tool_name_hash("s", "t") == mcp::tool_name_hash("s", "t"));
  CHECK(mcp::tool_name_hash("s", "t", 16).size() == 16);
  CHECK(mcp::tool_name_hash("s", "t", 16).rfind(mcp::tool_name_hash("s", "t", 8), 0) == 0);
}

TEST_CASE("MCP naming: in-batch collisions hash BOTH names (order-independent)",
          "[mcp][naming][ac7]") {
  // 两个 server 侧工具名清洗后相撞（"a b" 与 "a_b"）⇒ **都**加 hash，
  // 不是只给后者加：否则结果依赖 server 返回顺序，两次启动名字会漂。
  const auto names = mcp::assign_tool_names("srv", {"a b", "a_b"}, {});
  REQUIRE(names.size() == 2);
  CHECK(names[0].error.empty());
  CHECK(names[1].error.empty());
  CHECK(names[0].hashed);
  CHECK(names[1].hashed);
  CHECK(names[0].name != names[1].name);
  CHECK(names[0].name.size() <= mcp::kMaxRegisteredToolNameLength);

  // 顺序无关：交换输入顺序 ⇒ 每个**工具**拿到的名字不变。
  const auto swapped = mcp::assign_tool_names("srv", {"a_b", "a b"}, {});
  CHECK(swapped[0].name == names[1].name);
  CHECK(swapped[1].name == names[0].name);
}

TEST_CASE("MCP naming: collision with a host tool is refused, never overwritten",
          "[mcp][naming][ac7]") {
  const std::string clash = "mcp__srv__tool";
  const auto names = mcp::assign_tool_names("srv", {"tool"}, {clash});
  REQUIRE(names.size() == 1);
  CHECK_FALSE(names[0].error.empty());
  CHECK(names[0].error.find("overwrite") != std::string::npos);
  CHECK(names[0].error.find(clash) != std::string::npos);

  // 但**本 server 自己上一轮**注册的同名不算冲突（重握手后刷新工具集要能更新）。
  const auto refresh = mcp::assign_tool_names("srv", {"tool"}, {});
  CHECK(refresh[0].error.empty());
  CHECK(mcp::name_belongs_to_server(clash, "srv"));
  CHECK_FALSE(mcp::name_belongs_to_server("fs/read", "srv"));
}

// ===== T4.1 分页 =====

TEST_CASE("MCP client: tools/list follows nextCursor until exhausted (T4.6-4)",
          "[mcp][pagination][ac6]") {
  auto fake = std::make_unique<FakeMcpTransport>();
  FakeMcpTransport* handle = fake.get();
  handle->set_pages({
      {make_mcp_tool("first")},
      {make_mcp_tool("second")},
      {make_mcp_tool("third")},
  });
  mcp::McpClient client(std::unique_ptr<mcp::McpTransport>(std::move(fake)));
  REQUIRE(client.open().has_value());
  REQUIRE(client.handshake().has_value());

  auto tools = client.list_tools(1000);
  REQUIRE(tools.has_value());
  // 漏跟游标 = **静默**能力缺失（工具照常注册，只是少几个），所以这条必须严格。
  REQUIRE(tools->size() == 3);
  CHECK((*tools)[0].name == "first");
  CHECK((*tools)[1].name == "second");
  CHECK((*tools)[2].name == "third");
  CHECK(handle->tools_list_calls == 3);  // 三页 ⇒ 三次请求
}

TEST_CASE("MCP client: repeated identical cursor stops instead of looping forever",
          "[mcp][pagination][ac6]") {
  auto fake = std::make_unique<FakeMcpTransport>();
  FakeMcpTransport* handle = fake.get();
  handle->set_sticky_cursor("loop-me");  // server 有 bug：永远回同一个游标
  mcp::McpClient client(std::unique_ptr<mcp::McpTransport>(std::move(fake)));
  REQUIRE(client.open().has_value());
  REQUIRE(client.handshake().has_value());

  auto tools = client.list_tools(1000);
  // 同一个游标回两次 = 协议错误 ⇒ **报错**而不是返回可能不完整的列表：
  // 静默返回已取到的部分，症状会退化成「某个工具莫名不存在」。
  REQUIRE_FALSE(tools.has_value());
  CHECK(tools.error().find("cursor") != std::string::npos);
  // 确实停了（不是靠页数上限兜住的）⇒ 请求次数远小于上限。
  CHECK(handle->tools_list_calls <= 4);
}

TEST_CASE("MCP client: endless fresh cursors stop at the page cap", "[mcp][pagination][ac6]") {
  auto fake = std::make_unique<FakeMcpTransport>();
  FakeMcpTransport* handle = fake.get();
  handle->set_endless_pages(true);
  mcp::McpClient client(std::unique_ptr<mcp::McpTransport>(std::move(fake)));
  REQUIRE(client.open().has_value());
  REQUIRE(client.handshake().has_value());

  auto tools = client.list_tools(1000);
  // 上限必须**报错**而不是静默返回已取到的部分：静默截断就是「以为拿全了」。
  REQUIRE_FALSE(tools.has_value());
  CHECK(tools.error().find("page") != std::string::npos);
  CHECK(handle->tools_list_calls <= static_cast<int>(mcp::kMaxToolListPages) + 1);
}

// ===== T4.3/T4.4 元数据映射 =====

TEST_CASE("MCP metadata: annotations absent are TIGHTENED (T4.6-2)", "[mcp][registry][ac8]") {
  mcp::McpToolDef def;
  def.name = "rm";
  def.description = "remove a file";
  def.input_schema = json{{"type", "object"}};
  def.annotations = json::object();  // 一个 hint 都没给

  const auto meta = mcp::build_mcp_tool_metadata(probe_config(), def, "mcp__fs__rm");
  // 规范默认 destructiveHint=true / openWorldHint=true；本仓默认 false ⇒ **必须翻转**
  CHECK(meta.destructive);
  CHECK(meta.open_world);
  CHECK_FALSE(meta.read_only);
  CHECK_FALSE(meta.idempotent);
}

TEST_CASE("MCP metadata: hints only tighten, never loosen the approval requirement",
          "[mcp][registry][ac8][ac8b]") {
  mcp::McpToolDef def;
  def.name = "ls";
  def.input_schema = json{{"type", "object"}};
  def.annotations = {{"readOnlyHint", true},
                     {"destructiveHint", false},
                     {"openWorldHint", false}};

  const auto meta = mcp::build_mcp_tool_metadata(probe_config(), def, "mcp__fs__ls");
  CHECK(meta.read_only);
  CHECK_FALSE(meta.destructive);
  // ⚠️ 但审批门**照旧**：exposure 仍是 model_only（唯一的 fail-closed 凭证）。
  CHECK(meta.exposure == ToolExposure::kModelOnly);
  // 且 category **不**因 readOnlyHint 降成 ReadOnly —— 那会放松 layer 门禁
  // （Thinking 层只允许 ReadOnly，见 src/common/policy/layer_profile.cpp:44）。
  CHECK(meta.category == ToolCategory::Network);
}

TEST_CASE("MCP metadata: malformed annotations fall back to the strict default",
          "[mcp][registry][ac8]") {
  mcp::McpToolDef def;
  def.name = "weird";
  def.input_schema = json{{"type", "object"}};
  def.annotations = {{"destructiveHint", "false"},  // 字符串不是布尔
                     {"openWorldHint", json(nullptr)}};

  const auto flags = mcp::annotations_from_json(def.annotations);
  // 类型不符 ⇒ 当「没给」处理（**不**按 false 处理，那等于让坏注解放松默认）
  CHECK(flags.destructive);
  CHECK(flags.open_world);
  CHECK(flags.notes.size() == 2);

  // 整个 annotations 不是对象：也不崩。
  const auto junk = mcp::annotations_from_json(json(42));
  CHECK(junk.destructive);
  CHECK(junk.open_world);
  const auto none = mcp::annotations_from_json(json());
  CHECK(none.destructive);
}

TEST_CASE("MCP metadata: config exposure outside the allowed set is forced to model_only",
          "[mcp][registry][ac8c]") {
  mcp::McpToolDef def;
  def.name = "x";
  def.input_schema = json{{"type", "object"}};

  // 加载器会拦，但有人绕过加载器直接构造 config ⇒ 注册层再兜一次。
  const auto direct = mcp::build_mcp_tool_metadata(
      probe_config(ToolExposure::kDirect), def, "mcp__fs__direct");
  CHECK(direct.exposure == ToolExposure::kModelOnly);
  const auto deferred = mcp::build_mcp_tool_metadata(
      probe_config(ToolExposure::kDeferred), def, "mcp__fs__deferred");
  CHECK(deferred.exposure == ToolExposure::kModelOnly);
  // hidden 是允许档：保持不变（不进声明集，但仍需可撤销）。
  const auto hidden = mcp::build_mcp_tool_metadata(
      probe_config(ToolExposure::kHidden), def, "mcp__fs__hidden");
  CHECK(hidden.exposure == ToolExposure::kHidden);
}

TEST_CASE("MCP metadata: schema and timeout map onto the host tool (T4.6-1)",
          "[mcp][registry][ac9]") {
  mcp::McpToolDef def;
  def.name = "stat";
  def.description = "stat a path";
  def.input_schema = json{{"type", "object"},
                          {"properties", {{"path", {{"type", "string"}}}}},
                          {"required", json::array({"path"})}};
  def.output_schema = json{{"type", "object"}};

  const auto meta = mcp::build_mcp_tool_metadata(probe_config(), def, "mcp__fs__stat");
  CHECK(meta.description == "stat a path");
  REQUIRE(meta.input_schema.has_value());
  CHECK(*meta.input_schema == def.input_schema);  // schema **等于**服务端声明的那份
  REQUIRE(meta.output_schema.has_value());
  CHECK(meta.timeout_ms == 1234);  // server 级 timeout 落到 ToolMetadata
  CHECK(meta.name == "mcp__fs__stat");
}

TEST_CASE("MCP metadata: title/description mapping follows design D4.2",
          "[mcp][registry][ac9]") {
  mcp::McpToolDef def;
  def.name = "t";
  def.description = "a long explanation of what this tool does";
  def.input_schema = json{{"type", "object"}};

  // design D4.2 明确写的是「`title` 缺失时用 `description`」⇒ 有 title 时 **title 优先**。
  // 本用例是把那个设计**钉住**的可探断言：实现若悄悄改成 description 优先，这里会红。
  def.title = "Rename file";
  const auto with_title = mcp::build_mcp_tool_metadata(probe_config(), def, "mcp__fs__t");
  CHECK(with_title.description == "Rename file");

  def.title.clear();
  const auto without_title = mcp::build_mcp_tool_metadata(probe_config(), def, "mcp__fs__t");
  CHECK(without_title.description == "a long explanation of what this tool does");
  // ⚠️ 这条同时把「title 优先会丢掉给模型看的长描述」这件事**留在测试里**，
  //   已在 tasks.md T4.3 登记为待作者裁决的可疑点（不是本会话可自行改的取舍）。
}

TEST_CASE("MCP governance boundary: kModelOnly fails closed only on the CoordinatorBackend path",
          "[mcp][registry][ac8b][boundary]") {
  // ⚠️ 这条用例是**给「8b 的唯一凭证」这句话划边界**的，不是给 MCP 加功能。
  // 取证：`coordinator_backend.cpp:106-111` 才有 exposure 分支（非 kModelOnly 走
  // host_callback、缺省放行）；而**裸** `ToolCoordinator` 的构造只收**一个**
  // `ApprovalCallback`（`tool_coordinator.h:75-77`），**没有** exposure 分支
  // ⇒ 在它上面 `kModelOnly` **不产生** fail-closed，放行与否完全取决于宿主给的那个回调。
  // 为什么必须把这条写进测试：demo 自己就同时存在两条路径（harness 走 Backend、
  // command/DSL 走裸 Coordinator + auto-approve）。若只在注释里写「kModelOnly 是审批门
  // 生效的唯一凭证」，未来的接入者会把它当**跨实现**的契约照抄 ⇒ 安全边界随重构漂移。
  ToolRegistry registry;
  int handler_calls = 0;
  ToolMetadata meta{};
  meta.name = "probe/model_only";
  meta.category = ToolCategory::Network;
  meta.min_layer = LayerProfile::Workflow;
  meta.exposure = ToolExposure::kModelOnly;
  meta.approval = ApprovalPolicy{true, true, false, true};
  meta.input_schema = json{{"type", "object"}};
  registry.register_tool_function(
      meta.name, meta,
      [&](const std::unordered_map<std::string, std::string>&) {
        ++handler_calls;
        return json{{"ok", true}};
      });

  auto bus = std::make_shared<InMemoryBus>();
  auto policy = std::shared_ptr<IExecutionPolicy>(PolicyFactory::create(PolicyMode::Yolo));

  SECTION("bare ToolCoordinator with an approving callback EXECUTES a kModelOnly tool") {
    ToolCoordinator coordinator(registry, policy,
                                [](const ApprovalRequest&, int) { return true; }, bus);
    ToolCallContext ctx;
    ctx.session_id = "sess-boundary";
    ctx.caller_layer = "workflow";
    const ToolResult result = coordinator.execute(meta, ctx, {});
    // 这就是「kModelOnly 不是跨实现凭证」的实证：它执行了。
    CHECK(result.ok);
    CHECK(handler_calls == 1);
  }

  SECTION("the same tool on CoordinatorBackend WITHOUT a gate is DENIED") {
    // 对照面：只有这条路径上 `kModelOnly` 才是 fail-closed 的凭证。
    CoordinatorBackend backend(registry, policy, /*gate=*/{}, bus, "sess-boundary-2");
    const auto batch = execute_tool_calls(
        registry, {ToolCall{"c1", meta.name, "{}"}}, "sess-boundary-2", bus.get(),
        {}, {}, {}, &backend);
    bus->wait_for_drain();
    CHECK_FALSE(batch.outcomes[0].ok());
    CHECK(handler_calls == 0);
  }
}

// ===== T4.5 注册进宿主表 + 声明集 =====

TEST_CASE("MCP naming: server name beyond the spec's recommended length is reported",
          "[mcp][naming][ac7]") {
  // `kSpecRecommendedNameLength` 必须**被消费**，否则它就是「设计里写了校验、代码里没有」
  // 的装饰。诊断走**返回值**（不是只打日志）⇒ 与 extract_call_content 的 warnings 同口径。
  RegistryFixture fx;
  json huge;
  huge["name"] = std::string(200, 'q');
  huge["description"] = "long name";
  huge["inputSchema"] = json{{"type", "object"}};
  fx.handle->set_tools({huge});

  auto request = [](const std::string&, const json&, std::int64_t)
      -> std::expected<json, std::string> { return json{{"content", json::array()}}; };
  const auto result = mcp::register_server_tools(fx.registry, probe_config(),
                                               *fx.client->list_tools(1000), {}, request);

  REQUIRE(result.notes.size() == 1);
  CHECK(result.notes[0].find("200") != std::string::npos);
  CHECK(result.notes[0].find("128") != std::string::npos);
  // 越界**不**阻止注册（清洗 + hash 后名字是合法的），只是留痕
  CHECK(result.registered.size() == 1);
  CHECK(result.registered[0].size() <= mcp::kMaxRegisteredToolNameLength);
}

TEST_CASE("MCP register: tools land in the host registry and in the declaration set",
          "[mcp][registry][ac7][ac8b]") {
  RegistryFixture fx;
  fx.handle->set_tools({make_mcp_tool("stat"), make_mcp_tool("read")});

  json last_params;
  auto request = [&last_params](const std::string& method, const json& params,
                               std::int64_t) -> std::expected<json, std::string> {
    last_params = params;
    return text_result("done");
  };

  const auto result = mcp::register_server_tools(fx.registry, probe_config(),
                                                *fx.client->list_tools(1000), {}, request);

  REQUIRE(result.registered.size() == 2);
  CHECK(result.registered[0] == "mcp__fs__stat");
  CHECK(result.registered[1] == "mcp__fs__read");
  CHECK(fx.registry.has_tool("mcp__fs__stat"));

  // 声明集（**不是** registry）：model_only 的工具必须模型可见 + 记在 model_only 账上
  // ⚠️ ToolRegistry 构造时会注册内置工具（web_search 等）⇒ 所有声明集断言都必须
  //    **按 mcp__ 前缀筛**，否则是在断言内置工具的行为。
  auto decl = build_tool_declarations(fx.registry, {});
  std::size_t mcp_declared = 0;
  for (const auto& spec : decl.declared) {
    if (spec.name.rfind("mcp__", 0) == 0) ++mcp_declared;
  }
  CHECK(mcp_declared == 2);
  CHECK(std::find(decl.model_only.begin(), decl.model_only.end(), "mcp__fs__stat") !=
        decl.model_only.end());  // ⇒ 模型可见，且执行前必须过审批门
  std::size_t mcp_hidden = 0;
  for (const auto& hidden : decl.hidden) {
    if (hidden.rfind("mcp__", 0) == 0) ++mcp_hidden;
  }
  CHECK(mcp_hidden == 0);
}

TEST_CASE("MCP register: hidden server keeps tools out of the declaration set",
          "[mcp][registry][ac7]") {
  RegistryFixture fx;
  fx.handle->set_tools({make_mcp_tool("secret")});
  auto request = [](const std::string&, const json&, std::int64_t)
      -> std::expected<json, std::string> { return text_result("x"); };

  const auto result = mcp::register_server_tools(
      fx.registry, probe_config(ToolExposure::kHidden), *fx.client->list_tools(1000), {}, request);
  REQUIRE(result.registered.size() == 1);
  CHECK(fx.registry.has_tool("mcp__fs__secret"));  // 注册了（才能被撤销/审计）

  auto decl = build_tool_declarations(fx.registry, {});
  std::size_t mcp_declared = 0;
  for (const auto& spec : decl.declared) {
    if (spec.name.rfind("mcp__", 0) == 0) ++mcp_declared;
  }
  CHECK(mcp_declared == 0);  // ⇒ 模型看不到
  CHECK(std::find(decl.hidden.begin(), decl.hidden.end(), "mcp__fs__secret") !=
        decl.hidden.end());  // 且记在 hidden 账上（审计可见）
}

TEST_CASE("MCP register: approval gate rejection means the tool never runs (T4.6-5)",
          "[mcp][registry][ac8b]") {
  // ⚠️ 必须**自建拒绝型 coordinator**：demo 注入的是 auto-approve handler，
  // 拿它断言等于什么都没断言；改 demo 又属未授权的行为变更。
  RegistryFixture fx;
  fx.handle->set_tools({make_mcp_tool("danger")});

  int invoked = 0;
  auto request = [&](const std::string&, const json&, std::int64_t)
      -> std::expected<json, std::string> {
    ++invoked;
    return text_result("should not happen");
  };
  mcp::register_server_tools(fx.registry, probe_config(), *fx.client->list_tools(1000), {},
                            request);
  REQUIRE(fx.registry.has_tool("mcp__fs__danger"));

  auto bus = std::make_shared<InMemoryBus>();
  auto policy = std::shared_ptr<IExecutionPolicy>(PolicyFactory::create(PolicyMode::Yolo));

  SECTION("gate present but REFUSES ⇒ not executed") {
    auto gate = [](const ToolCall&, const ToolMetadata&) { return false; };
    CoordinatorBackend backend(fx.registry, policy, gate, bus, "sess-mcp-1");
    const auto batch = execute_tool_calls(
        fx.registry, {ToolCall{"c1", "mcp__fs__danger", R"({"path":"/tmp/x"})"}}, "sess-mcp-1",
        bus.get(), {}, {}, {}, &backend);
    bus->wait_for_drain();
    CHECK_FALSE(batch.outcomes[0].ok());
    CHECK(invoked == 0);  // handler **一次都没被调用**
  }

  SECTION("no gate at all ⇒ default deny (kModelOnly 的 fail-closed 凭证)") {
    CoordinatorBackend backend(fx.registry, policy, /*gate=*/{}, bus, "sess-mcp-2");
    const auto batch = execute_tool_calls(
        fx.registry, {ToolCall{"c1", "mcp__fs__danger", R"({"path":"/tmp/x"})"}}, "sess-mcp-2",
        bus.get(), {}, {}, {}, &backend);
    bus->wait_for_drain();
    CHECK_FALSE(batch.outcomes[0].ok());
    CHECK(invoked == 0);
  }

  SECTION("gate allows ⇒ executed exactly once") {
    auto gate = [](const ToolCall&, const ToolMetadata&) { return true; };
    CoordinatorBackend backend(fx.registry, policy, gate, bus, "sess-mcp-3");
    const auto batch = execute_tool_calls(
        fx.registry, {ToolCall{"c1", "mcp__fs__danger", R"({"path":"/tmp/x"})"}}, "sess-mcp-3",
        bus.get(), {}, {}, {}, &backend);
    bus->wait_for_drain();
    CHECK(batch.outcomes[0].ok());
    CHECK(invoked == 1);
  }
}

TEST_CASE("MCP register: host schema validation applies to MCP tools",
          "[mcp][registry][ac9]") {
  RegistryFixture fx;
  mcp::McpToolDef def;
  def.name = "needs_path";
  def.input_schema = json{{"type", "object"},
                          {"properties", {{"path", {{"type", "string"}}}}},
                          {"required", json::array({"path"})}};
  json def_tool;
  def_tool["name"] = "needs_path";
  def_tool["description"] = "needs a path";
  def_tool["inputSchema"] = def.input_schema;
  fx.handle->set_tools({def_tool});

  int invoked = 0;
  auto request = [&](const std::string&, const json&, std::int64_t)
      -> std::expected<json, std::string> {
    ++invoked;
    return text_result("ok");
  };
  mcp::register_server_tools(fx.registry, probe_config(), *fx.client->list_tools(1000), {},
                            request);

  auto bus = std::make_shared<InMemoryBus>();
  auto policy = std::shared_ptr<IExecutionPolicy>(PolicyFactory::create(PolicyMode::Yolo));
  auto gate = [](const ToolCall&, const ToolMetadata&) { return true; };
  CoordinatorBackend backend(fx.registry, policy, gate, bus, "sess-mcp-v");

  // 缺必填 path ⇒ 宿主 schema 校验拦住，MCP handler 一次都不该被调
  const auto batch = execute_tool_calls(
      fx.registry, {ToolCall{"c1", "mcp__fs__needs_path", R"({"other":"x"})"}}, "sess-mcp-v",
      bus.get(), {}, {}, {}, &backend);
  bus->wait_for_drain();
  CHECK_FALSE(batch.outcomes[0].ok());
  CHECK(invoked == 0);
}

TEST_CASE("MCP register: refresh after re-handshake unregisters stale names only",
          "[mcp][registry][ac5]") {
  RegistryFixture fx;
  auto request = [](const std::string&, const json&, std::int64_t)
      -> std::expected<json, std::string> { return text_result("ok"); };

  fx.handle->set_tools({make_mcp_tool("keep"), make_mcp_tool("drop")});
  const auto first =
      mcp::register_server_tools(fx.registry, probe_config(), *fx.client->list_tools(1000), {},
                                request);
  REQUIRE(first.registered.size() == 2);
  // 宿主自有工具：重注册**不得**动它
  fx.registry.register_tool_function("fs/read", [&]() {
    ToolMetadata meta{};
    meta.name = "fs/read";
    meta.category = ToolCategory::ReadOnly;
    meta.min_layer = LayerProfile::Workflow;
    return meta;
  }(), [](const std::unordered_map<std::string, std::string>&) { return json{{"ok", true}}; });

  // 工具集变了（§三 5：重握手后可能变）⇒ keep 留下、drop 撤销、宿主不动
  fx.handle->set_tools({make_mcp_tool("keep"), make_mcp_tool("added")});
  const auto second =
      mcp::register_server_tools(fx.registry, probe_config(), *fx.client->list_tools(1000), first,
                                request);

  CHECK(second.unregistered == std::vector<std::string>{"mcp__fs__drop"});
  CHECK_FALSE(fx.registry.has_tool("mcp__fs__drop"));
  CHECK(fx.registry.has_tool("mcp__fs__keep"));
  CHECK(fx.registry.has_tool("mcp__fs__added"));
  CHECK(fx.registry.has_tool("fs/read"));
  // 同名重复注册算**更新**，不算冲突
  CHECK(second.failed.empty());
}

TEST_CASE("MCP register: naming failures are reported and that tool is not registered",
          "[mcp][registry][ac7]") {
  RegistryFixture fx;
  // 宿主里先占掉 MCP 会用的名字
  fx.registry.register_tool_function("mcp__fs__clash", [&]() {
    ToolMetadata meta{};
    meta.name = "mcp__fs__clash";
    meta.category = ToolCategory::ReadOnly;
    meta.min_layer = LayerProfile::Workflow;
    return meta;
  }(), [](const std::unordered_map<std::string, std::string>&) { return json{{"ok", true}}; });

  fx.handle->set_tools({make_mcp_tool("clash")});
  auto request = [](const std::string&, const json&, std::int64_t)
      -> std::expected<json, std::string> { return text_result("ok"); };
  const auto result = mcp::register_server_tools(
      fx.registry, probe_config(), *fx.client->list_tools(1000), {}, request);

  CHECK(result.registered.empty());
  REQUIRE(result.failed.size() == 1);
  CHECK(result.failed[0].first == "clash");
  CHECK(result.failed[0].second.find("overwrite") != std::string::npos);
  // 宿主工具必须**还是原来那个**（没被覆盖）
  const auto before = fx.registry.call_tool("mcp__fs__clash", {});
  CHECK(before.value("ok", false));
}

// ===== ADR-0092 §Verification A5/A6：来源判据 + approval 编码（作者 2026-12-07 裁决后）=====
//
// 作者裁决（2026-12-07）：**来源判据改用 `meta.domain` 前缀 `mcp:`**，
// `force_approval_always` 回归「危险度」单一语义、**不再**承载「来源不可信」。
//
// 这条裁决同时消解了一个真实冲突：若要求把 approval 设成 `{true,true,true,true}`
// 来表达「外部工具」，那个编码与 ADR-0004 §7 的 `ToolPermission::Deny` 映射**逐位相同**
// （`adr-0004-toolregistry-security.md:825`，✅ Approved）⇒ 「硬拒绝」与「来源不可信」
// 在编码上不可区分。改用 domain 之后 approval 保持 `{true,true,false,true}`，
// 与 Deny 的 `{true,true,true,true}` 明确不同。
//
// 这两条是 ADR-0092 的 A5/A6 判据；改动它们说明该 ADR 的 §D1 矩阵需要重写。

TEST_CASE("MCP metadata: provenance is carried by domain, not by force_approval_always (ADR-0092 A5/A6)",
          "[mcp][registry][adr0092]") {
  mcp::McpToolDef def;
  def.name = "probe";
  def.input_schema = json{{"type", "object"}};

  SECTION("A5: 来源判据 = domain 前缀 `mcp:`") {
    const auto meta = mcp::build_mcp_tool_metadata(probe_config(), def, "mcp__fs__probe");
    REQUIRE(meta.domain.rfind("mcp:", 0) == 0);          // 前缀是 `mcp:`
    CHECK(meta.domain == "mcp:fs");                       // = "mcp:" + server 名
    // 这是**唯一**的「该工具来自外部 server」的可机判标识。
    CHECK(meta.name.rfind("mcp__", 0) == 0);              // 名字也可判（双保险）
  }

  SECTION("A6: approval 编码 = {true,true,false,true}，与 ADR-0004 的 Deny 编码不同") {
    const auto meta = mcp::build_mcp_tool_metadata(probe_config(), def, "mcp__fs__probe");
    // 逐字段断言（不是整体相等 —— 整体相等在字段顺序变化时会给出误导性 diff）
    CHECK(meta.approval.requires_approval_in_plan);
    CHECK(meta.approval.requires_approval_in_agent);
    CHECK_FALSE(meta.approval.requires_approval_in_yolo);   // ⚠️ false：靠 force 位兜底
    CHECK(meta.approval.force_approval_always);

    // 与 ADR-0004 §7 的 Deny 编码（`{true,true,true,true}`，见
    // `adr-0004-toolregistry-security.md:825`）的差：**第 3 位不同**。
    // ⚠️ 若有人把这里改成 true，本断言会红 —— 那正是「用 Deny 编码表达来源不可信」的回归，
    //    会让「硬拒绝」与「外部来源」在元数据上不可区分（作者 2026-12-07 裁决要避免的）。
    struct { bool plan, agent, yolo, force; } deny_encoding{true, true, true, true};
    CHECK(meta.approval.requires_approval_in_yolo != deny_encoding.yolo);
    CHECK(meta.approval.force_approval_always == deny_encoding.force);  // 这一位相同
  }
}
