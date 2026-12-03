// tests/test_plugins/ext_probe/ext_probe.cpp
// 文件头注释
// 功能描述：**测试专用**的扩展面探针插件（Pi #53 的 E2E 腿）。
//
//          它模拟一个真实扩展：经 canonical ABI `pdk_register_extension`（ADR-0069 §8.3）
//          向**宿主注入**的 `IExtensionRegistry` 订阅 5 类事件（session / turn / message /
//          tool / model）+ 注册一个 `transform_context` 变换器（剔除 system 消息）。
//
//          可观测性：handler 命中计数写在插件内的全局变量里，测试用 `dlopen` 拿到
//          **同一个**已加载对象（同一路径 ⇒ 同一 handle ⇒ 同一份全局状态）后
//          经 `pdk_probe_count_for` 读取 ⇒ 不需要文件 / 管道等进程外通道。
//
// 设计依据：include/agenticdsl/contract/iextension_registry.h（canonical ABI 声明）
// 作者：AgenticDSL / pi-alignment phase 3.2b
// 最后修改日期：2026-12-03

#include <agenticdsl/contract/iextension_registry.h>
#include <agenticdsl/contract/itool_registry.h>
#include <agenticdsl/plugin/plugin_info.h>

#include <cstring>
#include <map>
#include <string>

namespace {

/// 每个主题的命中次数（测试读）。
std::map<std::string, int>& probe_counts() {
  static std::map<std::string, int> counts;
  return counts;
}

/// 变换器命中次数。
int g_transform_hits = 0;

}  // namespace

// --- pdk_plugin_info（loader 必需；ABI 版本必须与宿主一致）---
extern "C" const hydraforge::PluginInfo pdk_plugin_info = {
    hydraforge::CURRENT_ABI_VERSION,
    "test.ext_probe",
    0, 1, 0,
    "Extension surface probe (tests only)",
    "extension_probe",
    ""
};

// --- pdk_register_tools（loader 必需；本插件不注册工具 ⇒ 空实现）---
extern "C" void pdk_register_tools(::agenticdsl::IToolRegistry& /*registry*/) {}

// --- pdk_register_extension：canonical ABI（ADR-0069 §8.3）---
extern "C" void pdk_register_extension(::agenticdsl::IExtensionRegistry& registry) {
  // 5 类事件各订阅一个 handler（session / turn / message / tool / model）。
  const char* topics[] = {"session.start", "turn.start", "message.assembled",
                           "tool.before_call", "model.selected"};
  for (const char* topic : topics) {
    registry.subscribe_extension_event(
        topic, [topic](::agenticdsl::ExtensionEvent& event) {
          probe_counts()[event.topic] += 1;
          (void)topic;
        });
  }

  // transform_context：剔除 role=="system" 的消息（Pi #53 的「剔除指定消息」）。
  registry.subscribe_context_transform(
      [](std::vector<::agenticdsl::ChatMessage>& messages) {
        ++g_transform_hits;
        for (auto it = messages.begin(); it != messages.end();) {
          if (it->role == "system") {
            it = messages.erase(it);
          } else {
            ++it;
          }
        }
      });
}

// --- 测试探针（读插件内计数）---
extern "C" int pdk_probe_count_for(const char* topic) {
  if (topic == nullptr) return 0;
  const auto it = probe_counts().find(topic);
  return it == probe_counts().end() ? 0 : it->second;
}

extern "C" int pdk_probe_transform_hits() { return g_transform_hits; }
