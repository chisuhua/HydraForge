// src/common/utils/path_expansion.h
// `~` 展开（用户路径约定 → 真实路径）的**单一实现**。
//
// 背景：config.json 里 persist_dir 写作 "~/.hydraforge/sessions/"（用户可读路径），
// 但库内有两个消费方（ChatSession / SessionManager）各自处理 ⇒ 其中一处漏展开就会在
// **当前工作目录**下写出字面 `~/` 目录（demo 实测：cwd 出现 `~/.hydraforge/sessions/`）。
// 本头提供唯一实现，各消费方共用，避免再次分叉。
//
// 语义（刻意保守）：
//   - 路径不以 `~` 开头 ⇒ 原样返回；
//   - `~` 或 `~/...` ⇒ 把 `~` 替换为 `$HOME`；
//   - `~user/...` ⇒ **不展开**（指定用户 home 与 `$HOME` 语义不同，宁可不猜）；
//   - `$HOME` 未设置/为空 ⇒ 原样返回（调用方随后按字面路径处理，不静默改写到别处）。
#pragma once

#include <cstdlib>
#include <string>

namespace agenticdsl {

/// @brief 把路径开头的 `~` 展开为 `$HOME`（见文件头语义表）。
inline std::string expand_home_path(const std::string& path) {
  if (path.empty() || path[0] != '~') return path;
  // `~user` 形式不按 HOME 展开（语义不同，避免误展开成 $HOME + "user/..."）。
  if (path.size() > 1 && path[1] != '/') return path;
  const char* home = std::getenv("HOME");
  if (!home || home[0] == '\0') return path;
  return std::string(home) + path.substr(1);
}

}  // namespace agenticdsl
