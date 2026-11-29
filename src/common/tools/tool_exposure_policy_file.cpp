// src/common/tools/tool_exposure_policy_file.cpp
// 工具暴露度策略文件加载（1.4b2）。设计依据见同名 .h。
#include "common/tools/tool_exposure_policy_file.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

namespace agenticdsl {
namespace {

bool parse_exposure(const std::string& text, ToolExposure& out) {
  if (text == "direct") { out = ToolExposure::kDirect; return true; }
  if (text == "deferred") { out = ToolExposure::kDeferred; return true; }
  if (text == "hidden") { out = ToolExposure::kHidden; return true; }
  return false;
}

}  // namespace

std::string default_tool_exposure_policy_path() {
  const char* home = std::getenv("HOME");
  if (home == nullptr || *home == '\0') return {};
  return (std::filesystem::path(home) / ".hydraforge" / "tools.json").string();
}

ToolExposurePolicyLoadResult load_tool_exposure_policy_file(const std::string& path) {
  ToolExposurePolicyLoadResult out;
  if (path.empty()) return out;  // 无路径 ⇒ 无策略（非错误）

  std::error_code ec;
  if (!std::filesystem::exists(path, ec) || ec) {
    return out;  // 文件不存在 ⇒ 空策略
  }
  out.file_exists = true;

  std::ifstream in(path);
  if (!in.is_open()) {
    out.ok = false;
    out.error = "tool exposure policy: cannot open " + path;
    return out;
  }

  nlohmann::json j;
  try {
    in >> j;
  } catch (const std::exception& e) {
    out.ok = false;
    out.error = "tool exposure policy: invalid JSON in " + path + ": " + e.what();
    return out;
  }

  if (!j.is_object()) {
    out.ok = false;
    out.error = "tool exposure policy: root must be an object (" + path + ")";
    return out;
  }

  if (j.contains("version")) {
    const int version = j.value("version", 1);
    if (version != 1) {
      out.ok = false;
      out.error = "tool exposure policy: unsupported version " + std::to_string(version) +
                  " (supported: 1) in " + path;
      return out;
    }
  }

  // tools: { "<name|prefix>": {"exposure": "direct|deferred|hidden"} }
  if (j.contains("tools")) {
    if (!j["tools"].is_object()) {
      out.ok = false;
      out.error = "tool exposure policy: 'tools' must be an object (" + path + ")";
      return out;
    }
    for (auto it = j["tools"].begin(); it != j["tools"].end(); ++it) {
      if (!it.value().is_object() || !it.value().contains("exposure")) {
        out.ok = false;
        out.error = "tool exposure policy: tools." + it.key() +
                    " must be {\"exposure\": \"direct|deferred|hidden\"} (" + path + ")";
        return out;
      }
      const std::string text = it.value()["exposure"].get<std::string>();
      ToolExposure exposure{};
      if (!parse_exposure(text, exposure)) {
        out.ok = false;
        out.error = "tool exposure policy: unknown exposure '" + text + "' for tools." +
                    it.key() + " (" + path + ")";
        return out;
      }
      out.policy.exposure_rules.emplace_back(it.key(), exposure);
    }
  }

  // exclude: ["<name|prefix>", ...]
  if (j.contains("exclude")) {
    if (!j["exclude"].is_array()) {
      out.ok = false;
      out.error = "tool exposure policy: 'exclude' must be an array (" + path + ")";
      return out;
    }
    for (const auto& item : j["exclude"]) {
      if (!item.is_string()) {
        out.ok = false;
        out.error = "tool exposure policy: 'exclude' entries must be strings (" + path + ")";
        return out;
      }
      out.policy.excludes.push_back(item.get<std::string>());
    }
  }

  return out;
}

}  // namespace agenticdsl
