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
- ctest：**371/371 PASS**（`-LE must_realllm`；load 20.3/21.4/20.6 下**连跑 3 轮全绿**）；
  `ctest -N` 总 **384**（= 371 + must_realllm 13）。must_realllm 13 项本机无 API key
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

▶ P1-4 **6 份 phase-7 GATED 提案的 GATED 理由已过期**
  `.rddf/improvements/from-roadmap-phase-7-control-{client,prompts,resources,stdio,token,tools}.md`
  的理由仍是「Phase 7a 3/6 FAIL（2026-09-02）」，而 C1（2026-09-03）与 C5（2026-12-11）
  已转 PASS ⇒ 现 5/6，唯一 FAIL 是 C2（外部约束，`--relaxed` 下非阻塞）。
  ⇒ 要么复评后改状态，要么**明确维持暂缓并写新理由**。
  ⚠️ 2026-12-14 的 R3 裁决写的是「GATED 6 份维持挂起」，但那是基于**旧的 C1/C5 事实**做的
  ⇒ 该裁决的前提已变，须重新裁决（**作者决定，不要代决**）。
  ⚠️ Phase 8a 另有独立门禁（Phase 7a ship ≥3 个月），别混。

▶ P1-5 **`coding-agent-tool-protocol` 提案文件陈旧 ⇒ 状态可复评**
  该文件 Status 自述残余 =「#35 的 update 事件（判定不适用）+ #36 调用前 block/改参」，
  但 as-built §三.2 记 **#36 = ✅**（2026-12-03 的 3.2a hook 通路）、
  **#35 = ✅**（2026-12-09）⇒ **两项残余都已闭合**。
  ⇒ 2026-12-14 R3 裁决拿 #36 当阻挡项的**理由已失效** ⇒ 该提案可复评是否转 SHIPPED。
  ⚠️ 复评前先核对提案正文里是否还有别的 AC 未兑现（不要只看 Status 行的自述）。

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

▶ P2-8 **K 组产品条目在下游尚未立项**：3 条 product（#79 键位 / #80 主题 / #81 扩展 UI）
  + #52 的 UI 面已定归属 AgentForge，但下游仓**一份提案都没有**。
  ⚠️ AgentForge **没有 openspec / .rddf 治理**（只有 2 个 docs 文件 + ADR-AF-001）⇒
  下游要立自己的提案体系，还是继续用 ADR-AF-001 的「决策日志 + 状态更新规则」轻量形态，
  **需要作者拍板**。

▶ P2-9 **AgentForge 的 TUI 还没写**：`vendor/ftxui` 现在是**可链接的库**
  （`screen`/`dom`/`component`），但 `src/main.cpp` 仍是纯文本打印。
  ⇒ TUI 骨架是下一块产品面（也可先不做，取决于 P2-8 的定位裁决）。

▶ P2-10 **AgentForge 4 个未跟踪文件**：`AGENTS.md` / `.opencode.json` / `.mcp.json` / `.omo/`
  ⚠️ 其中 `.mcp.json` 与 `.opencode.json` 的 `cwd` 仍指向**旧环境路径**
  `/workspace/project/AgentForge`（现在是 `/workspace/main/AgentForge`）
  ⇒ **提交前必须改路径**，否则把 stale 路径带进仓库。
  ⚠️ `AGENTS.md` 内容是过时的 code-review-graph 说明（该工具名按 AGENTS.md 已作废）⇒ 要重写。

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
  load 20~21 下 3 轮 371/371 全绿。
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

【建议的执行顺序（作者确认后再动）】
  1. ~~P0-1 同步独立仓~~ ✅ **已完成（2026-12-15，commit `d9e5004` 已 push）**
  2. ~~P0-2 给 SDK 打包加自动化守卫~~ ✅ **已完成（2026-12-15，2 个 ctest + CI job `sdk-package`）**
  3. P1-5 / P1-6 / P1-7 三份 PARTIAL 提案的残余复评（**状态上调要作者拍板**）
  4. P1-4 六份 GATED 提案的复评（同样要作者拍板）
  5. P1-3 等 PDK 债修完再把 `check_pdk_closure.py` 接线
  6. P2-8/P2-9/P2-10 在 AgentForge 侧推进（先要作者定 AgentForge 的定位与治理形态）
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
