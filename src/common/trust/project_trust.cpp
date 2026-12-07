// src/common/trust/project_trust.cpp
// 功能描述：项目信任判定实现（Pi 对齐 Phase 4.3 / #60 #61）
//
// 实现要点（与 header 的三条硬约束对应）：
//   1. 顺序严格：CLI → 已存 → 询问（不可交互则不询问，直接不信任）
//   2. 落点用户级：`$HOME/.hydraforge/trust.json`；键 = 项目根的 **weakly_canonical** 路径
//   3. 失败即不信任：无记录 / 损坏 / 结构不对 / 字面量未知 全部折成 `nullopt`
//
// 为什么用 `weakly_canonical` 而不是 `absolute`：同一项目经符号链接或 `..` 访问会得到
// 不同的 `absolute` 串 ⇒ 信任记录会"认不出自己"。`weakly_canonical` 在路径不存在时也能工作
// （不抛），这正是我们要的（判定发生在加载资源**之前**，项目根可能存在也可能不存在）。
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07
#include "common/trust/project_trust.h"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

#include "nlohmann/json.hpp"

namespace agenticdsl {
namespace trust {
namespace {

constexpr const char* kTrustFileName = "trust.json";
constexpr int kSchemaVersion = 1;

/// 当前时间的 ISO-8601 UTC 串（精确到秒）—— 决策**时间**随记录一起落盘
/// （proposal 的 What Changes 第 2 条：「记录内容 = 决策 + 决策时间」）。
/// 格式与仓内既有实现一致（`compliance_decorator.cpp` / `registry_filesystem.cpp`）。
std::string now_iso8601() {
  const auto now = std::chrono::system_clock::now();
  const std::time_t t = std::chrono::system_clock::to_time_t(now);
  std::tm tm_utc{};
  gmtime_r(&t, &tm_utc);
  char buf[32] = {0};
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
  return std::string(buf);
}

std::filesystem::path home_dir() {
  const char* home = std::getenv("HOME");
  if (home == nullptr || *home == '\0') return {};
  return std::filesystem::path(home);
}

std::string canonical_key(const std::filesystem::path& project_root) {
  std::error_code ec;
  auto normalized = std::filesystem::weakly_canonical(project_root, ec);
  if (ec) {
    // 规范化失败 ⇒ 退回 absolute（仍比原样字符串稳定）
    normalized = std::filesystem::absolute(project_root, ec);
    if (ec) return project_root.string();
  }
  return normalized.string();
}

/// 读整个文件；失败 ⇒ 空串（调用方按"损坏"处理）。
std::string read_whole_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

}  // namespace

std::string default_trust_file_path() {
  const auto home = home_dir();
  if (home.empty()) return {};
  return (home / ".hydraforge" / kTrustFileName).string();
}

std::optional<std::filesystem::path> find_project_root(
    const std::filesystem::path& work_dir) {
  std::error_code ec;
  if (!std::filesystem::exists(work_dir, ec) || ec) return std::nullopt;

  auto current = std::filesystem::weakly_canonical(work_dir, ec);
  if (ec) return std::nullopt;

  // 向上逐级找 `.git`（文件或目录都认：worktree 的 `.git` 是文件）。
  // ⚠️ 不在文件系统根之上继续（`path::parent_path()` 在根上返回自身 ⇒ 必须显式判等）。
  while (true) {
    if (std::filesystem::exists(current / ".git", ec) && !ec) {
      return current;
    }
    const auto parent = current.parent_path();
    if (parent.empty() || parent == current) return std::nullopt;
    current = parent;
  }
}

std::optional<Decision> load_saved_decision(const std::filesystem::path& project_root) {
  const std::string path = default_trust_file_path();
  if (path.empty()) return std::nullopt;  // HOME 未设置 ⇒ 无记录

  const std::string raw = read_whole_file(path);
  if (raw.empty()) return std::nullopt;  // 不存在 / 空文件 ⇒ 无记录

  const auto root = nlohmann::json::parse(raw, nullptr, /*allow_exceptions=*/false);
  if (root.is_discarded() || !root.is_object()) return std::nullopt;  // 非法 JSON

  // version 只做前向兼容的最小判断：缺失视为 1；不是整数 ⇒ 当作结构不对。
  if (root.contains("version")) {
    if (!root["version"].is_number_integer()) return std::nullopt;
  }

  if (!root.contains("projects") || !root["projects"].is_object()) return std::nullopt;

  const std::string key = canonical_key(project_root);
  const auto& projects = root["projects"];
  if (!projects.contains(key)) return std::nullopt;
  const auto& entry = projects[key];
  if (!entry.is_object()) return std::nullopt;
  if (!entry.contains("decision") || !entry["decision"].is_string()) return std::nullopt;

  const auto literal = entry["decision"].get<std::string>();
  if (literal == "trusted") return Decision::kTrusted;
  if (literal == "untrusted") return Decision::kUntrusted;
  return std::nullopt;  // 未知字面量 ⇒ **不猜**
}

bool save_decision(const std::filesystem::path& project_root, Decision decision) {
  const std::string path = default_trust_file_path();
  if (path.empty()) return false;  // 无 HOME ⇒ 无处可存（不崩，调用方按未持久化处理）

  // 先读已有内容（保留其它项目的记录）—— 读失败/损坏 ⇒ 以空表重建，
  // 这不会静默"信任"任何东西，只是丢掉无法解析的旧表。
  nlohmann::json root = nlohmann::json::object();
  const std::string raw = read_whole_file(path);
  if (!raw.empty()) {
    auto parsed = nlohmann::json::parse(raw, nullptr, /*allow_exceptions=*/false);
    if (!parsed.is_discarded() && parsed.is_object() && parsed.contains("projects") &&
        parsed["projects"].is_object()) {
      root = parsed;
    }
  }
  if (!root.contains("version")) root["version"] = kSchemaVersion;
  if (!root.contains("projects") || !root["projects"].is_object()) {
    root["projects"] = nlohmann::json::object();
  }

  root["projects"][canonical_key(project_root)] = {
      {"decision", decision == Decision::kTrusted ? "trusted" : "untrusted"},
      {"at", now_iso8601()}};

  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) return false;
  out << root.dump(2) << '\n';
  out.flush();
  return static_cast<bool>(out);
}

Decision resolve_project_trust(const std::filesystem::path& project_root,
                               std::optional<Decision> cli_override,
                               bool interactive,
                               const AskFn& ask) {
  // ① CLI 优先（含显式 untrusted）
  if (cli_override.has_value()) return *cli_override;

  // ② 已存决策
  if (auto saved = load_saved_decision(project_root); saved.has_value()) return *saved;

  // ③ 询问 —— 但**只在可交互时**；否则不信任（不挂起、不猜）
  //    回调返回 `nullopt` = 拿不到答复 ⇒ 同样不信任（安全语义一致；
  //    但调用方可据 `nullopt` 决定**不落盘** —— 环境故障不是用户决策）。
  if (interactive && ask) {
    if (const auto answer = ask(project_root); answer.has_value()) return *answer;
  }

  return Decision::kUntrusted;
}

bool is_path_within_project(const std::filesystem::path& candidate,
                            const std::filesystem::path& project_root) {
  if (candidate.empty() || project_root.empty()) return false;
  std::error_code ec;
  const auto canon_candidate = std::filesystem::weakly_canonical(candidate, ec);
  if (ec) return false;
  const auto canon_root = std::filesystem::weakly_canonical(project_root, ec);
  if (ec) return false;

  // 逐段比较（不用字符串前缀 —— `/repo2` 不能算作 `/repo` 之内；
  // `/repo/plugins/x.so` 的 `/` 前导也挡住了 `..` 退出的情形）。
  auto c = canon_candidate.begin();
  for (auto r = canon_root.begin(); r != canon_root.end(); ++r, ++c) {
    if (c == canon_candidate.end()) return false;  // root 比 candidate 长 ⇒ 不可能在内
    if (*c != *r) return false;
  }
  return true;  // candidate == root，或 root 是其真前缀（按路径段）
}

}  // namespace trust
}  // namespace agenticdsl
