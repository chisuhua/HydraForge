// tests/support/stream_redaction_bench.cpp
// 功能描述：脱敏闸口的**自身开销**基准（change 2026-12-10-stream-redaction-gate，AC-6）
//
// 为什么单独测「自身」而不是端到端比值：端到端比值会被 bus / sink 的 IO 成本**稀释**
// （oracle 咨询指出：总耗时里下游占大头 ⇒ 比值趋近 1.0，看不出闸口的真实代价）⇒
// 主门槛取「闸口自身」，端到端比值只作参考。
//
// 输出（stdout）：`blocks=1000 bytes=64 total_us=<x> per_block_us=<x>`
// 退出码：0 正常；2 用法错误。
#include <chrono>
#include <cstdio>
#include <string>

#include "agenticdsl/contract/i_stream_redactor.h"
#include "common/utils/stream_redactor.h"

int main(int argc, char** argv) {
  const int blocks = (argc > 1) ? std::atoi(argv[1]) : 1000;
  const int bytes = (argc > 2) ? std::atoi(argv[2]) : 64;
  if (blocks <= 0 || bytes <= 0) {
    std::fprintf(stderr, "usage: stream_redaction_bench [blocks] [bytes]\n");
    return 2;
  }

  // 载荷里放一个**会命中**的形态（sk- 前缀）⇒ 测的是「有命中」这条更贵的路径
  std::string chunk(static_cast<std::size_t>(bytes), 'x');
  chunk.replace(0, 6, "sk-abc");

  auto redactor = agenticdsl::make_minimal_credential_redactor();
  agenticdsl::RedactionContext ctx{"bench", true, agenticdsl::SensitivityBasis::kExplicitTrue};

  // 预热（避免首次调用的一次性开销进测量）
  for (int i = 0; i < 100; ++i) {
    std::string c = chunk;
    redactor->redact(c, ctx);
  }

  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < blocks; ++i) {
    std::string c = chunk;
    redactor->redact(c, ctx);
  }
  const auto t1 = std::chrono::steady_clock::now();

  const double total_us =
      static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()) / 1000.0;
  std::printf("blocks=%d bytes=%d total_us=%.1f per_block_us=%.3f\n", blocks, bytes, total_us,
              total_us / blocks);
  return 0;
}
