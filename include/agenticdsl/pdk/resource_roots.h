// include/agenticdsl/pdk/resource_roots.h
// 功能描述：**资源发现目录**的可扩展约定（Pi #56 / 3.2b）。
//
// 问题（baseline #56）：资源目录是**硬编码**的
// （`<home>/.hydraforge/{prompts,skills}` + `<work_dir>/.hydraforge/{prompts,skills}`）
// ⇒ 宿主 / 插件**无法**把资源放到别处；用户想加一个模板目录只能改代码。
//
// 本头给出**约定**：
//   1. **默认目录**保持不变（用户级 + 项目级，项目级覆盖同名）；
//   2. **追加目录**（`ResourceRoot` 列表）由**宿主**注入 ⇒ 扫描顺序在默认目录**之后**
//      ⇒ 同名时**追加目录胜**（与「项目级覆盖用户级」同向）；
//   3. 追加目录可来自**环境变量**（`HYDRAFORGE_RESOURCE_DIRS`）⇒ 用户**不改代码**
//      即可让新目录被扫描；
//   4. 类别（`ResourceKind`）是**开放**的 ⇒ 新增资源类别（如 themes）不需要改本机制。
//
// 环境变量格式（`:` 分隔，每项 `kind=path` 或裸 `path`）：
//   `HYDRAFORGE_RESOURCE_DIRS=prompts=/opt/prompts:skills=/opt/skills`
//   `HYDRAFORGE_RESOURCE_DIRS=/opt/all`            ← 裸路径 ⇒ 作用于**全部**类别
//   kind 取值：`prompts` / `skills`（未知 kind ⇒ **忽略**，不报错）
//
// ⚠️ **主题（themes）**：本仓目前**没有** theme 的内容格式与消费者 ⇒ 未实现该类别；
//   但机制是 kind-可扩展的（新增类别只需在 `ResourceKind` 加一项 + 一处扫描函数）。
//
// header-only（纯字符串解析 + 值类型，无链接依赖）⇒ 任一层可用。
//
// 作者：AgenticDSL Pi 对齐 Phase 3（3.2b / baseline #56）
// 最后修改日期：2026-12-03
#pragma once

#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace hydraforge::pdk {

/// 资源类别（目录按类别分开）。
enum class ResourceKind {
  kPrompt,  ///< prompt 模板（`*.md` ⇒ `/name args`）
  kSkill,   ///< Agent Skills（`<skill>/SKILL.md`）
};

/// 一条追加的资源目录。
struct ResourceRoot {
  ResourceKind kind = ResourceKind::kPrompt;
  std::string path;

  bool operator==(const ResourceRoot& other) const {
    return kind == other.kind && path == other.path;
  }
};

/// 环境变量名（单一真源；宿主与测试都用它，避免拼写漂移）。
inline constexpr const char* kResourceRootsEnvVar = "HYDRAFORGE_RESOURCE_DIRS";

namespace detail {

inline bool kind_from_name(std::string_view name, ResourceKind& out) {
  if (name == "prompts" || name == "prompt") {
    out = ResourceKind::kPrompt;
    return true;
  }
  if (name == "skills" || name == "skill") {
    out = ResourceKind::kSkill;
    return true;
  }
  return false;   // 未知 kind ⇒ 忽略
}

}  // namespace detail

/// 解析 `kind=path` / 裸 `path` 形式的目录列表（`:` 分隔）。
///
/// - 裸路径 ⇒ 作用于**全部**类别；
/// - 未知 kind ⇒ **忽略**该项（不报错，容忍拼写错误与未来新增类别）；
/// - 空项 / 空路径 ⇒ 忽略。
inline std::vector<ResourceRoot> parse_resource_roots(std::string_view value) {
  std::vector<ResourceRoot> out;
  std::size_t start = 0;
  while (start <= value.size()) {
    const std::size_t sep = value.find(':', start);
    const std::string_view item =
        value.substr(start, sep == std::string_view::npos ? std::string_view::npos : sep - start);
    start = (sep == std::string_view::npos) ? value.size() + 1 : sep + 1;
    if (item.empty()) continue;

    const std::size_t eq = item.find('=');
    if (eq == std::string_view::npos) {
      // 裸路径 ⇒ 全部类别
      for (ResourceKind kind : {ResourceKind::kPrompt, ResourceKind::kSkill}) {
        out.push_back(ResourceRoot{kind, std::string(item)});
      }
      continue;
    }
    ResourceKind kind{};
    if (!detail::kind_from_name(item.substr(0, eq), kind)) continue;   // 未知 kind ⇒ 忽略
    const std::string_view path = item.substr(eq + 1);
    if (path.empty()) continue;
    out.push_back(ResourceRoot{kind, std::string(path)});
  }
  return out;
}

/// 从**环境变量**取追加目录（未设置 ⇒ 空列表）。
///
/// ⇒ 用户只要 `export HYDRAFORGE_RESOURCE_DIRS=...` 就让新目录被扫描，**不改代码**。
inline std::vector<ResourceRoot> resource_roots_from_env() {
  const char* raw = std::getenv(kResourceRootsEnvVar);
  if (raw == nullptr || *raw == '\0') return {};
  return parse_resource_roots(raw);
}

}  // namespace hydraforge::pdk
