// tests/test_project_trust.cpp
// 功能描述：项目信任判定核心（Pi 对齐 Phase 4.3 / #60 #61）—— design D2/D3/D4 的判据
//
// 判据来源：`openspec/changes/2026-12-07-phase4-session-ux-trust/` 的
//   proposal `## Acceptance` AC-4 / AC-5、design D2（接口）/ D3（默认不信任）/ D4（用户级落盘）。
//
// 本文件的 4 组断言（对应 tasks.md T1.1）：
//   ① `find_project_root` 用 `.git` 锚点；找不到 ⇒ `nullopt`
//   ② 决策顺序：CLI > 已存决策 > 询问；**非交互 + 无已存 ⇒ kUntrusted**（不挂起）
//   ③ 持久化往返；**文件损坏 ⇒ 当作"无已存决策"**（不静默信任）
//   ④ hermetic HOME：测试不得写真实 `$HOME`
//
// ⚠️ **行为变更的锚点**：默认值是 **kUntrusted**（design D3）。若有人把它改成 kTrusted，
//    ② 与 ③ 会红 —— 那正是"默认信任 = 门控不存在"的回归。
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07

#include "catch_amalgamated.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>

#include "common/trust/project_trust.h"

namespace fs = std::filesystem;
using agenticdsl::trust::Decision;
using agenticdsl::trust::find_project_root;
using agenticdsl::trust::load_saved_decision;
using agenticdsl::trust::resolve_project_trust;
using agenticdsl::trust::save_decision;

namespace {

class TempDir {
 public:
  TempDir() {
    std::random_device rd;
    base_ = fs::temp_directory_path() /
            ("hydraforge-trust-" + std::to_string(rd()));
    fs::create_directories(base_);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(base_, ec);
  }
  const fs::path& path() const { return base_; }

  fs::path make_dir(const std::string& rel) const {
    const fs::path full = base_ / rel;
    fs::create_directories(full);
    return full;
  }
  void write(const std::string& rel, const std::string& content) const {
    const fs::path full = base_ / rel;
    fs::create_directories(full.parent_path());
    std::ofstream out(full);
    out << content;
  }
  fs::path operator/(const std::string& rel) const { return base_ / rel; }

 private:
  fs::path base_;
};

/// 临时把 HOME 指向测试目录（信任落点是 `$HOME/.hydraforge/trust.json`）。
/// ⚠️ 没有它，测试会写真实 `$HOME` —— 污染开发机且让测试互相干扰
///    （AGENTS.md 已记录过同类事故）。
class ScopedHome {
 public:
  explicit ScopedHome(const fs::path& home) {
    const char* prev = std::getenv("HOME");
    if (prev != nullptr) prev_ = prev;
    ::setenv("HOME", home.string().c_str(), 1);
  }
  ~ScopedHome() {
    if (prev_.has_value()) {
      ::setenv("HOME", prev_->c_str(), 1);
    } else {
      ::unsetenv("HOME");
    }
  }

 private:
  std::optional<std::string> prev_;
};

}  // namespace

// ==================== ① find_project_root：`.git` 锚点 ====================

TEST_CASE("project trust: project root is anchored on .git", "[trust][d2]") {
  TempDir tmp;

  SECTION("工作目录本身有 .git ⇒ 返回它") {
    const fs::path repo = tmp.make_dir("repo/.git");
    REQUIRE(find_project_root(repo.parent_path()) == fs::weakly_canonical(repo.parent_path()));
  }

  SECTION("工作目录在子目录 ⇒ 向上找到最近的 .git") {
    tmp.make_dir("repo/.git");
    const fs::path deep = tmp.make_dir("repo/src/modules/deep");
    REQUIRE(find_project_root(deep) == fs::weakly_canonical(tmp / "repo"));
  }

  SECTION("嵌套仓库 ⇒ 取**最近**的那个（不是最外层）") {
    tmp.make_dir("outer/.git");
    const fs::path inner = tmp.make_dir("outer/inner/.git");
    REQUIRE(find_project_root(inner.parent_path()) ==
            fs::weakly_canonical(inner.parent_path()));
  }

  SECTION("找不到 .git ⇒ nullopt（失败即不信任，不是失败即信任）") {
    const fs::path no_repo = tmp.make_dir("plain/dir");
    REQUIRE_FALSE(find_project_root(no_repo).has_value());
  }

  SECTION("工作目录不存在 ⇒ nullopt（不抛）") {
    REQUIRE_FALSE(find_project_root(tmp / "does-not-exist").has_value());
  }
}

// ==================== ② 决策顺序：CLI > 已存 > 询问 ====================

TEST_CASE("project trust: resolution order is CLI over saved over asking", "[trust][d3]") {
  TempDir tmp;
  ScopedHome home(tmp.make_dir("home"));
  const fs::path repo = tmp.make_dir("repo/.git");
  const fs::path root = repo.parent_path();

  SECTION("没有 CLI 也没有已存决策 + 非交互 ⇒ kUntrusted（默认不信任）") {
    REQUIRE(resolve_project_trust(root, /*cli_override=*/std::nullopt,
                                  /*interactive=*/false) == Decision::kUntrusted);
  }

  SECTION("CLI 显式 trusted ⇒ trusted") {
    REQUIRE(resolve_project_trust(root, Decision::kTrusted, /*interactive=*/false) ==
            Decision::kTrusted);
  }

  SECTION("CLI 显式 untrusted ⇒ untrusted") {
    REQUIRE(resolve_project_trust(root, Decision::kUntrusted, /*interactive=*/false) ==
            Decision::kUntrusted);
  }

  SECTION("已存 trusted + 无 CLI ⇒ trusted（即使非交互）") {
    save_decision(root, Decision::kTrusted);
    REQUIRE(resolve_project_trust(root, std::nullopt, /*interactive=*/false) ==
            Decision::kTrusted);
  }

  SECTION("CLI 覆盖已存决策（CLI 优先）") {
    save_decision(root, Decision::kTrusted);
    REQUIRE(resolve_project_trust(root, Decision::kUntrusted, /*interactive=*/false) ==
            Decision::kUntrusted);
  }

  SECTION("决策是**按项目根**存的，不串项目") {
    save_decision(root, Decision::kTrusted);
    const fs::path other = tmp.make_dir("other/.git").parent_path();
    REQUIRE(resolve_project_trust(other, std::nullopt, /*interactive=*/false) ==
            Decision::kUntrusted);
  }
}

// ==================== ③ 持久化：往返 + 损坏不信任 ====================

TEST_CASE("project trust: persistence round-trips and never trusts on corruption",
          "[trust][d4]") {
  TempDir tmp;
  const fs::path home = tmp.make_dir("home");
  ScopedHome scoped(home);
  const fs::path root = tmp.make_dir("repo/.git").parent_path();

  SECTION("落点是用户级 ~/.hydraforge/trust.json（不是项目内）") {
    save_decision(root, Decision::kTrusted);
    const fs::path expected = home / ".hydraforge" / "trust.json";
    REQUIRE(fs::exists(expected));
    // ⚠️ 反向断言：项目内**不得**出现信任文件
    REQUIRE_FALSE(fs::exists(root / ".hydraforge" / "trust.json"));
  }

  SECTION("写入后可读回") {
    save_decision(root, Decision::kTrusted);
    const auto loaded = load_saved_decision(root);
    REQUIRE(loaded.has_value());
    REQUIRE(*loaded == Decision::kTrusted);
  }

  SECTION("覆盖写：后写覆盖前写") {
    save_decision(root, Decision::kTrusted);
    save_decision(root, Decision::kUntrusted);
    const auto loaded = load_saved_decision(root);
    REQUIRE(loaded.has_value());
    REQUIRE(*loaded == Decision::kUntrusted);
  }

  SECTION("无记录 ⇒ nullopt（不是 untrusted —— 两者语义不同）") {
    REQUIRE_FALSE(load_saved_decision(root).has_value());
  }

  SECTION("文件损坏（非法 JSON）⇒ nullopt，且解析路径**不静默信任**") {
    save_decision(root, Decision::kTrusted);
    std::ofstream out(home / ".hydraforge" / "trust.json");
    out << "{ this is not json";
    out.close();

    REQUIRE_FALSE(load_saved_decision(root).has_value());
    // 关键：损坏时走"无已存决策"分支 ⇒ 非交互下是**不信任**
    REQUIRE(resolve_project_trust(root, std::nullopt, /*interactive=*/false) ==
            Decision::kUntrusted);
  }

  SECTION("合法 JSON 但结构不对（projects 不是对象）⇒ nullopt") {
    std::ofstream out(home / ".hydraforge" / "trust.json");
    out << R"({"version": 1, "projects": 42})";
    out.close();
    REQUIRE_FALSE(load_saved_decision(root).has_value());
  }

  SECTION("未知 decision 字面量 ⇒ nullopt（不猜）") {
    std::ofstream out(home / ".hydraforge" / "trust.json");
    out << R"({"version": 1, "projects": {")" << root.string()
        << R"(": {"decision": "maybe", "at": "2026-12-07T00:00:00Z"}}})";
    out.close();
    REQUIRE_FALSE(load_saved_decision(root).has_value());
  }
}

// ==================== ④ 交互询问分支（不真读 stdin，靠注入的 responder） ====================

TEST_CASE("project trust: asking is a callback, not a stdin read", "[trust][d3]") {
  TempDir tmp;
  ScopedHome home(tmp.make_dir("home"));
  const fs::path root = tmp.make_dir("repo/.git").parent_path();

  SECTION("交互 + 无已存 ⇒ 询问回调被调用，结果被采纳") {
    int asked = 0;
    const auto decision = resolve_project_trust(
        root, std::nullopt, /*interactive=*/true,
        [&asked](const fs::path&) {
          ++asked;
          return Decision::kTrusted;
        });
    REQUIRE(asked == 1);
    REQUIRE(decision == Decision::kTrusted);
  }

  SECTION("交互但回调返回 untrusted ⇒ untrusted") {
    const auto decision = resolve_project_trust(
        root, std::nullopt, /*interactive=*/true,
        [](const fs::path&) { return Decision::kUntrusted; });
    REQUIRE(decision == Decision::kUntrusted);
  }

  SECTION("非交互 ⇒ **不调用**询问回调（不挂起、不猜）") {
    int asked = 0;
    const auto decision = resolve_project_trust(
        root, std::nullopt, /*interactive=*/false,
        [&asked](const fs::path&) {
          ++asked;
          return Decision::kTrusted;
        });
    REQUIRE(asked == 0);
    REQUIRE(decision == Decision::kUntrusted);
  }

  SECTION("CLI 已给 ⇒ 不询问（CLI 优先）") {
    int asked = 0;
    const auto decision = resolve_project_trust(
        root, Decision::kUntrusted, /*interactive=*/true,
        [&asked](const fs::path&) {
          ++asked;
          return Decision::kTrusted;
        });
    REQUIRE(asked == 0);
    REQUIRE(decision == Decision::kUntrusted);
  }
}
