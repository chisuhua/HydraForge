# mcp-transport-hardening-gaps

**优先级**: 🟠 P1（含一条违反已签批硬约束的安全面） | **来源**: Pi 测试资产盘点（`docs/research/2026-12-05-pi-test-assets-portability.md` §四.2），对照 `packages/mcp/test/streamable-http.test.ts` 查出
**阶段**: pi-alignment P4 后续（Phase 4.1 收口后发现） | **分类**: agent-runtime | **类型**: bugfix + hardening
**主题**: MCP 两个 transport 的上限/帧终止符/扫描复杂度三处缺口

## Status: 🔴 OPEN

## Why

Phase 4.1（`2026-12-05-phase4-mcp-client`，已归档）把「防无界缓冲 OOM」写成**硬约束 15**，
核心前提是「外部 MCP server **不可信**」。盘点 Pi 的 MCP 测试时逐条对照本仓实现，
查出三处**已在本仓代码核实存在**的缺口（不是推测）：

### D-1 · HTTP/SSE 响应体无上限（安全面，最该先修）

- 现状：stdio 侧有 `mcp_types.h:44 kMaxStdioLineBytes = 8 MiB`，并在
  `mcp_stdio_transport.cpp:314-318` 执行「超限即判帧错误 + 置死通道」。
- **HTTP 侧一个上限都没有**：`grep -n "payload_max\|set_payload" src/common/mcp/mcp_http_transport.cpp`
  **零命中** ⇒ httplib 会按响应体实际大小全量缓冲。
- ⇒ **这是对本仓自己写下的硬约束 15 的未落实**，不是"没对齐 Pi"。
  一个恶意/异常的 MCP HTTP server 可以让宿主无界吃内存。
- Pi 对照：`packages/mcp/test/streamable-http.test.ts` 有三条针对此事的断言
  （rejects data lines over limit / rejects a line exceeding limit before its ending /
  cancels the stream when an event exceeds the limit）。

### D-2 · SSE 只认 `\n` 与 `\r\n`，不认孤立 `\r`

- 现状：两侧都只做「行尾若是 `\r` 就去掉」
  （`mcp_stdio_transport.cpp:291,298`、`mcp_http_transport.cpp:275`），
  **切帧只按 `\n`**。
- SSE 规范允许 CR / LF / CRLF 三种行终止符。发 CR-only 的 server ⇒
  本仓会把多条消息看成**一条巨行** ⇒ 直接撞上 D-1 的无界缓冲，或误判帧错误。
- Pi 对照：`streamable-http.test.ts`「recognizes CR, LF, and CRLF line endings,
  **including CRLF split across chunks**」。

### D-3 · 长行扫描是 O(n²)

- 现状：`mcp_stdio_transport.cpp:291` 在循环里每收到一块数据就对整个
  `read_buf_` 从头 `find('\n')`，**没有记录扫描偏移**。
- 后果：8 MiB 单行按 4 KiB 分块到达 ⇒ 约 2048 次全量扫描（≈GB 级冗余比较）。
  小消息无影响，**大输出或慢 server 逐字节吐数据时会烧 CPU**。
- Pi 对照：`streamable-http.test.ts`「reads a large event split across many chunks
  **in linear time**」—— 说明这是实现者已知的经典坑。

### 另有两条覆盖面缺口（实现能过、但没有断言）

- 一次读里落**多条完整消息**（≥2 行）：本仓实现能处理，
  `tests/test_mcp_stdio_transport.cpp` 无此用例（Pi `lines.test.ts` 有）。
- 一条消息**被切成多块**跨多次读：同上，无断言。
  ⇒ 这两条是 D-3 的直接回归守卫，修 D-3 时必须一起加。

## What Changes

1. **D-1**：HTTP 侧加响应体上限（httplib `set_payload_max_length`），
   并与 stdio 复用同一个常量或新增 `kMaxHttpBodyBytes`；超限 ⇒ **可读失败**，
   与 stdio 侧「断开而不是截断」的既有取向一致。
2. **D-2**：切帧支持 CR / LF / CRLF 三种终止符（含跨块的 CRLF），
   并补「CR-only server」的守卫用例。
3. **D-3**：读循环记录扫描偏移，使每字节只被检查一次（线性）；
   补「一条消息切成 N 块」与「一块含 N 条消息」两个用例作为回归守卫。
4. 三条都要有**负向对照**（改回旧写法必须变红），沿用 Phase 4.1 的探针纪律。

## Acceptance Criteria

- [ ] **AC-1** MCP HTTP server 返回超过上限的响应体 ⇒ 客户端**可读失败**且不无界缓冲
      （守卫方式：让假 server 吐超限 body，断言错误信息点名上限 + 进程内存不随之涨）。
- [ ] **AC-2** 只发 `\r` 作行终止符的 server ⇒ 握手与 `tools/list` 正常完成
      （当前实现必失败 ⇒ 本条即 TDD 的 RED 起点）。
- [ ] **AC-3** CRLF **跨块**到达（一块结尾是 `\r`、下一块以 `\n` 开头）⇒ 不产生空消息、
      不把一条消息劈成两条。
- [ ] **AC-4** 一条 1 MiB 级别的消息被切成 ≥256 块 ⇒ 总耗时与块数**成线性关系**
      （给可复算的前后对照数字，不接受"应该更快了"）。
- [ ] **AC-5** 一次读到 2+ 条完整消息 ⇒ 全部按序取回，不丢不重。
- [ ] **AC-6** 既有 Phase 4.1 守卫（8 binary / 122 cases / 703 断言）**零回归**；
      根 run ≥323、examples ≥47。
- [ ] **AC-7** 不触碰那 17 个 `PDK_CONTRACT_DEPS` contract 头（改了即停下交回 + PDK 双仓同步）。
- [ ] **AC-8** 每条修复配一个负向对照；出任何 sanitizer 结论前先
      `nm <binary> | grep -c _tsan|__asan` 确认 > 0（本仓已两次踩"没重建就下结论"）。

## Capabilities

- 兑现 Phase 4.1 的硬约束 15 在**两种 transport 上都成立**（此前只在 stdio 半边）。
- 外部 server 不可信这条前提在 HTTP 路径上真正闭环。

## Impact

- **改动面**：`src/common/mcp/mcp_http_transport.{h,cpp}`（上限 + 帧终止符）、
  `src/common/mcp/mcp_stdio_transport.cpp`（扫描偏移 + 帧终止符）、
  `tests/test_mcp_http_transport.cpp` / `tests/test_mcp_stdio_transport.cpp` 补守卫。
- **估时**：1 天（三条都不大，但每条要负向对照 + 线性时间的可复算测量）。
- **依赖**：无。**不依赖 D4 签批**，与 `tool-registry-read-safety` 无关
  ⇒ **不要**混进那个 change（两者改动面与判据都不同）。
- **风险**：D-2 放宽帧终止符后，「消息内不得含换行」的判定要同时覆盖 CR
  ⇒ 若只做一半会出现「CR 被当终止符但上限判定仍按 \\n」的新不一致。
- **待作者裁定的设计分歧**（不在本提案自行决定）：
  超限消息的处置 —— 本仓现为「**置死通道**」，Pi 为「**丢弃该条并继续读**」。
  建议方向是**按原因分流**（帧无法解析 ⇒ 置死；仅超长 ⇒ 丢弃 + 计数），
  但这会改变 Phase 4.1 已归档的行为语义 ⇒ 需作者拍板后再实施。

## 关联

- 出处：`docs/research/2026-12-05-pi-test-assets-portability.md` §四.2 / §四.3
- 被修补的 change：`openspec/changes/archive/2026-12-05-phase4-mcp-client/`（硬约束 15）
- Pi 侧对照：`packages/mcp/test/streamable-http.test.ts`、`lines.test.ts`、
  `output-limit.test.ts`（MIT，见 `pi/LICENSE`）
