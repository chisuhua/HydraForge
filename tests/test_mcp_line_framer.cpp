// tests/test_mcp_line_framer.cpp
// 功能描述：MCP 换行分帧器守卫 —— CR / LF / CRLF 三种终止符 + 线性扫描 + 上限记账。
//          被测对象：src/common/mcp/mcp_line_framer.h（stdio transport 与 SSE 解析共用）。
// 覆盖的判据：AC-3（CRLF 跨块）、AC-4（扫描代价线性，不是「每来一块重扫一遍」）、
//             AC-5（一次读到多条完整消息）。
// 隔离性：不 spawn 进程、不打网络、不读写 $HOME。
// 作者：Phase 4.2 后续（MCP transport 加固）
// 最后修改日期：2026-12-06
#include "catch_amalgamated.hpp"

#include <chrono>
#include <string>
#include <vector>

#include "common/mcp/mcp_line_framer.h"

using agenticdsl::mcp::McpLineFramer;
using namespace std::chrono;

namespace {

/// 把分帧器里**全部**行取出来（跳过空行 —— stdio 侧的空行语义就是「跳过」）。
std::vector<std::string> drain_non_empty(McpLineFramer& framer) {
  std::vector<std::string> out;
  std::string line;
  while (framer.next_line(line)) {
    if (!line.empty()) out.push_back(line);
  }
  return out;
}

/// **旧写法**的对照实现（故意复刻已下线的 stdio 读循环）：
/// 每收到一块数据就对**整个缓冲区从头** find('\n')，且没有扫描偏移。
/// 它不是生产代码，是本测试用来给出「改动前代价」的**可复算数字**。
std::size_t legacy_scan_cost(const std::string& chunk, std::size_t chunks) {
  std::string buffer;
  std::size_t examined = 0;
  for (std::size_t i = 0; i < chunks; ++i) {
    buffer.append(chunk);
    const std::size_t newline = buffer.find('\n');
    examined += buffer.size();  // 从头扫了整块缓冲
    if (newline != std::string::npos) buffer.erase(0, newline + 1);
  }
  return examined;
}

/// 新实现的等价驱动：与真实读循环**同形**（每读一块就问一次「有整行了吗」）。
/// 只用来**计时**（不返回「扫过多少字节」—— 那是模型不是观测，不能当判据）。
void linear_scan_cost(const std::string& chunk, std::size_t chunks) {
  McpLineFramer framer;
  std::string line;
  for (std::size_t i = 0; i < chunks; ++i) {
    framer.append(chunk);
    (void)framer.next_line(line);
  }
}

/// 计时（取多次最小值 ⇒ 抗噪）。
template <typename Fn>
double best_ms(Fn&& fn) {
  double best = 1e18;
  for (int i = 0; i < 3; ++i) {
    const auto start = steady_clock::now();
    fn();
    const double ms =
        duration_cast<microseconds>(steady_clock::now() - start).count() / 1000.0;
    if (ms < best) best = ms;
  }
  return best;
}

}  // namespace

TEST_CASE("MCP framer: one append carrying several lines yields every line in order",
          "[mcp][framer][ac5]") {
  // AC-5：「一次读到 2+ 条完整消息 ⇒ 全部按序取回，不丢不重」。
  McpLineFramer framer;
  framer.append("{\"id\":1}\n{\"id\":2}\n{\"id\":3}\n");
  const auto lines = drain_non_empty(framer);
  REQUIRE(lines.size() == 3);
  CHECK(lines[0] == "{\"id\":1}");
  CHECK(lines[1] == "{\"id\":2}");
  CHECK(lines[2] == "{\"id\":3}");

  std::string line;
  CHECK_FALSE(framer.next_line(line));  // 没有更多行
}

TEST_CASE("MCP framer: LF, CRLF and CR are all line terminators", "[mcp][framer][ac2]") {
  McpLineFramer framer;
  framer.append("lf\ncrlf\r\ncr\r");
  const auto lines = drain_non_empty(framer);
  REQUIRE(lines.size() == 3);
  CHECK(lines[0] == "lf");
  CHECK(lines[1] == "crlf");
  CHECK(lines[2] == "cr");
}

TEST_CASE("MCP framer: CRLF already in the buffer is ONE terminator (no stray blank line)",
          "[mcp][framer][ac3]") {
  // 数据**同批**到达时能看出 CRLF ⇒ 按一个终止符处理 ⇒ 不多出空行。
  McpLineFramer framer;
  framer.append("a\r\nb\r\n");
  std::vector<std::string> raw;
  std::string line;
  while (framer.next_line(line)) raw.push_back(line);
  REQUIRE(raw.size() == 2);
  CHECK(raw[0] == "a");
  CHECK(raw[1] == "b");
}

TEST_CASE("MCP framer: CRLF split across chunks does not split one message into two",
          "[mcp][framer][ac3]") {
  // 一块结尾是 '\r'、下一块以 '\n' 开头 ⇒ 这是一条消息（不是两条），
  // 且不得凭空多出一条**空消息**（stdio 侧空行按「跳过」处理）。
  McpLineFramer framer;
  framer.append("{\"id\":1}\r");
  framer.append("\n{\"id\":2}\n");
  const auto lines = drain_non_empty(framer);
  REQUIRE(lines.size() == 2);
  CHECK(lines[0] == "{\"id\":1}");
  CHECK(lines[1] == "{\"id\":2}");
}

TEST_CASE("MCP framer: pending bytes are accounted and released as lines are taken",
          "[mcp][framer]") {
  McpLineFramer framer;
  framer.append("abc");
  CHECK(framer.pending_bytes() == 3);
  framer.append("def\n");
  CHECK(framer.pending_bytes() == 7);  // 还没取行 ⇒ 全部仍是「待成行」
  std::string line;
  REQUIRE(framer.next_line(line));
  CHECK(line == "abcdef");
  CHECK(framer.pending_bytes() == 0);
}

TEST_CASE("MCP framer: flush_line hands over an unterminated tail (SSE 用)", "[mcp][framer]") {
  McpLineFramer framer;
  framer.append("data: {\"a\":1}");
  std::string line;
  CHECK_FALSE(framer.next_line(line));  // 没有终止符 ⇒ 还不是一行
  REQUIRE(framer.flush_line(line));
  CHECK(line == "data: {\"a\":1}");
  CHECK_FALSE(framer.flush_line(line));  // 没有残余了
}

TEST_CASE("MCP framer: head_sample hands back the un-terminated region for diagnostics",
          "[mcp][framer]") {
  McpLineFramer framer;

  // 空缓冲 ⇒ 空样本（不能崩、不能返回历史残留）
  CHECK(framer.head_sample(120).empty());

  // 不足 max_bytes ⇒ 全给；超过 ⇒ 截到 max_bytes
  framer.append(std::string(5000, 'z'));
  CHECK(framer.head_sample(120).size() == 120);
  CHECK(framer.head_sample(120).find_first_of("z") == 0);
  CHECK(framer.head_sample(10000).size() == 5000);

  // 样本里**不得含行终止符**：未成行区按构造就没有终止符（有就该成行了）
  McpLineFramer framed;
  framed.append("first\nsecond-part-no-terminator");
  std::string line;
  REQUIRE(framed.next_line(line));
  CHECK(line == "first");
  const std::string tail = framed.head_sample(120);
  CHECK(tail == "second-part-no-terminator");
  CHECK(tail.find_first_of("\r\n") == std::string::npos);

  // CRLF 跨块留下的**空行**不影响样本口径（空行已被 next_line 交出去、不计入 pending）
  McpLineFramer split;
  split.append("m\r");
  REQUIRE(split.next_line(line));
  CHECK(line == "m");
  split.append("\nn\n");
  CHECK(split.head_sample(120).find('\r') == std::string::npos);
}

TEST_CASE("MCP framer: scanning cost is linear in bytes, not quadratic in chunk count",
          "[mcp][framer][ac4]") {
  // AC-4：一条 1 MiB 级别的消息被切成 ≥256 块 ⇒ 扫描代价必须与**块数无关**
  // （每个字节只被看一次），而不是「每来一块就从头重扫一遍」。
  //
  // 判据给的是**可复算的对照数字**：同一份数据、同一个机器，
  // 新写法 vs 旧写法（legacy_scan_cost 就是旧读循环的算法：
  // 每来一块就对整个缓冲区从头 find('\n')，且没有扫描偏移）。
  //
  // === 2026-12-14：负载敏感修正 ===
  // 修前实测（共享机 load ~21，20 轮挂 2 轮，**全部挂在下面 ②**）：
  // `new_many` 在忙时可从安静的 11ms 涨到 28~39ms（3.5×），而分母 `legacy_many`
  // 涨得不成比例 ⇒ 「两个**独立测量**的墙钟量相比」在共享机上**不是可测性质**
  // （与 `test_tool_parallel_execution` 的结论同源，见 e844cbde）。
  //
  // 修法（不放宽任何阈值，**放大被测差异**）：
  //  - `many` 块大小 4 KiB → 1 KiB（块数 1024 → 4096）：总量不变 ⇒ 新写法仍线性、
  //    耗时基本不变；旧写法是平方 ⇒ 分母涨约 4× ⇒ ② 的余量从 2.2× 提到 ~9×；
  //  - 删掉 ④（「4 MiB 不该超过 60ms」）—— 那是**机器速度预算**，共享机上不可测；
  //    数字仍由 INFO 打印，线性语义由 ①（同代码路径的比值，抗噪）承担。
  constexpr std::size_t kTotal = 4u * 1024u * 1024u;
  struct Case {
    std::size_t chunk_bytes;
    std::size_t chunks;
  };
  const Case few{64u * 1024u, kTotal / (64u * 1024u)};  // 64 块
  const Case many{1u * 1024u, kTotal / (1u * 1024u)};   // 4096 块（≥256 ✓）

  const std::string big(few.chunk_bytes, 'x');
  const std::string small(many.chunk_bytes, 'x');

  const double new_few = best_ms([&] { linear_scan_cost(big, few.chunks); });
  const double new_many = best_ms([&] { linear_scan_cost(small, many.chunks); });
  const double legacy_few = best_ms([&] { (void)legacy_scan_cost(big, few.chunks); });
  const double legacy_many = best_ms([&] { (void)legacy_scan_cost(small, many.chunks); });

  // 旧的「扫描字节数」是**确定性**量 ⇒ 只算一次，INFO 与 ③ 共用。
  // （修前 INFO 与 ③ 各重算一次；`many` 放大到 4096 块后单次约 0.7s，
  //   白烧 1.4s 不值得。）
  const std::size_t legacy_bytes_few = legacy_scan_cost(big, few.chunks);
  const std::size_t legacy_bytes_many = legacy_scan_cost(small, many.chunks);

  INFO("new:  " << few.chunks << " chunks=" << new_few << "ms  "
                << many.chunks << " chunks=" << new_many << "ms");
  INFO("old:  " << few.chunks << " chunks=" << legacy_few << "ms  "
                << many.chunks << " chunks=" << legacy_many << "ms");
  INFO("old examined bytes: " << few.chunks << " chunks=" << legacy_bytes_few
                              << "  " << many.chunks << " chunks=" << legacy_bytes_many);

  // ① 块数 ×64：新写法耗时基本**持平**（线性 ⇒ 总量固定则代价固定）。
  //    （若有人把扫描改回「每来一块从头重扫」，这里会随块数线性上涨 ⇒ 变红。）
  REQUIRE(new_many < new_few * 4.0 + 10.0);

  // ② 高块数下新写法显著快于旧写法（=「改动前 / 改动后」的可复算对照）。
  //    2026-12-14：块数放大到 4096 后余量从 2.2× 提到 ~19×（实测 7.1ms vs 689ms）。
  REQUIRE(new_many < legacy_many / 5.0);

  // ③ 旧写法的代价随块数**平方**增长（这一条是**确定性**的：与机器快慢无关）——
  //    它就是「改动前」的复杂度证据。
  REQUIRE(legacy_bytes_many > legacy_bytes_few * 10);

  // ④（已删除，2026-12-14）：原为 `REQUIRE(new_many < 60.0)` —— 一个**绝对墙钟上界**。
  //    共享机上「4 MiB 线性扫描不超过 60ms」不是可测性质（load 20+ 时单次测量可到 40ms，
  //    三次采样全被命中即假红）。数字仍由上面的 INFO 打印，供人工判读。
  //    线性语义由 ① 承担：它比的是**同一段代码**在两种块数下的耗时，两侧同受载 ⇒ 抗噪。
}
