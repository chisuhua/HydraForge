// tests/test_helpers/repo_paths.h
// 仓库内路径解析 helper —— 替代硬编码绝对路径（/workspace/project/HydraForge/...）。
//
// 背景（2026-11-28）：多个测试把源码/构建产物路径写死成旧 checkout 路径，
//   仓库迁址后直接失败（如 test_g3_knowledge_base 的行数约束用例
//   REQUIRE(file.is_open()) 必红），CI 在别的 checkout 上同样会踩。
//
// 来源：CMake 注入两个宏（tests/CMakeLists.txt）：
//   HYDRAFORGE_SOURCE_DIR = PROJECT_SOURCE_DIR（仓库根，含 src/ pdk/ lib/）
//   HYDRAFORGE_BUILD_DIR  = CMAKE_BINARY_DIR （构建根，PDK .so 在 <build>/pdk/<name>/）
// 非 CMake 编译时回退到 __FILE__ 推导（tests/ 上一级 = 仓库根）。
#pragma once

#include <filesystem>
#include <string>

#ifndef HYDRAFORGE_SOURCE_DIR
#define HYDRAFORGE_SOURCE_DIR ""
#endif
#ifndef HYDRAFORGE_BUILD_DIR
#define HYDRAFORGE_BUILD_DIR ""
#endif

namespace agenticdsl::test {

// 仓库根（源码树）
inline std::string repo_root() {
  std::string s = HYDRAFORGE_SOURCE_DIR;
  if (!s.empty()) return s;
  // 回退: __FILE__ = <repo>/tests/test_x.cpp → parent.parent = repo
  return std::filesystem::path(__FILE__).parent_path().parent_path().string();
}

// 构建根（PDK .so 所在）
inline std::string build_root() {
  std::string s = HYDRAFORGE_BUILD_DIR;
  if (!s.empty()) return s;
  // 回退: <repo>/build（历史默认布局）
  return (std::filesystem::path(repo_root()) / "build").string();
}

// PDK plugin 目录：<build>/pdk/<plugin_name>/
inline std::string plugin_dir(const std::string& plugin_name) {
  return (std::filesystem::path(build_root()) / "pdk" / plugin_name).string() + "/";
}

// PDK plugin 动态库全路径
inline std::string plugin_so(const std::string& plugin_name, const std::string& file_name) {
  return (std::filesystem::path(plugin_dir(plugin_name)) / file_name).string();
}

// 仓库内源文件全路径（相对仓库根）
inline std::string repo_file(const std::string& relative) {
  return (std::filesystem::path(repo_root()) / relative).string();
}

}  // namespace agenticdsl::test
