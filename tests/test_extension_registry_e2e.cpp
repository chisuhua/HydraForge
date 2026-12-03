// tests/test_extension_registry_e2e.cpp
// 文件头注释
// 功能描述：扩展面（Pi #53）的 **E2E 腿** —— 真实 `PluginLoader` 加载一个真实 `.so` 插件，
//          插件经 canonical ABI `pdk_register_extension`（ADR-0069 §8.3）向**宿主注入**的
//          `IExtensionRegistry` 订阅 5 类事件 + 注册一个 `transform_context`。
//
//          与单元测试（test_extension_registry.cpp）的分工：单元测试锁定**语义**，
//          本文件锁定**接线**（loader dlsym + 转发 + 宿主注入 ⇒ 插件的订阅真的生效）。
//
//          断言要点（防假绿）：
//          - 只断言「注册成功」不够 ⇒ 必须**真的派发**事件并观测插件侧的命中计数；
//          - 「未注入 registry ⇒ 零行为变化」必须单独验证（否则「订阅成功」可能来自
//            插件自己 new 了一个 registry）。
//
//          生命周期注意：扩展 handler 是插件 `.so` 内的可调用体 ⇒ registry 必须**先于**
//          loader 析构（loader 析构会 dlclose）⇒ 声明顺序 loader → registry。
//
// 设计依据：include/agenticdsl/contract/iextension_registry.h + ADR-0069 §8.1/§8.3
// 作者：AgenticDSL / pi-alignment phase 3.2b
// 最后修改日期：2026-12-03

#include "catch_amalgamated.hpp"

#include <dlfcn.h>

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "agenticdsl/contract/iextension_registry.h"
#include "agenticdsl/contract/llm_protocol.h"
#include "agenticdsl/plugin/plugin_loader.h"
#include "common/extensions/extension_registry.h"
#include "common/tools/command_registry.h"
#include "common/tools/registry.h"

using namespace agenticdsl;

namespace {

/// 插件路径白名单：把 `.so` 所在目录加入 HYDRAFORGE_PLUGIN_PATH（与 hook E2E 同模式）。
void ensure_plugin_path_env() {
  static const bool initialized = [] {
    const std::filesystem::path so(TEST_EXT_PROBE_SO_PATH);
    setenv("HYDRAFORGE_PLUGIN_PATH", so.parent_path().string().c_str(), 1);
    return true;
  }();
  (void)initialized;
}

/// 打开**同一个**已加载对象（同路径 ⇒ 同一 handle ⇒ 同一份全局状态）取探针符号。
struct Probe {
  void* handle = nullptr;
  int (*count_for)(const char*) = nullptr;
  int (*transform_hits)() = nullptr;
  int (*provider_calls)() = nullptr;

  explicit Probe(const char* so_path) {
    handle = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) return;
    count_for = reinterpret_cast<int (*)(const char*)>(dlsym(handle, "pdk_probe_count_for"));
    transform_hits = reinterpret_cast<int (*)()>(dlsym(handle, "pdk_probe_transform_hits"));
    provider_calls = reinterpret_cast<int (*)()>(dlsym(handle, "pdk_probe_provider_calls"));
  }
  ~Probe() {
    // 不 dlclose：loader 负责卸载（这里只是借用同一对象的符号）。
  }
  int count(const std::string& topic) const {
    return count_for == nullptr ? -1 : count_for(topic.c_str());
  }
  int transforms() const { return transform_hits == nullptr ? -1 : transform_hits(); }
  int providers() const { return provider_calls == nullptr ? -1 : provider_calls(); }
};

}  // namespace

TEST_CASE("plugin extension registration is rejected when the host injects no registry",
          "[extension][pi53][e2e]") {
  ensure_plugin_path_env();
  hydraforge::PluginLoader loader;   // 声明在前 ⇒ 后于 registry 析构（dlclose 顺序）
  ExtensionRegistry registry;
  ToolRegistry tools;

  // 故意**不**注入 ⇒ loader 只打 WARN，不调用插件的注册符号（零行为变化）。
  const bool loaded = loader.load_so(TEST_EXT_PROBE_SO_PATH, tools);
  REQUIRE(loaded);
  REQUIRE(loader.any_loaded_plugin_exports_extension());
  // 宿主侧 registry 没有收到任何订阅 ⇒ 插件没有自建 registry（ADR-0069 §8.1）。
  REQUIRE(registry.event_subscription_count() == 0);
  REQUIRE(registry.context_transform_count() == 0);
}

TEST_CASE("plugin subscribes five event classes and one context transform through the host registry",
          "[extension][pi53][e2e]") {
  ensure_plugin_path_env();
  hydraforge::PluginLoader loader;
  ExtensionRegistry registry;
  ToolRegistry tools;
  loader.set_extension_registry(&registry);

  REQUIRE(loader.load_so(TEST_EXT_PROBE_SO_PATH, tools));
  REQUIRE(loader.any_loaded_plugin_exports_extension());

  // 插件经 canonical ABI 注册了 5 个事件订阅 + 1 个上下文变换器。
  REQUIRE(registry.event_subscription_count() == 5);
  REQUIRE(registry.context_transform_count() == 1);

  Probe probe(TEST_EXT_PROBE_SO_PATH);
  REQUIRE(probe.count_for != nullptr);

  // 派发 5 类事件（session / turn / message / tool / model）⇒ 插件侧命中计数各 +1。
  const char* topics[] = {"session.start", "turn.start", "message.assembled",
                          "tool.before_call", "model.selected"};
  for (const char* topic : topics) {
    const int before = probe.count(topic);
    REQUIRE(before >= 0);
    ExtensionEvent event;
    event.topic = topic;
    event.payload = nlohmann::json::object();
    registry.dispatch_extension_event(event);
    REQUIRE(probe.count(topic) == before + 1);
  }

  // transform_context：插件剔除 role=="system" 的消息。
  std::vector<ChatMessage> messages;
  messages.emplace_back("system", "you are a helpful assistant");
  messages.emplace_back("user", "hello");
  const int hits_before = probe.transforms();
  registry.transform_context(messages);
  REQUIRE(probe.transforms() == hits_before + 1);
  REQUIRE(messages.size() == 1);
  REQUIRE(messages[0].role == "user");
}

TEST_CASE("plugin registers tool, command and provider through the unified object",
          "[extension][pi52][e2e]") {
  ensure_plugin_path_env();
  hydraforge::PluginLoader loader;
  ExtensionRegistry registry;
  ToolRegistry tools;
  CommandRegistry commands;
  registry.set_tool_registry(&tools);
  registry.set_command_registry(&commands);
  loader.set_extension_registry(&registry);

  REQUIRE(loader.load_so(TEST_EXT_PROBE_SO_PATH, tools));

  // 工具：落在**宿主**的工具注册表（与既有 `pdk_register_tools` 同一份存储）。
  REQUIRE(tools.has_tool("test/ext_probe/echo"));
  const auto called = tools.call_tool("test/ext_probe/echo", {{"text", "hi"}});
  REQUIRE(called["echoed"] == true);

  // 命令：落在**宿主**的命令注册表。
  const auto resolved = commands.resolve_command("/ext-probe");
  REQUIRE(resolved.has_value());
  REQUIRE(resolved->description == "probe command");

  // provider：统一注册面注册的工厂被 loader 的 create_llm_provider **真的用上**
  // （探针工厂只计数 ⇒ 计数 +1 即证明走的是统一路径而非 legacy 符号）。
  Probe probe(TEST_EXT_PROBE_SO_PATH);
  REQUIRE(probe.provider_calls != nullptr);
  const int before = probe.providers();
  const auto provider = loader.create_llm_provider("test.ext_probe", nullptr);
  REQUIRE(provider == nullptr);          // 探针不实现真实 provider
  REQUIRE(probe.providers() == before + 1);
}
