# mcp-transport-hardening-gaps

**优先级**: 🟠 P1（含一条违反已签批硬约束的安全面） | **来源**: Pi 测试资产盘点（`docs/research/2026-12-05-pi-test-assets-portability.md` §四.2），对照 `packages/mcp/test/streamable-http.test.ts` 查出
**阶段**: pi-alignment P4 后续（Phase 4.1 收口后发现） | **分类**: agent-runtime | **类型**: bugfix + hardening
**主题**: MCP 两个 transport 的上限/帧终止符/扫描复杂度三处缺口

## Status: ✅ SHIPPED（2026-12-06：三条缺口全部落地；AC-1..AC-8 全绿）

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
- **超限消息的处置语义（原「待作者裁定」项，2026-12-07 结论）**：
  - **判定语义不变** —— stdio 侧仍是「置死通道、不跳过」（Phase 4.1 已归档的行为语义**未动**）；
    HTTP 侧「一次 POST = 一次响应」没有可置死的通道状态 ⇒ 超限即**可读失败**。
  - **已做的只是可诊断性**：超限错误信息补一段内容样本（`| head=`，与非 JSON 路径
    **共用同一个 120 字节上限**）。这**不是**「维持现状」——它是改错误文案；
    但判定、处置、通道状态机一条未改。理由：超限既可能是「server 回了个巨大结果」
    也可能是「一行垃圾把帧撑爆」，只看字节数两者不可区分，而后续处置不同。
  - **技术结论（免得下次重新推一遍）**：stdio 的超限判定发生在**帧中间**
    （`next_line()` 返回 false ⇒ 没有终止符 ⇒ 不知道消息在哪结束），所以「丢弃该条」
    必须扫到下一个裸终止符才能重新同步；又因为 MCP stdio 的 JSON 载荷不可能含裸
    CR/LF（控制字符必须转义），**下一个裸终止符就是下一条消息的起点** ⇒ 重新同步是
    **确定的、不会错位一格**。⇒「丢弃 + 继续」做得到，只是不划算。
  - **推迟的触发条件（改硬）**：**首次实测**到 stdio 单条消息 >8 MiB 即立项 ——
    不是「出现**常态**超大结果」（代价不是某次请求失败，而是**整个通道报废**后该
    server 全部后续工具不可用，一次就够）。
  - **预登记的目标语义 = 有痕丢弃**（触发时按此实施，不再重开一轮争论）：
    有界 scratch 扫到终止符 → 解析出该消息的 `id` → 对**那个请求**发可读错误
    （「响应超过 N 字节被丢弃」）→ 重新同步继续服务后续调用 → 计数 + 事件。
    ⚠️ **无痕丢弃（直接丢掉不解析）不予采纳**：它把可归因失败退化成莫名超时，
    正是本文件非 JSON 路径拒绝「跳过这行继续」时点名的同一种症状。

## 落地记录（2026-12-06）

**改动面**：`src/common/mcp/mcp_line_framer.h`（**新增**：CR/LF/CRLF 分帧器，线性扫描）、
`mcp_stdio_transport.{h,cpp}`、`mcp_http_transport.cpp`、`mcp_types.h`（加
`kMaxHttpBodyBytes`）；测试侧 `tests/support/mcp_fake_server.cpp`（+3 个模式）、
`tests/test_mcp_line_framer.cpp`（**新增**）、`tests/test_mcp_stdio_transport.cpp`、
`tests/test_mcp_http_transport.cpp`。

**三条修复的关键取舍**（与本提案 What Changes 的差异，已落地）：

1. **D-1 的上限由我们自己判**，不用 httplib 的 `set_payload_max_length`：
   httplib client 侧把「超限」映射成 `Error::Read`（连 413 也归到 Read，见
   `httplib.h` 的 `process_response` switch）⇒ 错误信息既不点名上限、也分不清
   「网络读失败」。改用 `ContentReceiver` 自己收、自己判 ⇒ 超限即中止读取
   （不往宿主内存里塞）+ 错误点名字节数。**httplib 自带的默认上限是 100 MB**，
   不是「无上限」——但那也不是本仓的边界，故显式设 8 MiB。
2. **D-2 见到 CR 立即断帧**，不等下一个字节：stdio 是**流式**的，CR-only 的
   server 写完一条消息就停下等下一个请求 ⇒ 若把 CR 挂起等下一个字节，那条消息
   永远收不到（只能等到超时）。代价：跨块到达的 CRLF 会多出一个**空行**
   （空行按「跳过」处理 ⇒ 不产生空消息、不劈开消息）。数据已在缓冲里时
   （内存里的 SSE 响应体）仍按「CRLF = 一个终止符」处理。
3. **D-3 用扫描偏移 + 消费偏移**（`McpLineFramer`）：每个字节最多被看两遍
   （CR 一次 + LF 一次），且已消费前缀按阈值压缩 ⇒ 多行场景也不会退化成 O(n²) 的 memmove。

**R-1（超限消息的处置语义）**：**判定语义未改**（stdio 仍置死通道、HTTP 仍可读失败），
故 Phase 4.1 已归档的行为语义不变；本提案 What Changes §1 写的就是「可读失败」。
2026-12-07 补的是**归因能力**而非处置策略：超限错误信息带 `| head=` 内容样本
（与非 JSON 路径共用 120 字节上限）⇒ 见 Impact 段「超限消息的处置语义」小节的
完整结论（含「重新同步是确定的」这一技术判定、触发条件改硬为**首次实测 >8 MiB**、
以及预登记的目标语义**有痕丢弃**）。**无痕丢弃不予采纳**（会把可归因失败退化成超时）。

**证据**：

- 守卫规模：MCP 8 binary **127 cases / 742 断言**（原 122 / 703）+ **新增
  `test_mcp_line_framer` 7 cases / 28 断言** ⇒ **9 binary / 134 cases / 770 断言**。
- **负向对照**（把实现改回旧写法 ⇒ 必须变红，均已实测）：
  ① 分帧器只认 `'\n'` ⇒ framer 3 例 + stdio 1 例 + http 2 例变红；
  ② 去掉 HTTP 响应体上限 ⇒ AC-1 变红（服务端侧实测「被拉取字节数」从
  12.5 MiB 变成 **128 MiB** = 整个响应体被拉进内存）；
  ③ 分帧器改回「每块从头重扫」⇒ AC-4 变红（1024 块耗时 6.1 ms → **183.2 ms**）。
- **AC-4 的可复算前后对照**（4 MiB 数据，1024 块）：新写法 6.1 ms（与块数无关：
  64 块时 7.4 ms）vs 旧写法 **107.7 ms**（64 块时 13.0 ms）⇒ 约 **18×**。
- 回归：根 run **325/325 PASS**（新增 1 个 binary）、examples **47/47 PASS**、
  `adr_lint` ✓、`docs_drift` 0 DRIFT 0 WARNING、`gen-improvement-index --check` ✓、
  `test_sync_pdk_contract.sh` 0 错误；**17 个 contract 头零改动**（AC-7）。
- Sanitizer（**先按 §四.3 核验符号数 > 0**：TSan 18–26 个 `__tsan` / ASan 35–37 个
  `__asan`）：MCP 8 binary 在 TSan 与 ASan 下各跑一遍 ⇒ **0 warning / 0 error**。

**同批修掉的既有 flake（本会话观测，未记入 AGENTS.md）**：
`MCP stdio: dead server with a surviving fd holder…` 在**基线**（无本次改动）实测
**5/40 随机失败**（单跑）/ **2/8 失败**（8 路并发）⇒ 根因在 fixture：`--fork-hold`
fork 出的子进程 `close(STDIN_FILENO)` 且父进程立刻退出 ⇒ 客户端写
`notifications/initialized` 撞 EPIPE ⇒ 握手随机失败（错误文案：
`mcp notify notifications/initialized: stdio write failed: Broken pipe`）。
修法（fixture 1 行：子进程**继续持有 stdin**）⇒ 复测 **0/40 单跑 + 0/24 并发**。
该用例要验的是「靠收尸发现进程已死」，不是「写通道被拆」⇒ 语义不变。
（另给该用例补了 `INFO(handshake error=…)` ⇒ 失败时能直接看到根因文案，
不必再靠反复重跑反推。）

## 关联

- 出处：`docs/research/2026-12-05-pi-test-assets-portability.md` §四.2 / §四.3
- 被修补的 change：`openspec/changes/archive/2026-12-05-phase4-mcp-client/`（硬约束 15）
- Pi 侧对照：`packages/mcp/test/streamable-http.test.ts`、`lines.test.ts`、
  `output-limit.test.ts`（MIT，见 `pi/LICENSE`）
