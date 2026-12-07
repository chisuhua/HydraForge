// src/common/utils/credential_scan.h
// 功能描述：凭证形态扫描（**只告警，不改内容**）—— Pi 对齐 Phase 4.3 / baseline #64。
//
// 背景：会话内容会被写到两处可分享的落盘面（`--mode json` 的 stdout 与会话 JSONL），
// 用户把它们贴进 issue / 复制给别人时，里面的 API key 会一起泄漏。本模块在**写之前**
// 扫一遍，命中就向 stderr 报一次，**落盘内容逐字节不变**（自动脱敏会破坏回放与可审计性）。
//
// 边界（写死，别在别处把它读大）：
//   1. 这不是 DLP，也不是「识别所有凭据」。覆盖的形态只有下面 `Kind` 那几类；
//      Bearer 头 / 口令 / 自研格式**不在**覆盖内 —— 扫描器不猜。
//   2. 告警文本**MUST NOT**回显命中内容：只报「种类 + 偏移 + 位置描述」。
//      否则告警日志自己变成新的泄漏面。
//   3. 命中数不参与任何判定（不阻断、不改 exit code）。
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07
#pragma once

#include <cstddef>
#include <mutex>
#include <ostream>
#include <set>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

namespace agenticdsl {
namespace credential {

/// 覆盖的凭证形态（保守集合：只收「前缀 + 足够长」这类低误报的）。
enum class Kind {
  kOpenAiStyleKey,    // `sk-` + ≥16 位 [A-Za-z0-9_-]（OpenAI / DeepSeek / Anthropic `sk-ant-`）
  kGitHubToken,       // `ghp_` / `gho_` / `ghu_` / `ghs_` / `ghr_` / `github_pat_` + ≥16 位
  kAwsAccessKeyId,    // `AKIA` + 16 位 [A-Z0-9]
  kSlackToken,        // `xoxa-` / `xoxb-` / `xoxp-` / `xoxr-` / `xoxs-` + ≥10 位
  kPrivateKeyBlock,   // `-----BEGIN ... PRIVATE KEY-----`
};

/// 一次命中：`offset` / `length` 指向**输入串**里被命中的区间。
struct Finding {
  Kind kind{Kind::kOpenAiStyleKey};
  std::size_t offset{0};
  std::size_t length{0};
};

/// 人类可读的种类名（用于告警；不含命中内容）。
const char* kind_name(Kind kind);

/// @brief 扫描一段文本。纯函数：不修改输入，返回按 `offset` 升序的命中列表。
std::vector<Finding> scan(std::string_view text);

/// @brief 去重告警器：同一种类**只报一次**（避免逐行刷屏）。
///
/// 线程安全（内部互斥）。默认写到 `std::cerr`；测试可注入 `std::ostream`。
class WarningSink {
 public:
  WarningSink();
  explicit WarningSink(std::ostream& out);

  /// @brief 观察一批命中；返回本次**新**报告的条数（已报告过的种类不再重复）。
  /// @param where 位置描述（文件路径 / 输出模式），会出现在告警里
  std::size_t observe(const std::vector<Finding>& findings, const std::string& where);

  /// @brief 换输出流（`nullptr` = 静音）。已报告的种类的去重状态**保留**。
  void set_stream(std::ostream* out);

 private:
  std::ostream* out_;
  std::mutex mutex_;
  /// 去重键 = (种类, 位置)：同一文件内同类只报一次；导出到**新文件**会再报一次
  /// （导出正是「分享面」，不该因为源文件已报过就静音）。
  std::set<std::pair<Kind, std::string>> reported_;
};

}  // namespace credential
}  // namespace agenticdsl
