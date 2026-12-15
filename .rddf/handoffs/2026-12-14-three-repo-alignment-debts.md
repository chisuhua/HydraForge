# 新会话启动提示词 — HydraForge（2026-12-14，三仓对齐之后的遗留清单）

> 用法：新开会话，把下面「提示词正文」整段粘给 build agent（或先让它读本文件）。
> 本文件是**遗留台账 + 下一轮施工单**，不是流水账。

---

## 提示词正文

```
【任务】清掉上一轮「AgentForge / hydraforge-pdk / HydraForge 三仓对齐」留下的遗留与债务。
优先级：**P0 两项是「已交付的东西其实没落地」**，必须先做；P1 是工具/治理债；
P2 在下游仓（AgentForge）；P3 是 doctor 剩余项（其中一条是误报，别去"修"）。

【项目】/workspace/main/HydraForge（C++20/23，CMake；角色 builder）。
⚠️ 本机是**共享机器**：load 在 2~38 之间波动（其它会话在编译）。
⇒ timing 类测试单次结果不可信，判定要看多轮 + 记录当时的 load。

【起点状态（2026-12-14 收盘，已实测验证）】
- 工作树干净；**未推 commit 3 个**（`69831afc` PDK 债提案 / `64bb78b4` MCP flaky 修复 /
  `470e0005` 提案生成器大小写修复）—— 远端 refs/heads/main 还停在上一个 commit。
- ctest：**373/373 PASS**（`-LE must_realllm`；load 20.3/21.4/20.6 下**连跑 3 轮全绿**；
  其中含 2026-12-15 新增的 2 个 SDK 包守卫）；
  `ctest -N` 总 **386**（= 373 + must_realllm 13）。must_realllm 13 项本机无 API key
  ⇒ **未跑**，CI 亦主动 skip —— 不是「通过」。
- 治理脚本 9 个 + `openspec validate --specs`（132 passed）全绿；新增 housekeeping 2 个
  （`housekeeping_sdk_archive_list` + 其 selftest）。
- `rddf doctor`：**0 CRITICAL · 169 WARNING · 6 INFO**（分布见 §P3）。
- 提案台账：**112 份** —— SHIPPED 67 · PARTIAL 17 · OPEN 1 · GATED 6 · SUPERSEDED 12 ·
  CANCELLED 8 · FUTURE-TRACKER 1。openspec active = **0**。
- pi 对齐：Phase 0–4 **全部达成**，加权 **66.5/81 = 82.1%**、**O1 62**；
  剩余 19 条里 5 条不采用/不计分、3 条纯产品层（已移交 AgentForge）、4 条两半、3 条 core。
- Phase 7a 启动条件：**5/6 PASS**（C1 ✅ 2026-09-03、C5 ✅ 2026-12-11；
  唯一 FAIL = C2 Solo Dev 容量，`--relaxed` 下非阻塞）。

────────────────────────────────────────────────────────────
【P0 —— 2026-12-15 已完成 ✅】

▶ P0-1 **`hydraforge-pdk` 独立仓已重新同步并发布** ✅
  上一轮改了 `scripts/sync-pdk.sh`（install/EXPORT + Config.cmake + 版本同源 +
  nlohmann 随包 + 离线全量生成模式），但**只生成到了 /tmp 的验证副本** ⇒ GitHub 上的
  `hydraforge-pdk` 仍无 `find_package` 支持。
  **2026-12-15 已做**：先离线生成预览（确认只动 3 个文件：`CMakeLists.txt` +38 /
  `README.md` ±1 / `agent_macros.h` ±1；`execution_policy.h` 的 +114 行**远端早已有**）
  → 独立仓工作树干净 → 真同步 → commit `d9e5004` → **已 push**（远端 main == `d9e5004`）。
  脚本自带验证全过（独立仓 build + 3/3 ctest + 2 个 example）。
  **端到端复验**：从**已发布**的独立仓 install 出 `hydraforge_pdkConfig.cmake` /
  `ConfigVersion.cmake` / `Targets.cmake` ⇒ 下游 `find_package(hydraforge_pdk 0.1 REQUIRED)`
  + `hydraforge::pdk` **编译并运行通过**。

▶ P0-2 **SDK 打包已有自动化守卫** ✅
  新增 `scripts/verify_sdk_package.sh`（两档）+ 2 个 ctest + CI 独立 job `sdk-package`：
  - `--surface`（≈2s）：Config/ConfigVersion 存在 · **Config 列出的每个归档都真的装出来** ·
    ODR 宏契约在**属性块**里 · `LINK_GROUP:RESCAN` 在**属性块**里 · 关键公共头齐备；
  - `--consume`（≈28s）：额外生成 PDK 包（离线、不发布）+ 编译并运行一个**极小 consumer**
    （`#include <httplib.h>` + `#error` 验 ODR 宏；调 `LLMProviderFactory::create`
    ⇒ 链接器必须拉进 `cloud_adapter.cpp.o` ⇒ **抓静态链接顺序**；`ToolResult::success` ⇒ 抓漏库）。
  - 注册在**根** `CMakeLists.txt` 的 SDK 块内（不在 `tests/`）⇒ ① 不开
    `AGENTICDSL_BUILD_TESTS` 的树也能跑 ②「测试存在」本身即「SDK 已启用」的信号。
  - `scripts/sync-pdk.sh` 新增 `PDK_SYNC_SKIP_VERIFY=1`（生成与验证分离；**发布路径必须保持 0**）。
  ⚠️ 两条判据的「假绿」都是**突变体当场抓出来的**：① 全文 grep 被注释行骗过
  ② 仍被引号字符串里的说明文字骗过 ⇒ 最终改成「按属性块定位 + 排除注释行」。

▶ **全链复验（2026-12-15）**：把**已发布的** PDK 与 SDK 装进**同一个 prefix** ⇒
  AgentForge 只给 `CMAKE_PREFIX_PATH=<该 prefix>` 即可构建 ⇒ 二进制输出
  `HydraForge runtime: assembled (ChatSession)` + `probe tool registered: yes`。
  ⇒ **两家可以装在同一个 prefix**，下游只需一个 `CMAKE_PREFIX_PATH`。

────────────────────────────────────────────────────────────
【P1 —— 本仓可做的工具/治理债】

▶ P1-3 `tools/check_pdk_closure.py` **未注册 ctest**
  它对当前状态 exit 1（J1 公共面泄漏 15 处 / J2 期望 66 实有 23、缺 43 个头）
  ⇒ 注册会当场把门禁变红。等 PDK 债修完再接线（先让缺口可见，再修到绿）。
  它的 J2「缺 43」里含 `agent_loops/*`(6) 与 `cross_cutting/*`(8) 等**废弃面/内部面**
  ⇒ **不要**一次性全发；见提案 `pdk-standalone-header-closure` 的「附」段。

▶ P1-4 **6 份 phase-7 GATED 提案的 GATED 理由已过期** —— ✅ **2026-12-15 已处置**
  旧理由「Phase 7a 3/6 FAIL（2026-09-02）」**已失效**（C1 2026-09-03 ✅ / C5 2026-12-11 ✅
  ⇒ 现 5/6，唯一 FAIL 是 C2，外部约束，`--relaxed` 下非阻塞）。
  **作者裁决（2026-12-15）+ 已落地**：
  - `from-roadmap-phase-7-control-client` ⇒ **⛔ SUPERSEDED**（能力已被已 ship 的
    `src/common/mcp/mcp_{client,manager,registry,tool_naming}.cpp` 完全覆盖**且更强**；
    且它的命名约定 `mcp_external/` 已被 Pi 约定 `mcp__<server>__<tool>` 取代 ⇒ 照做会产出
    与已 ship 面不一致的第二套命名）。
  - 其余 5 份（server 侧）⇒ **维持 ⏸ GATED，但理由改写**为真的那条：
    ① **ADR-0076 仍是 🔍 Proposed**（门槛「AgentForge ≥ Sprint 25（已达成）+ Solo Dev ≥2 人
    （未达成）」）；② 本组要做 **MCP server 方向** ⇒ 与 ADR-0050「Phase 6 服务化结构性暂缓」
    是同一件事的两种说法 ⇒ **服务化路线未决**。
    **复评触发条件**：ADR-0076 翻牌（oracle→critic）+ 作者裁定服务化路线，二者满足即可启动。
  - ⚠️ 现状核对：核心**只有 MCP client**，**server 侧完全未实现** ⇒ 本组**不是**已 ship 能力的重复。
  ⚠️ Phase 8a 另有独立门禁（Phase 7a ship ≥3 个月），别混。

▶ P1-5 **`coding-agent-tool-protocol` 提案文件陈旧 ⇒ 状态可复评** —— ✅ **2026-12-15 已转 SHIPPED**
  该文件 Status 自述残余 =「#35 的 update 事件（判定不适用）+ #36 调用前 block/改参」，
  但 as-built §三.2 记 **#36 = ✅**（2026-12-03 的 3.2a hook 通路）、
  **#35 = ✅**（2026-12-09）⇒ **两项残余都已闭合**。
  ⇒ 2026-12-14 R3 裁决拿 #36 当阻挡项的**理由已失效**。
  **实际做法（不是盲转）**：先逐条核对 AC 段 5 个未勾的框（V1/V2/V3/V4a/V4b/V6），
  每条找到守卫 file:line 才勾（V6 按 ADR-0091 §五 已降级 ⇒ 按 N/A 收口）；
  再回写残余清单；再给 ADR-0091 `:71` 加**日期化订正**（原文保留）。
  ⇒ 四件事同一个 commit，避免「Status 说 SHIPPED、正文说还差 #35/#36」的自相矛盾。
  ⚠️ 同族陈旧（**已一并订正**）：ADR-0091 `:71` 那句「#35/#36 均需新提案或 §七.2 的接线」
  对 #35/#36 已不成立；但 **§七.2 的事件/审计族统一**（`tool.audit.*` 与 `harness.turn.*`
  的归属）仍是**独立的、未完成**的工作项 —— 它不在 #35/#36 的定义范围内。

▶ P1-6 **`coding-agent-turn-loop` 的残余是真的**：ADR-0090 `:275` 的
  `- [ ] **V8**`（契约同步清单：ADR-0089 v1.4 三处 `[[deprecated]]` 消息 / ADR-0021 §3.2 /
  `docs/specs/architecture.md` 等，逐条核对 §七 两栏）**仍未勾**。
  ⇒ 要么执行 V8 的逐条核对并勾，要么明确记为残余。**勾选前必须真的核对**（不许空勾）。

▶ P1-7 **另外两份 pi-alignment PARTIAL 的残余**（真实存在）：
  - `coding-agent-interfaces`：主 AC「三种模式结果等价」**无判定方法**
    ⇒ 要么补一个可跑脚本，要么把该 AC 降级措辞。
  - `coding-agent-extension-surface`：`session.before_fork` / `session.before_switch`
    两个门控点**未接线**（grep 不到、未进事件目录）。
  ⚠️ 2026-12-14 R3 裁决说「17 份 PARTIAL 全部有据可保留，不代作者上调任何状态」——
  但它对 tool-protocol 的**依据**已被 P1-5 推翻 ⇒ 那条裁决需要局部重做（不是全部推翻）。

────────────────────────────────────────────────────────────
【P2 —— 产品侧，在下游仓 AgentForge（/workspace/main/AgentForge）】

▶ P2-8 **K 组产品条目在下游尚未立项** —— ✅ **2026-12-15 已裁决并落地**
  3 条 product（#79 键位 / #80 主题 / #81 扩展 UI）+ #52 的 UI 面已定归属 AgentForge。
  **作者裁决（2026-12-15）：当前不立项 + 治理形态用轻量单人范式**。已在 AgentForge 侧落地：
  - `docs/ADR-AF-001-design.md` 新增**决策 9**（治理形态：GitHub Issue 单一审查入口 +
    本 ADR 决策日志 + `docs/ADR-AF-XXX-*.md` 编号约定；**不引入** rdd-workflow）+ 决策日志 2 行；
  - 附「Pi 对齐 product 层 4 条 ⇒ 当前不立项」，并写死**触发条件**：
    本仓定位由「工程验证」升级为「正式产品」⇒ 届时**合并成一个提案**（交互面重写），不是 3 个；
  - `AGENTS.md` 重写（见 P2-10）+ `README.md` 增「治理形态 / 与 HydraForge 的关系」两节。
  ⇒ **后续**：若作者决定升级 AgentForge 为产品，才需要开 K 组 product 提案（本仓侧一个合并提案）。

▶ P2-9 **AgentForge 的 TUI 还没写**：`vendor/ftxui` 现在是**可链接的库**
  （`screen`/`dom`/`component`），但 `src/main.cpp` 仍是纯文本打印。
  ⇒ TUI 骨架是下一块产品面（也可先不做，取决于 P2-8 的定位裁决 —— **当前裁决是「工程验证」** ⇒ 不做）。

▶ P2-10 **AgentForge 4 个未跟踪文件** —— ✅ **2026-12-15 已处置**（含一处**误报订正**）
  - `AGENTS.md` ⇒ **已重写并提交**（原文是**已作废**的 code-review-graph 说明；
    新版 = 定位与边界 · 构建/测试命令（含 SDK+PDK 同 prefix 的安装前置）· 架构速查 ·
    治理形态 · 状态指针；**不承载计数类快照**）。
  - `.mcp.json` / `.opencode.json` / `.omo/` ⇒ **机器特定**（含绝对路径的 python venv 与 cwd）
    ⇒ 加进 `.gitignore`，**不进仓库**。
  - ⚠️ **订正本文件此前的一条误报**：这里原写「`.mcp.json`/`.opencode.json` 的 `cwd` 仍指向
    旧路径 `/workspace/project/AgentForge`」—— 2026-12-15 复核实测**已是**正确的
    `/workspace/main/AgentForge` ⇒ **该路径问题不存在**，无须修改。（记录在此以免下轮重复排查。）

▶ P2-11 AgentForge `docs/plans/local-llama-integration.md` 的 C-1..C-4 **全不满足**
  ⇒ 本地 LLM 线**暂不动**（与主线无冲突，不必每轮重看）。

────────────────────────────────────────────────────────────
【P3 —— doctor 剩余项；其中一条是误报，别去"修"】

`rddf doctor` = 0 CRITICAL · 169 WARNING · 6 INFO：
  - **158 = 上游口径**（112 improvement-frontmatter-consistency + 46 improvement-status）
    ⇒ 已登记（R5），本仓不做，等上游。
  - **2 × `review-debt.unticketed-marker`（`tools/docs_drift_audit.py:332` / `:659`）= 误报**：
    那两行是**正则/集合字面量**里的 `TODO` 字符串
    （`r"...|\[\s*TODO\s*\]"` 与 `{"ADR","FTXUI","TODO",...}`），review-debt 扫描器按 grep 命中。
    ⚠️ **不要**给它们加 ticket id（那只会污染源码）。已在上一轮排查中确认。
  - **4 × `layout.class-mismatch`**：`.gitignore` 与 ADR-0026 的 class 不一致
    （`state` / `detectors` / `actions` / `issues` 被标 runtime-only 却没被 gitignore）
  - **1 × `layout.missing-required`**：`.rddf/roadmap.md` 缺失 ⇒ R6 已登记「本仓不做」
    （它的写入方会改写 AGENTS.md ⇒ 撞 ADR-0093 的 ratchet）。
  - **1 × `ai-context-bootstrap`**：根 AGENTS.md 无 Layer 0 块 ⇒ `rddf setup ai-context`。
  - 6 × INFO：其中 `layout.unregistered` 提示 `.rddf/audits` 与 `.rddf/handoffs`
    不在上游 `RDFF_LAYOUT` ⇒ 按 ADR-0093 D3 是**本仓有意设的落点**，保持现状。

────────────────────────────────────────────────────────────
【这一轮做过的（不用重做，但要知道它们的存在）】
- pi 对齐核心层收官 + K 组三层归属（as-built §四.1a B + roadmap §六末段）；
  **product 条目移交 AgentForge、core 3 条留 Phase 5 候选、两半 4 条需协同**。
- D1 SDK 包（形态 3b「头 + 归档 + 手写 Config」）已落地；下游一行
  `find_package(hydraforge REQUIRED)` + `hydraforge::runtime` 即可消费；
  Config 携带 **ODR 宏契约**（`CPPHTTPLIB_OPENSSL_SUPPORT`）。
- PDK 独立仓的 `find_package` 支持（install/EXPORT + Config + 版本同源）**已在脚本里实现**，
  但**没同步到独立仓**（= P0-1）。
- `chat_session.h` 已去掉 `<core/engine.h>` / `<core/session_manager.h>`
  （公共头对 `src/` 的耦合点 2 → 0）。
- MCP 家族 4 处负载敏感断言已收（预算算术 / liveness / 放大差异），
  load 20~21 下 3 轮 371/371 全绿（**注**：该数字是加 2 个 SDK 守卫**之前**的；加完后为 373/373）。
- 提案生成器 `tools/new-improvement.py` 的大小写 bug 已修（此前「唯一创建入口」必失败）。

【门禁命令（每项完成后全跑；前 11 条 = commit 门禁自动跑的那 11 条）】
  ctest --test-dir build-test -LE must_realllm -j4
  python3 tools/adr_lint.py
  python3 tools/docs_drift_audit.py
  python3 tools/check_adr_status_parity.py
  python3 tools/gen-improvement-index.py --check
  python3 tools/check_rddf_status.py
  python3 tools/check_agents_md_shape.py
  python3 tools/verify_agents_migration.py
  python3 tools/check_improvement_ledger.py
  python3 tools/check_sdk_archive_list.py
  openspec validate --specs
  # 额外（非常驻门禁，但用得上）：
  python3 tools/check_pdk_closure.py          # ⚠️ 当前 exit 1（已知缺口，见 P1-3）
  python3 tools/check_pdk_closure.py --self-test
  rddf doctor                                # 诊断（0 CRITICAL · 169 WARNING 是当前基线）
  python3 scripts/check-known-defects.py

【不要做的事】
- ❌ 不要把 K 组 product 条目拆回引擎待办去「凑覆盖」—— roadmap §六已写死该约束
  （本仓无组件模型 ⇒ 造出来的 UI API 没有消费者）。
- ❌ 不要为了把 doctor 的 169 WARNING 清零而给 `docs_drift_audit.py` 的正则字面量加 ticket id
  （误报，见 P3）。
- ❌ 不要在 `PDK_SYNC_WORK_DIR` 指向的独立仓**有本地改动**时跑同步
  （脚本 `git add -A` ⇒ 会把无关内容发布出去）。
- ❌ 不要在没跑过 dry-run、没把内容念给作者确认前就 `push` 独立仓。
- ❌ 不要手写提案 —— 用 `python3 tools/new-improvement.py <name> --priority "🟠 P2" --topic "…"`
  （已修好大小写；手写漏任一处会让 `housekeeping_improvement_index` / `_ledger` 红）。
- ❌ 不要凭「单次跑绿」判定 timing 类测试稳定（本机 load 2~38 波动）。
- ❌ 不要在 `.rddf/audits/` 或 `.rddf/handoffs/` 新建文件而**不**在
  `tools/check_agents_md_shape.py` 的 `TARGETS` 登记（判据 ⑦ 会当场红；
  登记的行数上限 = 该文件**实测行数**）。
- ❌ 不要代作者决定 Phase 7 是否启动 / 6 份 GATED 提案改不改状态 / AgentForge 的治理形态。
  ⇒ P1-4 / P1-5 / P2-8 **已于 2026-12-15 裁决并落地**（见各段）；**不要**再重复裁决。

【建议的执行顺序（作者确认后再动）】
  1. ~~P0-1 同步独立仓~~ ✅ **已完成（2026-12-15，commit `d9e5004` 已 push）**
  2. ~~P0-2 给 SDK 打包加自动化守卫~~ ✅ **已完成（2026-12-15，2 个 ctest + CI job `sdk-package`）**
  3. ~~P1-4 六份 GATED 提案的复评~~ ✅ **已完成（2026-12-15：client→SUPERSEDED + 5 份改写理由）**
  4. ~~P1-5 tool-protocol 残余复评~~ ✅ **已完成（2026-12-15：逐条核对 AC → 转 SHIPPED）**
  5. ~~P2-8 AgentForge 治理形态 + K 组立项裁决~~ ✅ **已完成（2026-12-15：决策 9 + 不立项 + 触发条件）**
  6. P1-6 / P1-7 三份 PARTIAL 提案的残余复评（**状态上调要作者拍板**；P1-6 = ADR-0090 V8 逐条核对）
  7. P1-3 等 PDK 债修完再把 `check_pdk_closure.py` 接线
  8. P2-9 TUI 骨架 —— **当前不做**（定位是「工程验证」）

【⚠️ 2026-12-15 实测的新风险：构建树会被同仓的其它会话清空】
  提交 P1-4/P1-5 时 `build-test/` **只剩一个 `examples/` 目录**（`CMakeCache.txt` 没了），
  `build/` 与 `build-sdk/` 也被清空 ⇒ commit 门禁的 `cmake --build build-test` 直接报
  「could not load cache」。同机有 **3 个以上 opencode 进程**在本仓 ⇒ 这是**共享机常态**，
  不是本仓的 bug。
  ⇒ 遇到时的处置：`cmake -S . -B build-test -DAGENTICDSL_BUILD_TESTS=ON
  -DAGENTICDSL_BUILD_EXAMPLES=ON -DAGENTICDSL_INSTALL_SDK=ON` 重新配置（≈1 分钟）
  + 全量重建（**数十分钟**，建议后台跑）。
  ⚠️ **三个选项都要给**：漏 `-DAGENTICDSL_BUILD_EXAMPLES=ON` ⇒ examples 的测试**不注册**
  ⇒ `ctest -N` 只有 **312**（而不是 386）⇒ `docs_drift_audit` 的 Scenario 6 会报
  「Total ctest 声明 386, 实测 312」—— 那是**配置漏项**，不是文档漂移，**不要**去改状态板的数字。
  ⇒ **因此**：本文件「起点状态」里的 ctest 数字（373/373 等）是**当时实测**，
  不保证下一轮的构建树还在 —— 门禁跑不起来时先怀疑构建树被清，而不是先怀疑代码。

```

---

## 附：本文件的登记要求

`.rddf/handoffs/` 下的每个 `*.md` 都必须在 `tools/check_agents_md_shape.py` 的 `TARGETS`
里登记（判据 ⑦：目录型落点）。登记格式 = `("<相对路径>", <实测行数上限>)`，
行数上限取本文件的**实测行数**（ratchet 只减不增）。

新增文件后**立刻**跑：

```
python3 tools/check_agents_md_shape.py
```

未登记 ⇒ 当场红。
