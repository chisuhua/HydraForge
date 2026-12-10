// src/common/utils/stream_redactor.cpp
// 功能描述：最小凭证脱敏实现（change 2026-12-10-stream-redaction-gate）
#include "stream_redactor.h"

#include <algorithm>
#include <string>

#include "credential_scan.h"

namespace agenticdsl {

namespace {
// 遮蔽用的固定串：长度与原文无关（避免通过遮蔽后的长度反推原 token 长度）
constexpr char kMask[] = "***";
}  // namespace

bool MinimalCredentialRedactor::redact(std::string& chunk, const RedactionContext& /*ctx*/) {
  // ⚠️ 不做「敏感才扫」的短路：design D6 要求**有 redactor 时所有工具都过基础凭证扫描** ——
  // 否则「把工具显式标成 non-sensitive」就成了绕过扫描的捷径。
  const auto findings = credential::scan(chunk);
  if (findings.empty()) return true;  // 放行（原样）

  // 从后往前替换：避免前面的替换改变后面 hit 的 offset
  for (auto it = findings.rbegin(); it != findings.rend(); ++it) {
    if (it->length == 0) continue;
    if (it->offset + it->length > chunk.size()) continue;  // 防御：越界命中不处理
    chunk.replace(it->offset, it->length, kMask);
  }
  redacted_findings_ += findings.size();
  return true;  // 遮蔽后放行（拒绝只留给显式策略）
}

bool MinimalCredentialRedactor::on_stream_end(std::string& /*tail*/, const RedactionContext& /*ctx*/) {
  // 本实现不维护跨块 carry ⇒ 没有尾块要交
  return false;
}

std::unique_ptr<IStreamRedactor> make_minimal_credential_redactor() {
  return std::make_unique<MinimalCredentialRedactor>();
}

}  // namespace agenticdsl
