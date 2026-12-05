# 任务 — Phase 4.1：MCP 客户端

> **TDD 5 步**：每批次 = ① 写失败用例（RED）② 最小实现（GREEN）③ 回归 ④ 守卫补齐 ⑤ commit。
> **协议口径**：规范修订 `2025-11-25`（只支持该修订）｜ 协议细节见 design D2 / D3（**逐条有规范出处**）

---

## ⓪ 实施口径（开工前写死，避免逐 Phase 重新推断）

### 本期范围 / 不做项

- **做**：MCP **client**；stdio + Streamable HTTP 两种 transport；工具注册进**既有** `IToolRegistry`。
- **不做**（proposal out of scope，不得顺手扩）：legacy HTTP+SSE transport ·
  resources / prompts / sampling / elicitation / roots · GET 监听 / DELETE 终止 ·
  项目级 `.hydraforge/mcp.json`（属 **4.4**，依赖 4.3）· MCP **server** 方向（ADR-0076，gated）·
  「可信 server」标记。

### 新增生产源文件怎么进构建（**已定，二选一取 (a)**）

根 `CMakeLists.txt` 的 `agenticdsl_common` 是**显式源列表**，且项目**没有** `src/common/CMakeLists.txt`。
⇒ 取 **(a) 逐个加进根 `agenticdsl_common` 源列表**（同 `src/common/env/docker_backend.cpp` 用 httplib 的先例；
`agenticdsl_common` 已 `POSITION_INDEPENDENT_CODE ON` + PUBLIC link `agenticdsl_includes`，httplib / nlohmann 头可见）。
⇒ **不**新建 `src/common/mcp/CMakeLists.txt`（那需要新增一个 STATIC target 并处理链接顺序）。
⚠️ 只把 `.cpp` 放进目录**不会**自动编译 ⇒ 每加一个文件必须同时改根 `CMakeLists.txt`。
core 测试：`tests/CMakeLists.txt:296` 的 `file(GLOB "test_*.cpp")` 自动收集 ⇒ 新增 `tests/test_mcp_*.cpp` 即可，
但**新增文件后必须重跑 `cmake -S . -B build-test`**（GLOB 不是增量的）。
examples 树测试：`examples/pdk_chat_demo/tests/CMakeLists.txt` **没有**自动逻辑，需显式
`add_executable` + `target_link_libraries` + `add_test`。

### 治理链按**组件**生效（本 change 最容易被误读处）

| 治理面 | 依赖 `ToolCoordinator`？ | 证据 |
|---|---|---|
| 声明集（模型可见列表 / 索引 / 按名可见性） | **否**：registry + `ToolExposurePolicy` | `include/agenticdsl/tools/tool_declarations.h:62`、`pdk/chat_session/src/agent_harness.cpp:259,315,420` |
| schema 校验 / 审批 / hook / 审计 / 截断 | **是**：全在 `ToolCoordinator` pipeline | `src/common/tools/tool_coordinator.cpp`、`coordinator_backend.cpp` |
| engine 默认值 | `tool_coordinator_ = nullptr`（**opt-in**） | `src/core/engine.cpp` |
| demo | ⚠️ **两条路径同时存在、审批语义相反**（critic S1 订正）：**harness 路径**（`enable_turn_loop=true`，默认 **false**）注入 `ToolApprovalGate{}`=**空** ⇒ `kModelOnly` **默认拒绝**（`main.cpp:789`）；**command / DSL 路径**构造**裸** `ToolCoordinator` + `return true` 的 **auto-approve** 回调（`main.cpp:830-841`），而裸 Coordinator **没有 exposure 分支** ⇒ 那条路上 `kModelOnly` **不产生** fail-closed | `examples/pdk_chat_demo/main.cpp:789,830-841`、`src/common/tools/tool_coordinator.h:75-77` |

⇒ 裸 `DSLEngine` 上注册 MCP 工具：模型**看得见**（声明集生效），但**没有** schema 校验 / 审批 / 审计。
⇒ **T6.4②** 的断言对象是**声明集**（`build_tool_declarations`），**不是** registry。
⇒ **T4.6⑤** 与 AC-5「危险注解触发询问」**必须自建拒绝型 coordinator** 断言；
**不得**把 demo 的 auto-approve 改成拒绝（未授权的行为变更）。

### 18 条硬约束（1–5、5b、6–8、8b、8c、9–15）

| # | 约束 | 落点 |
|---|------|------|
| 1 | 只支持 `2025-11-25`；响应版本不在支持集 ⇒ 可读失败且**不发** `tools/list` | T1.4/T1.5② |
| 2 | 客户端 capabilities = **空对象** | T1.4/T1.5③ |
| 3 | stdio 帧 = **换行分隔**；**不得**复用 skill_interpreter 的长度头分帧 | T2.2 |
| 4 | `stderr` 只当日志（不当错误信号）；`stdout` 只允许 MCP 消息 | T2.3 |
| 5 | HTTP 单端点 POST；`Accept: application/json, text/event-stream`；后续带 `Mcp-Session-Id` + `MCP-Protocol-Version`；SSE / 单 JSON 两形态都支持；404 ⇒ 重新握手（重握手后工具集可能变 ⇒ 重新注册 + 撤销失效名须有确定行为） | T3.1–T3.3 |
| 5b | **不得**打开 httplib `follow_location` 处理 301/302 ⇒ 重定向一律可读错误（SSRF 面；守卫 `scripts/check-httplib-no-follow-location.sh`） | T3.x |
| 6 | `tools/list` 跟完 `nextCursor`；**页数上限 + 游标去重**（server 重复回同一 cursor 不得死循环） | T4.1 |
| 7 | 命名 `mcp__<server>__<tool>`；非法字符 → `_`；超长/冲突 ⇒ 短 hash 后缀（纯函数、可复现）。须定死：hash 算法与位宽、长度阈值、hash 输入是清洗前/后、不同 `(server,tool)` 同短 hash 的处置（**不得静默覆盖**）、与宿主既有非 MCP 工具重名的处置 | T4.2 |
| 8 | 注解按不可信（只收紧不放松）：缺 `destructiveHint` ⇒ destructive=true；缺 `openWorldHint` ⇒ open_world=true；缺 `readOnlyHint` ⇒ false | T4.4 |
| 8b | **审批门真的生效**的凭证 = `ToolMetadata::exposure == kModelOnly`。依据 `src/common/tools/coordinator_backend.cpp:106-111`：**只有** `kModelOnly` 走 `gate_`（`!gate_ \|\| !call` ⇒ `return false` 默认拒绝）；其余档位走 `host_callback_`，缺省 `return true`（放行）。⇒ 单设 `ToolMetadata::approval` **不产生** fail-closed，不能作为审批生效的凭证 | T4.3/T4.5 ⚠️ **不是跨实现的保证**（critic S1 + 本仓守卫实测）：裸 `ToolCoordinator` 只收一个 `ApprovalCallback`、**无 exposure 分支** ⇒ 同一种 `kModelOnly` 工具在「裸 Coordinator + 放行回调」下**会被执行**。已由 `test_mcp_tool_registry` 的 `MCP governance boundary` 用例（两 SECTION 对照）钉住 ⇒ 禁止把「kModelOnly = 一定过审批门」当通用契约照抄。 |
| 8c | **[冲突待裁]** design **D5** 允许 server 级 `exposure` 取 1.4 四档，而 **D4.4 规则 3** + spec「使工具默认需要审批；注解 MUST NOT 让审批要求变松」要求**一律**过审批门 ⇒ `direct`/`deferred` 会绕过审批门。⇒ **实现只允许 `model_only` / `hidden`**，其余取值**可读拒绝**（config 加载期 + 运行期都拒）。作者若要求放开 ⇒ 属 D4.4/D5 决策变更 ⇒ **停下交回**，不得自行选边 | T1.1/T1.2 |
| 9 | 参数还原：宿主传字符串 ⇒ 逐值 `json::parse`（失败按原字符串） | T5.1 |
| 10 | 结果转换：`content[]` 取 text 块拼接；非文本块忽略 **+ WARN**；`structuredContent` 以 JSON 字符串附尾部 | T5.2 |
| 11 | 错误分层：`isError` ⇒ 工具失败 + **原文**；JSON-RPC error ⇒ 工具失败 + 可读原因；两者都不崩宿主 | T5.3 |
| 12 | 启动期多 server **并发**拉取，慢 server 不阻塞；未就绪 server 的工具不在**声明集**；**全部 server 挂住时也要有全局 deadline**（不得 join 全部线程把启动拖死） | T6.2 |
| 13 | 未配置 / 无 server ⇒ 零影响（不 spawn、不注册、不报错） | T6.3 |
| 14 | JSON-RPC 读循环：`id` 可为 string/number，按 id 匹配；**notification 与 server→client request 必须跳过**；`notifications/initialized` **无响应**，不得等它的 response | T1.3 |
| 15 | stdio 读**单行上限**（防无界缓冲 OOM）+ 消息内含换行（帧错位）的处置 | T2.2/T2.5 |

### 停下交回项（先落凭据再停）

- **[D9-1]** 需要新的 bus 事件主题 ⇒ 触发 ADR-0068 附录 A 登记。本设计取**复用** `tool.execution.*`。
- **[D9-2]** 外部工具审批默认档位是否升为 ADR 级决策。本设计取「一律走审批门」= 实现选择。
- **[D9-3]** 需要改 ADR-0076（MCP server 方向）⇒ 本 change 不做。
- **[D8]** 要改 `PDK_CONTRACT_DEPS` 的 17 个 contract 头 ⇒ 契约变更 + 双仓发布，**不得自行改**。
- **[8c]** server 级 `exposure` 允许集合定不下来 ⇒ 停下交回。

### 门禁基线（本会话实测，2026-12-05）

根 run（**含 examples 聚合**）`ctest -LE must_realllm -j1 -E test_skill_interpreter` = **315/315**（根 total 329）；
examples 树 `-LE must_realllm` = **46/46**；`adr_lint` ✓ / `docs_drift_audit` **0 DRIFT 0 WARNING** /
`gen-improvement-index --check` ✓（**99 份**）/ `test_sync_pdk_contract.sh` **0 错误**（contract 头 **17**）/
`openspec validate --strict` exit 0。
⚠️ 旧 T7.1 写的「310 不回归 / examples 44/44」是 **4.2 之前的旧数** ⇒ 以本表为准。
⚠️ `test_chat_session_cancellation`（`examples/pdk_chat_demo/tests/test_chat_session_cancellation.cpp:41,98`
的 `elapsed < 100ms`）AGENTS.md **未**记录为 flake ⇒ **不得**写进长期 `-E` 列表；红了先单独重跑确认，
按「本会话观测」记录。

---
。

## Phase 1：配置与协议骨架（core，`src/common/mcp/`）

- [x] T1.1 `McpServerConfig{ name, enabled, transport(stdio|http), command/args/env/cwd 或 url/headers,
      timeout_ms, exposure }` + `McpConfig{ servers[] }` 解析（nlohmann json）
      ⇒ `src/common/mcp/mcp_types.{h,cpp}`（exposure 允许集合的解析 = 硬约束 8c 落点）
- [x] T1.2 **配置加载器**：`~/.hydraforge/mcp.json`（先例 = `src/common/tools/tool_exposure_policy_file.cpp`
      的 `default_tool_exposure_policy_path()` + `load_tool_exposure_policy_file()` 形态）
      ⇒ 文件不存在 ⇒ **空配置、零影响**（不报错）；JSON 损坏 ⇒ 可读错误
      ⇒ `src/common/mcp/mcp_config.{h,cpp}`
- [x] T1.3 `McpTransport` 抽象（`send(json)` / `receive()` / `close()`）+ `McpClient`（协议解析 + 握手 + 请求 id）
      ⇒ `mcp_transport.h` 的 `receive()` 返回**五态** `McpReceive`（kMessage/kEmpty/kTimeout/kClosed/kError）：
      「该请求本就无响应体」(HTTP 202) 与「超时」「EOF」「传输错误」处置不同，不能塌成一个 bool。
- [x] T1.4 握手：`initialize`（`params.protocolVersion="2025-11-25"` / `capabilities={}` / `clientInfo`）
      → 校验响应 `protocolVersion` ∈ 支持集，否则**可读失败**
      → 发 `notifications/initialized`
- [x] T1.5 守卫：`tests/test_mcp_protocol.cpp`（13 cases / 86 断言）+ **拆出** `tests/test_mcp_config.cpp`
      （12 cases / 99 断言，覆盖 T1.1/T1.2；core 树 GLOB 自动收集，一个关注点一个 binary）
      —— 共用 `tests/test_helpers/mcp_fake.h`（环回 transport）
      ① 握手序列正确（**顺序**断言：initialize → initialized → tools/list）
      ② 版本不被支持 ⇒ 可读失败且**不发** `tools/list`
      ③ 客户端能力声明为空对象
      ④ 硬约束 14 全套：按 id 匹配、跳过 notification 与 server→client request、
         id 的 string/number **类型不塌缩**、`notifications/initialized` 不带 id 且**不消耗** receive

## Phase 2：stdio transport

- [x] T2.1 子进程拉起（`posix_spawn` + 管道 ⇒ 先例 `src/modules/skill_interpreter/`）
      ⇒ `src/common/mcp/mcp_stdio_transport.{h,cpp}`。**照抄了先例的顺序纪律**（先 dup2 再 closefrom），
      但**没有**照抄它的长度头分帧（T2.2）。
      ⚠️ 先例里没踩、这里踩了的新坑：`pipe2(O_CLOEXEC | O_NONBLOCK)` 会让**子进程**的 fd 0/1
      也变成非阻塞（dup2 共享同一个 open file description）⇒ 假 server 的 `std::getline`
      撞 EAGAIN 立刻判 EOF ⇒ 症状是「spawn 成功但第一次 write 就 Broken pipe」。
      修法：只给父端 `fcntl(F_SETFL, O_NONBLOCK)`。（`/bin/sh` 会自己打印
      "turning off NDELAY mode" —— 该 bug 的指纹。）
- [x] T2.2 **帧格式 = 换行分隔**（每条消息一行、**不得**用长度头分帧；⚠️ 不套 skill_interpreter 的头分帧）
      ⇒ 发送端 `message.dump()`（紧凑序列化 ⇒ 字符串里的换行被转义，帧边界唯一）+ 单个 `\n`
- [x] T2.3 stderr ⇒ 只当日志（可转发/忽略，**不得**当错误信号）；stdout ⇒ 只允许 MCP 消息
      ⇒ **转发方式 = 子进程继承宿主 stderr**（不建第三条管道：管道必须有人排空，
      否则 server 写满 64KB 把自己堵死，而排空需要一个读线程 —— 正是 AGENTS.md 模式 #6 /
      Wave 4.5–4.7 烧过三轮的那一类）。stdout 出现非 JSON ⇒ 判帧错误并**置死**通道
      （不做「跳过这行」：跳过会让后续每条消息错位一格，症状退化成莫名超时）
- [x] T2.4 超时（server 级 `timeout`）与读失败 ⇒ 可读错误（不崩宿主）
      ⇒ 写路径整体一个 deadline（不在循环里重算，否则半写 server 能把 send 拖到 N×timeout）；
      读路径用 200ms 切片 + `child_reaped()`（server fork 出继承 stdout 的工作子进程时，
      管道写端没全关 ⇒ 不收尸就会白等到 timeout）。
      SIGPIPE：`send(MSG_NOSIGNAL)` 在 **pipe** 上不可用（实测 ENOTSOCK），
      改用「本线程临时屏蔽 + 消费掉挂起的 SIGPIPE」的 `write_no_sigpipe()`
      （不设 process-wide handler：那会影响同进程所有其它写端，且本仓对信号处理器有前科）
- [x] T2.5 守卫：`tests/test_mcp_stdio_transport.cpp`（新增，18 cases / 70 断言）
      —— fixture = `tests/support/mcp_fake_server.cpp`（真子进程，模式见文件头），
      另含 `env`/`cwd` 到位、无效 cwd 的可读诊断、双 close 幂等、缺可执行文件
      ① 发出/收到的消息逐行（断言换行帧 + 断言**没有** `Content-Length`）
      ② stderr 有输出时**不**判失败
      ③ server 不回应 ⇒ 超时 ⇒ 可读错误

## Phase 3：Streamable HTTP transport

- [x] T3.1 单端点 POST；请求头 `Accept: application/json, text/event-stream`；
      body = 单条 JSON-RPC 消息；后续请求带 `Mcp-Session-Id` + `MCP-Protocol-Version: 2025-11-25`
      ⇒ `src/common/mcp/mcp_http_transport.{h,cpp}`；URL 自己切 `scheme / authority / path`
      （httplib 会把 URL 里的路径当 base 再拼一次 ⇒ `parse_url` 保路径，守卫断言 `path == "/mcp"`）
      ⚠️ **`initialize` 本身不带**版本头/会话头：它正在协商版本，带上自相矛盾；会话 id 此刻还不存在
- [x] T3.2 响应**两种形态**都要支持：`text/event-stream`（SSE）与 `application/json`（单对象）
      ⇒ 另加**批处理数组**形态（同一 id 匹配路径复用）；`parse_sse_data()` 处理
      多行 `data:`、`:` 注释行、CRLF、**末尾无空行**（server 直接关连接）
- [x] T3.3 session 404 ⇒ **重新握手**；400（缺/错 session id 或协议版本）⇒ 可读错误
      ⇒ transport 侧 `take_rehandshake()`（**读取即清除**：每个失效会话至多触发一次重连），
      client 侧重握手 + **只重试一次**；并通过 `set_session_reset_handler()` 通知装配层
      —— §三 5 的「重握手后工具集可能变 ⇒ 重新注册 + 撤销失效名」需要这个确定入口
- [x] T3.4 守卫：`tests/test_mcp_http_transport.cpp`（新增，20 cases / 101 断言）
      —— 用仓内 `test_helpers/http_mock_server.h`（真 httplib server + 真 127.0.0.1 socket）
      ① 请求头齐备（Accept / session id / protocol version）—— mock 脚本刻意对
         「缺会话头或版本头的非 initialize 请求回 400」⇒ 后续请求成功本身就是两头齐备的**证伪式**证据
      ② SSE 形态能取到响应 ③ JSON 形态能取到响应（+ 数组形态）
      ④ 404 ⇒ 重新握手（断言 `rehandshake_count()==1` 且请求总数 ≤6 ⇒ 既真重连了、又没无限循环）
      ⑤ 3xx ⇒ 拒绝且不跟随（断言只发了 1 次请求 ⇒ 没跟到 Location 去）
      ⑥ Content-Type **出现次数** == 1
- [x] T3.5 硬约束 5b 的落地方式（**与直觉不同，记下来防再踩**）：
      vendored httplib 的 `follow_location_` **默认就是 false**（`httplib.h:2916`）⇒
      「不跟随」= **什么都不调**。⚠️ 守卫 `scripts/check-httplib-no-follow-location.sh`
      对整个 `src/` 做**纯字符串 grep**，**连注释里出现那个 API 标识符都会判红**
      （本 change 实测踩过：注释写了两次 ⇒ `housekeeping_no_nested_configure` 之外的
      守卫先红）⇒ 注释一律改写成「重定向跟随开关」，不留那个词。
- [x] T3.6 415 教训（2026-11-28）在 HTTP transport 里的复现防线：
      httplib 的 `Headers` 是 **insertion-ordered multimap**（`httplib.h:1283`），
      且 `set_header` 是 **emplace 而非替换**（`httplib.h:7989`）⇒ 手写 Content-Type
      再交给 `Post(..., content_type)` 会**真的发出两条**。
      ⚠️ 测试侧把 `req.headers` 拷进 `std::map` 会把重复项**折叠** ⇒ 该断言必须读
      `Seen::header_counts`（出现次数），只读 `headers` 等于对这类缺陷免疫
      （本 change 的探针 P38 最初就是因为这个假绿的）。

## Phase 4：工具拉取、命名与注册

- [x] T4.1 `tools/list` + **分页游标循环**（`nextCursor` ⇒ 必须跟完，否则静默漏工具）
      ⇒ 跟完 + **游标去重**（同一 cursor 回两次 ⇒ 判协议错误，不等页数上限）
      + **页数上限** `kMaxToolListPages = 64`（超限 ⇒ **报错**而不是返回部分列表：
      静默截断的症状是「某个工具莫名不存在」）。P45 探针证实去掉上限就是**真死循环**。
- [x] T4.2 **命名**：`mcp__<server>__<tool>`；非法字符 → `_`；超长/冲突 ⇒ **稳定可复现**的 hash 后缀
      （取 `server + "\0" + tool` 的短 hash）⇒ 清洗与 hash 均为**纯函数**
      ⇒ `src/common/mcp/mcp_tool_naming.{h,cpp}`。交接要求「必须同时定死」的 5 点：
      | 点 | 取值 | 理由 |
      |---|---|---|
      | hash 算法与位宽 | FNV-1a **64 位**，短名取**高 32 位 = 8 个十六进制字符**；冲突时按 8→12→16 加长 | FNV-1a 雪崩集中在高位 ⇒ 取高位而非低位；加长仍取同一 64 值的前缀 ⇒ 纯函数、可复现 |
      | 长度阈值 | `kMaxRegisteredToolNameLength = 64`（**provider 上限**），另设 `kSpecRecommendedNameLength = 128` | 两个名不是同一个东西：规范的 SHOULD 1–128 管 server 自报名；我们的**注册名要下发给 provider**（OpenAI/DeepSeek function name ≤ 64） |
      | hash 输入 | **清洗前**的原始 `server + '\0' + tool` | 清洗有损 ⇒ 用清洗后的串会把不同工具塌成同一 hash；`\0` 分隔避免 `("a_b","c")` 与 `("a","b_c")` 撞同一输入 |
      | 不同 `(server,tool)` 同短 hash | **不静默覆盖**：先加长 hash；16 位仍相同 ⇒ 返回**可读错误**拒绝注册 | 64 位全等已无法用名字本身区分，猜一个后缀等于让一个工具消失 |
      | 与宿主既有工具重名 | **可读错误**，不覆盖 | ⚠️ 不按「前缀像不像自己的」豁免 —— 宿主里完全可以有插件就叫 `mcp__fs__x`（命名空间不是访问控制）。「是我上一轮注册的」由调用方通过**不把它放进 `taken`** 表达 |
      批内冲突 ⇒ **一组同名全部加 hash**（不是只给后者加）⇒ 结果与 server 返回顺序无关（探针 P47）。
- [x] T4.3 元数据映射：`description`/`title` → description；`inputSchema` → `input_schema`（**必需**）；
      `outputSchema` → `output_schema`；server 级 `exposure` → `exposure`；`timeout` → `timeout_ms`
      ⇒ `build_mcp_tool_metadata()`。**照 D4.2 实现「title 优先，缺失才用 description」**，
      并用测试把它钉住（`MCP metadata: title/description mapping follows design D4.2`）。
      ⚠️ **待作者裁决的可疑点**：title 是给人看的短名，「有 title 的 server」因此不会把
      长 description 下发给模型（模型选型依据变弱）。本会话**不自行改设计**，
      仅登记；建议改为 description 优先或 `title + " — " + description`。
      `inputSchema` 缺失/非对象 ⇒ **降级注册**（`input_schema` 留空 → 走 tool_specs 的
      degraded 路径）+ WARN，不静默成功也不整轮失败。
- [x] T4.4 **注解按不可信提示处理**（design D4.4）：缺失 `destructiveHint` ⇒ `destructive = true`；
      缺失 `openWorldHint` ⇒ `open_world = true`；`readOnlyHint` 缺失 ⇒ false；
      ⇒ 外部 MCP 工具**默认走审批门**
      ⇒ `annotations_from_json()` 纯函数。另加两条设计没写但方向一致的收紧：
      ① 注解**类型不符**（`"destructiveHint": "false"`）⇒ 当「没给」处理（按 false 就等于
         让一个坏字段放松默认）；② `readOnlyHint=true` **不**把 `category` 降成 `ReadOnly`
         —— 那会**放松** layer 门禁（`src/common/policy/layer_profile.cpp:44`：
         Thinking 层只允许 ReadOnly）。MCP 工具 `category` 恒 `Network`。
- [x] T4.5 注册进**宿主** `IToolRegistry`（`register_tool_function(name, meta, fn)`，`itool_registry.h:134`）
      ⇒ 声明集 / schema 校验 / 审批 / hook / 审计 / 截断**自动生效**（不新造通道）
      ⇒ `src/common/mcp/mcp_registry.{h,cpp}`。
      **硬约束 8b 的落地**：`exposure` 只从 config 取且只允许 `kModelOnly` / `kHidden`；
      绕过加载器直接构造的 config ⇒ 注册层再兜一次强制成 `kModelOnly`（P50/P51 探针）。
      **§三 5 的确定行为**：重握手后工具集可能变 ⇒ 本轮没出现的旧名**注销**、
      仍存在的同名**先注销再更新**（`ToolRegistry` 对重名是抛异常，不做这步第二次刷新必炸，P54）；
      注销前一律过 `name_belongs_to_server` ⇒ 宿主工具永不误删。
      `hidden` 档**照样注册**（registry 是事实源，撤销/审计都要看得见它），由声明集负责不外泄。
- [x] T4.6 守卫：`tests/test_mcp_tool_registry.cpp`（新增，20 cases / 125 断言）——
      ① 工具出现在宿主工具表 + schema 一致 ② 注解缺失 ⇒ destructive=true（**收紧**）
      ③ 名字超长 ⇒ hash 后缀**可复现**（同输入两次注册同结果）
      ④ 分页两页 ⇒ 工具全注册 ⑤ 工具受审批门约束（拒 ⇒ 未执行）
      ⚠️ ⑤ 用**自建的拒绝型 `CoordinatorBackend`**（`gate = []{return false;}` +
      「无 gate」两种），断言 MCP handler **一次都没被调用**；
      **没有**改 demo 的 auto-approve（那是未授权的行为变更）。
      ⚠️ 声明集断言必须**按 `mcp__` 前缀筛**：`ToolRegistry` 构造时自带内置工具
      （`web_search` 等），不筛就是在断言内置工具的行为（实测踩过）。

## Phase 5：调用往返与错误分层

> ⚠️ **对 TDD 顺序的诚实说明**：T5.1–T5.3 的实现落在 Phase 4 的
> `src/common/mcp/mcp_registry.cpp` 里（handler 与转换函数在同一个文件，
> 分两次改要重复动同一段代码）。因此**本 Phase 的 RED 是在实现之后补的**，
> 不是先红后绿。补救措施：11 条负向探针（P58–P68）逐条破坏实现 ⇒ 断言全红，
> 证明这些断言是**承重**的、不是事后追认的装饰。

- [x] T5.1 **参数还原**：宿主给的是字符串形态 ⇒ 逐值 `json::parse` 还原（失败按原字符串）
      ⇒ 结构化参数不被破坏（先例：`itool_registry.h:98-106` 的 type-loss 警告）
      ⚠️ **已知边界（已登记，不自行扩大范围）**：`map<string,string>` 已经把类型信息丢了，
      `"42"` 到底是整数还是两位字符串，**在这一层无法判定** ⇒ 按 D6 原文照做（逐值 parse），
      不加「重新序列化必须等价」的收紧（那只会把 `007` 修对、`42` 依旧歧义，等于半个规则）。
      要判对必须拿 `inputSchema.properties[key].type` 定档 ⇒ 属后续项。
- [x] T5.2 **结果转换**：`content[]` 取 **text 块**拼接；非文本块 ⇒ 忽略 + **WARN**；
      `structuredContent` ⇒ 以 JSON 字符串附在结果尾部
      ⇒ `extract_call_content()` 纯函数，且 `warnings` / `ignored_blocks` 是**返回值**
      —— 只落日志的话 CI 上没人看得见覆盖损失（T5.4③ 要断言的就是「确实告警了」）
- [x] T5.3 **错误分层**：工具执行错误（`isError`）⇒ 工具失败 + **原文**（模型可自纠）；
      协议级错误（JSON-RPC error）⇒ 工具失败 + 可读原因；两者都**不崩宿主**
      ⇒ 失败信封用本仓约定 `{"error": "<可读原因>"}`
      （`tool_coordinator.cpp:745-749` 会翻成 `ToolResult::error`）。
      「不崩宿主」的收敛点是 `ToolRegistry::call_tool` 的 try/catch（`registry.cpp:79-83`）；
      守卫显式断言异常**没有**逃到调用方，防止将来有人换 registry 实现或删掉那层 catch。
- [x] T5.4 守卫：`tests/test_mcp_tool_call.cpp`（新增，16 cases / 74 断言）——
      ① 整数参数到达服务端仍是整数 ② text 块拼接正确 ③ 非文本块被忽略且**有告警**
      ④ `isError` ⇒ 失败 + 含原文 ⑤ 协议错误 ⇒ 可读失败
      ⚠️ ① 另有一条**真子进程 e2e**（`--echo` 模式把 server **实际收到的字节**回显）：
      只看注入 lambda 捕获的 `params` 会漏掉序列化环节，不足以证明「整数没变成字符串」。
      另补两条易漏断言：`params["name"]` 必须是 **server 原始工具名**（注册名是清洗/hash 过的，
      接错就调不到工具）、server 级 `timeout` 必须**下传**（P67/P68 最初假绿的根因）。

## Phase 6：装配与启动期并发

- [x] T6.1 **宿主装配**（demo `main.cpp` 的「宿主拥有」区，同 ADR-0069 §8.1 的 hook / extension registry 模式）：
      读配置 → 起 server → 注册工具 ⇒ 宿主**拥有** MCP client 生命周期
      ⇒ `src/common/mcp/mcp_manager.{h,cpp}` + `examples/pdk_chat_demo/main.cpp`
      （声明在 `session` / `tool_backend` **之前** ⇒ 晚于它们析构：
      工具 handler 捕获的是 manager 持有的 `McpClient*`，manager 先亡 = 悬空指针）。
      ⚠️ 配置损坏 ⇒ 打**响亮但不阻断**的提示（静默忽略 = 用户以为 server 生效了）。
      ⚠️ demo 注入的是**空审批门** + MCP 工具一律 `kModelOnly` ⇒ 这些工具在 demo 这条路径上
      **今天会被默认拒绝**。本 change **不**改审批门策略/默认档位（§七.1 D4 未签批）⇒
      改为在启动输出里把这件事说清楚，不让用户撞上「工具不存在」的假象。
- [x] T6.2 **启动期并发**拉取（多 server 并发）⇒ **慢 server 不阻塞主流程**；
      未就绪的 server 其工具**不出现**在声明集（不做「先返回再补注册」）
      ⇒ 形态：**worker 只做 I/O，注册在主线程串行完成**。两个理由：
      ① `ToolRegistry::list_tools()` **读路径无锁**（`registry.cpp:86-97`，写路径才有
         `mutation_mutex_`）⇒ worker 边就绪边注册会与 harness 构声明集的读竞争（data race）；
      ② 硬约束 12 明确不做「先返回再补注册」⇒ `start()` 返回时 ready 的必须已在表里。
      「全局 deadline」的**有界性**靠把剩余额度下传给每个操作
      （`set_op_timeout` + `request(..., remaining)`）⇒ worker 必然在预算附近收工
      ⇒ `join` 有界，**不需要 detach**（detach + 栈引用 = AGENTS.md Wave 4.7 的悬垂 UB 面）。
      线程用 `std::jthread`。
- [x] T6.3 未配置 / 无 server ⇒ **零影响**（不 spawn、不注册、不报错）
      ⇒ 空配置与「全是 `enabled:false`」两条路径都在**起线程之前**返回。
- [x] T6.4 守卫：`tests/test_mcp_startup_concurrency.cpp`（新增，14 cases / 65 断言）——
      ① 慢 server 不阻塞正常 server 就绪 ② 未就绪 server 的工具不在**声明集**
      ③ 无配置 ⇒ 零注册
      ④ 另补：混合 stdio+http、`--silent` 全挂住时的全局预算上界、
         tools 能力未声明 ⇒ 就绪但零工具（不是失败）、协议版本不被支持 ⇒ 该 server 失败但
         别人照旧、`shutdown` 只摘自己的工具、`resync` 撤销失效名、析构不挂死
      ② 断言对象是 `build_tool_declarations`（`declared` **和** `deferred` 都不许出现），
      不是 registry（§三 治理链：拿 registry 断言会让覆盖变弱）。
- [x] T6.5 **改进提案 AC-2 的宿主级 e2e**（交接明确要求，`tasks.md` 原本没有这条任务）：
      `examples/pdk_chat_demo/tests/test_mcp_host_e2e.cpp`（3 cases / 34 断言）——
      AgentHarness turn 体 + 真 stdio 假 server + 放行/拒绝两种**自建**审批门：
      - AC-2：模型调用 `mcp__local__echo_tool` ⇒ 第 2 次 provider 请求的上下文里
        出现 `role:"tool"` 回填，且**按结构剥两层信封**后 `value` 仍是 JSON 整数
        （宿主级的硬约束 9 证据，不只是客户端级）
      - AC-5：拒绝型门 ⇒ server 侧原始字节日志里**没有** `tools/call`（有 `initialize`
        ⇒ 证明这条证据不是空的）
      - AC-3/AC-4：MCP 工具带 `input_schema` 进声明集 + 记在 `model_only` 账上
      ⚠️ T5.4 是**客户端级**（handler 直接 `registry.call_tool`），没过 turn 循环 /
      声明集 / 审批门 / 上下文回填 ⇒ **不能**拿它勾 AC-2（交接点名的混淆，已按 T6.5 补齐）。

### Phase 6 探针的两条诚实说明

- **P69（把 fetch 改串行）最初假绿**：原判据只断言「总耗时 < deadline」，
  而「串行 + 夹到剩余额度」也能满足 ⇒ 判据本身不对。已改成**能区分**的判据：
  两个各需 ~2s 的 server 在 3500ms 全局预算下必须**都**就绪（串行时第二个只剩 ~1.5s
  预算 ⇒ 必被截断）。改后 P69 转红（5 条断言失败）。
- **P78（把注册挪到 worker 线程）不可探**，且**没有**算作已拦。
  理由：现有测试与 TSan 都不会在 `start()` 期间读注册表（`ToolRegistry` 的写-写
  由 `mutation_mutex_` 挡住，竞争面是**写-读**，而读发生在 start 返回之后）。
  ⇒ 「worker 只拉取、主线程注册」目前是**防御性 + 受硬约束 12 措辞驱动**的选择，
  不是被测试强制的不变量。真要钉住它，需要一个「启动期间并发构声明集」的用例
  ——那属后续项（已登记，不在本 change 顺手扩）。

## Phase 7：收口

### 实施增量 critic 第 1 轮（1/2 已用）——结论与处置

结论：**APPROVE_WITH_CONDITIONS / mergeable: yes / 0 BLOCKER / 5 SHOULD_FIX + 2 NIT**，
带 `scope_exceeded: true`。报告落 `.rddf/reviews/2026-12-04-phase4-mcp-client-arch-review.md`。
按预算规则：无 BLOCKER ⇒ 不触发返工与复审；SHOULD_FIX 逐条**当批处置**（其中 2 条是**我自己
写下的安全主张不准**，不能只记不发）。

| # | finding | 处置 | 证据 |
|---|---------|------|------|
| **S1** | demo 有**两条 coordinator 路径、审批语义相反**；「`kModelOnly` 是审批门生效的唯一凭证」措辞过强（裸 `ToolCoordinator` 无 exposure 分支），且 `tasks.md` 与 e2e 注释两处把它写成 auto-approve、另两处写成空门 ⇒ 自相矛盾 | ① 先**实测**再改文案：一次性用例证明「裸 Coordinator + 放行回调」下 `kModelOnly` 工具**确实执行**（handler 被调 1 次），同工具在 `CoordinatorBackend` 无门时**被拒**；② 把它固化成 `test_mcp_tool_registry` 的 `MCP governance boundary`（两 SECTION 对照）；③ `mcp_registry.h` 8b 段、`tasks.md` ⓪ 表与 8b 行、e2e 头注释全部限定为「只在 `CoordinatorBackend` 路径上」 | `tests/test_mcp_tool_registry.cpp` §`MCP governance boundary`（4 断言） |
| **S2** | demo **默认配置**（`enable_turn_loop=false`）上 MCP 工具的失败原因是 legacy child-engine 里「工具未注册」，不是「审批被拒」⇒ 原 NOTE 归因错，会把用户引去查审批配置 | 启动输出补一条明确归因；底层 legacy 路径问题标 **scope_exceeded**（既有结构，本 change 不改） | `main.cpp` NOTE 第二条 |
| **S3** | 代码只收 `model_only/hidden`，而 `design.md` D5 仍写四档、`spec.md` 对允许集合**一字未提** ⇒ 归档会把矛盾冻进 archive | 按交接给 `[新增]` 的指定路径**补 spec delta**（新增 1 条 Requirement + 2 Scenario，含「绕过加载器时注册层收紧」）；⚠️ **没有**动 design D5 —— 放开 `direct/deferred` 仍留作者裁定（§七.2） | `openspec validate --strict` exit 0 |
| **S4** | 「registry 必须比 manager 活得久」只活在注释里，**无守卫**；违反即 UAF | **从 API 上消除该契约**：handler 改持 `shared_ptr<McpClient>`（不是裸指针）；`~McpManager` **不再碰注册表** ⇒ 顺序错了也只是可读失败，不是悬垂访问。补反序析构守卫用例 | `test_mcp_startup_concurrency` §`manager destroyed BEFORE the registry` |
| **S5** | ① 二次 `start()` 会丢弃旧 Server 但**旧工具留在表里** ⇒ 新一轮同名撞 already registered 被判 conflict ⇒「server 就绪了但工具不见了」；② demo 从不调 `resync()` ⇒ 重握手后持陈旧工具集 | ① `start()` 增加可重入处理（同一 registry 上先摘旧工具再起新的）+ 守卫用例；② 作为**已知边界**在启动输出里明说（自动重注册会在工作线程改无锁读的注册表 = data race，故**故意不自动做**） | `test_mcp_startup_concurrency` §`start() twice on the same registry` |
| NIT-1 | `resync()` 里「持锁发网络请求是有意为之之外的例外」语义不通 | 重写为可判读的版本，并说清代价边界（工具 handler **不经**该锁 ⇒ 常规调用不会被 resync 串行化） | `mcp_manager.cpp` |
| NIT-2 | P78 不可探的诚实标注 | **保留**（critic 明确说这条标注是对的） | `tasks.md` Phase 6 末段 |

⚠️ **S4 的一条自我纠正（重要，别略过）**：反序析构守卫**最初是假绿** ——
把 handler 改回裸 `McpClient*` 的突变体（P83）跑普通构建**仍然全绿**，
因为释放后的内存未被毒化，调用只是返回了可读失败 ⇒ 该用例**证明不了**没有 UAF。
补做 ASan 定向（同一用例 × {现实现, P83 突变体}）才能区分：
现实现必须干净、突变体必须报 heap-use-after-free。结果见 §T7.1 的 ASan 行。

### 检查项

- [x] T7.1 门禁（口径 = §⓪ 门禁基线表）：**critic 修复批后复跑**
      根 run（含 examples 聚合）`ctest -LE must_realllm -j2 -E test_skill_interpreter --timeout 300`
      ⇒ **323/323**（基线 315 + 新增 8）
      + examples `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm` ⇒ **47/47**（46 + `test_mcp_host_e2e`）
      + `adr_lint` ✓ · `docs_drift_audit` **0 DRIFT / 0 WARNING** · `gen-improvement-index --check` ✓（99 份）
      + `test_sync_pdk_contract.sh` **0 错误 / contract 头仍 17**（D8 未触发，实证见下）
      + `check-httplib-no-follow-location.sh` ✓ · `housekeeping` 3/3
- [x] T7.1b **TSan 定向**（本 change 有真线程扇出）：8 个 `test_mcp_*` binary **0 warning**。
      ⚠️ 本轮 TSan **最初是假绿**并已纠正：`build-tsan-mcp` 的 `file(GLOB)` 缓存生成于新增测试文件之前，
      `make` 在第一个缺失目标即中止，而 `grep -c` 把「二进制不存在」也计成 0 warning（实测只有 4/8 存在）
      ⇒ 重新 configure + **逐个校验「二进制存在 且 All tests passed」**后才计数。
      ⚠️ 顺带：TSan 树**不能**放 `build/` 下（`housekeeping_no_nested_configure` 只放行
      `CMakePresets.json` 声明的 `build/<presetName>`）⇒ 用仓库根的 `build-tsan-mcp/` 并登记 `.gitignore`。
      既有的 `build/tsan` 缓存指向已不存在的旧 checkout（`/workspace/project/HydraForge`）⇒ **不可用**；
      本会话**没有删它**（不是本回合创建的工件），已在此登记建议作者清理。
- [x] T7.1c **ASan 开关的坑（差点得出假结论，记下来防再踩）**：
      根 `CMakeLists.txt` **只有** `AGENTICDSL_ENABLE_TSAN` 选项，**没有** `AGENTICDSL_ENABLE_ASAN`
      （ASan 走 `CMakePresets.json` 的 `asan` 预设 = 直接设 `CMAKE_CXX_FLAGS=-fsanitize=address`）
      ⇒ 用 `-DAGENTICDSL_ENABLE_ASAN=ON` 配出来的树**配置/编译/链接全都不报错**，
      但二进制里**一个 `__asan` 符号都没有** ⇒ 拿它跑出的「ASan 干净」是**纯假结论**。
      本会话实测踩到（第一棵 `build-asan-mcp` 就是这样，`nm | grep -c __asan` = 0）。
      **判据**：任何 ASan/TSan 结论之前，先 `nm <binary> | grep -c __asan`（或 `_tsan`）确认 > 0。
      ⇒ S4 那条反序析构守卫在**普通构建下证明不了**没有 UAF（释放内存未毒化 ⇒ 调用只是返回可读失败，
      P83 突变体照样全绿）⇒ ASan 定向结果见本表最后一行。
- [x] T7.2 `openspec validate --strict` **实跑 exit 0**（改名**前**跑的）⇒ 已 `git mv` 至
      `archive/2026-12-05-phase4-mcp-client/`（`.openspec.yaml` 的 `created` 保持 2026-12-04 不改）；
      完整性用 `git ls-files` 验 **5 文件** tracked（archive 被 `.gitignore` 排除 ⇒ `git status` 看不到）
      ⇒ validate 已 **exit 0**（含 S3 补的那条 exposure 允许集合 Requirement）；
      `git mv` 归档放在 critic 修复批 commit **之后**（改名后旧名不存在 ⇒ validate 必须先跑）
- [x] T7.3 as-built **§三.2 逐条矩阵**更新（#42 状态与证据）+ §三 复算 + §四.1 归属
      ⇒ §三 新增现状行 **55 ✅ / 13 🟡 / 11 ❌ / 2 ⚠ = 61.5/81 = 75.9%，O1 55（不变）**；
      §三.2 #42 行 ❌→🟡（写明「全局部分已落地 / 项目级待 4.4」+ 不记 ✅ 的理由 + 7 条显式不做）；
      §四.1 口径改 🟡13 / ❌11 ⇒ **总数仍 26**（#42 只是从 ❌ 挪进 🟡，不是关闭）
- [x] T7.4 improvement `coding-agent-mcp-client` 的 AC 勾选 + Status；
      `gen-improvement-index.py` + `docs/active-status.md` + roadmap §六/§十
      ⇒ improvement：AC-1..AC-5 **逐条带证据**（AC-1 显式标「本地假 server 等价替代 + 降级理由」）
      + 新增「已知边界」7 条 + Status 🔴 OPEN → **🟡 PARTIAL**；索引已重生成并 `--check` 通过；
      roadmap §六 已加 4.1 进展、#42 行改 🟡、出口算式重列（终点 **65.5/81 = 80.9% / O1 60 不变**）；
      `docs/active-status.md` 待归档后一并改（active 1 → 0）
- [x] T7.5 commit 完成：T1 `9bec2d7d` · T2 `7fd73353` · T3 `1069bc1c` · T4 `e9e2cf14` ·
      T5 `4a234a80` · T6 `213a8f54` · critic 修复批 `a523acea` + 收口批（归档 + 数订正）。
      ⇒ **push 等作者确认**（未 push）

## 遗留（**不在本 change 范围**）

- **legacy HTTP+SSE transport**：规范已用 Streamable HTTP **替换**（2024-11-05 那版），兼容指南存在
  ⇒ 本期**不做**。
- **resources / prompts / sampling / elicitation / roots**：2025-11-25 规范里都是**正式能力**
  （server 侧 resources/prompts/logging/completions；client 侧 roots/sampling/elicitation/tasks）
  ⇒ 本期**只做 tools**，客户端能力声明为空。
- **GET 监听 / DELETE 终止**：规范分别是 MAY / SHOULD ⇒ 本期**不做**。
- **项目级 `.hydraforge/mcp.json`**：属 **4.4**（依赖项目信任 ⇒ 依赖 4.3）。
- **MCP server 方向**：ADR-0076（🔍 Proposed，gated）⇒ 本 change **不改**它。
- **「可信 server」标记**（可让 `readOnlyHint` 免审批）：本期**不做** ⇒ 外部 MCP 工具一律走审批门。
