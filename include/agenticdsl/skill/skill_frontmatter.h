// include/agenticdsl/skill/skill_frontmatter.h
// Agent Skills **frontmatter 规范化**（Pi #57 / 3.2c）。
//
// 背景：baseline #57「技能只注入 name/description/path，全文按需加载」。
// 「启动只注入 name/description/path」已在 Phase 2.1 尾巴落地（`request_assembly.cpp` 的
// `<available_skills>` 段）；本头补的是 **frontmatter 四键的规范化解析**：
//   - `name` / `description`：注入用（已落地，本头提供**公共**解析点，避免各处各写一份）；
//   - `allowed-tools`：技能**执行期**的工具白名单（接到 `SkillCapability::allowed_tools`
//     ⇒ 子进程里越权 `call_tool` 被拒 —— 执行侧的检查已在
//     `src/modules/skill_interpreter/skill_interpreter.cpp` 的 `dispatch_call_tool`）；
//   - `disable-model-invocation`：`true` ⇒ 该技能**不注入**模型的 skills 段
//     （模型看不见；仍可被宿主显式调用）。
//
// 解析口径：**行级 `key: value`**（与 `src/modules/cognitive/skill_compiler.cpp` 的既有
// frontmatter 解析同构，不引入 YAML 依赖）；`allowed-tools` 接受
// `a, b` 与 `[a, b]` 两种写法（Agent Skills 生态两种都在用）。
#pragma once

#include <string>
#include <vector>

namespace agenticdsl {

/// 技能的 frontmatter 字段（规范化后的结果）。
struct SkillFrontmatter {
  std::string name;         ///< `name:`（缺省空 ⇒ 调用方回退到目录名）
  std::string description;  ///< `description:`（缺省空）
  std::vector<std::string> allowed_tools;  ///< `allowed-tools:` 解析后的工具名列表
  /// 是否**显式声明**了 `allowed-tools`（空列表 ≠ 未声明 —— 前者是「不许用任何工具」）。
  bool has_allowed_tools = false;
  /// `disable-model-invocation: true` ⇒ 该技能不注入模型的 skills 段。
  bool disable_model_invocation = false;
};

namespace skill_frontmatter_detail {

inline std::string trim(std::string v) {
  while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
  while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r')) v.pop_back();
  if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') ||
                        (v.front() == '\'' && v.back() == '\''))) {
    v = v.substr(1, v.size() - 2);
  }
  return v;
}

inline bool is_truthy(const std::string& v) {
  std::string lowered = v;
  for (auto& c : lowered) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return lowered == "true" || lowered == "yes" || lowered == "1";
}

/// `a, b` / `[a, b]` / `a b` ⇒ 工具名列表。
inline std::vector<std::string> split_tools(std::string raw) {
  // 先剥掉 YAML 列表的方括号
  if (raw.size() >= 2 && raw.front() == '[' && raw.back() == ']') {
    raw = raw.substr(1, raw.size() - 2);
  }
  std::vector<std::string> out;
  std::string item;
  auto flush = [&]() {
    const std::string trimmed = trim(item);
    if (!trimmed.empty()) out.push_back(trimmed);
    item.clear();
  };
  for (const char c : raw) {
    if (c == ',' || c == ' ' || c == '\t') {
      flush();
    } else {
      item.push_back(c);
    }
  }
  flush();
  return out;
}

}  // namespace skill_frontmatter_detail

/// 解析 SKILL.md / `*.skill.md` 的 frontmatter。
///
/// frontmatter 块 = 文件**首行**为 `---` ⇒ 到下一个 `---` 行之前（不含）。
/// 无 frontmatter / 首行不是 `---` ⇒ 返回默认值（各字段为空 / false）。
inline SkillFrontmatter parse_skill_frontmatter(const std::string& content) {
  using namespace skill_frontmatter_detail;
  SkillFrontmatter fm;
  if (content.rfind("---", 0) != 0) return fm;
  const std::size_t end = content.find("\n---", 3);
  if (end == std::string::npos) return fm;
  const std::string block = content.substr(3, end - 3);

  std::size_t pos = 0;
  while (pos <= block.size()) {
    const std::size_t nl = block.find('\n', pos);
    const std::string line =
        block.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
    const std::size_t colon = line.find(':');
    if (colon != std::string::npos) {
      const std::string key = trim(line.substr(0, colon));
      const std::string value = trim(line.substr(colon + 1));
      if (key == "name") {
        fm.name = value;
      } else if (key == "description") {
        fm.description = value;
      } else if (key == "allowed-tools" || key == "allowed_tools") {
        fm.allowed_tools = split_tools(value);
        fm.has_allowed_tools = true;
      } else if (key == "disable-model-invocation" || key == "disable_model_invocation") {
        fm.disable_model_invocation = is_truthy(value);
      }
    }
    if (nl == std::string::npos) break;
    pos = nl + 1;
  }
  return fm;
}

}  // namespace agenticdsl
