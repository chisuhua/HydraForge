# coding-agent-extension-surface

**优先级**: 🟠 P1 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §G (52-59)
**阶段**: pi-alignment P3（3.2） | **分类**: extensibility | **类型**: feature
**主题**: 扩展事件面（session/turn/tool/model/compact）+ 门控语义 + 命令模板 + Agent Skills 兼容
**Baseline items**: #36 #52 #53 #54 #55 #56 #57 #58（#59 packages 非目标）

## Status: ✅ SHIPPED（2026-12-16 作者批准翻牌；3.2a/3.2b/3.2c 全 shipped：事件目录 #53（3.2b 目录面；K 组「完整生命周期事件面」#53 仍 🟡 / 写死不立项）· 组合语义 #54 · 自定义状态 #55 · 统一注册 #52 · 资源发现 #56 · 模板规范 #58 · Skills frontmatter #57 —— 唯一残余 `session.before_fork`/`_switch` 门控点已于 2026-12-15 写死「当前不立项」+ 触发条件）

> **历史状态行（原文保留）**：🟡 PARTIAL（3.2a / D3-B hook 通路已于 2026-12-02 接通，条件 6 三条腿全绿；**3.2c（Skills frontmatter）已于 2026-12-03 部分达成** —— 四键解析（公共解析点 `include/agenticdsl/skill/skill_frontmatter.h`）+ `disable-model-invocation` ⇒ 不注入模型 skills 段 + `allowed-tools` ⇒ **执行期**工具白名单（越权在子进程侧被拒）；守卫 `test_skill_frontmatter` 5 例 / 23 断言 ⇒ core 302/302 + examples 41/41；change `2026-12-03-skills-frontmatter` 已归档。（「`allowed-tools` 与 1.4 暴露度策略对接 ⇒ **未列工具对模型不可见**」已于同日补齐，见下方 3.2c 条目）**3.2b（command 面 / 事件目录 / 组合语义 / 资源发现 / 自定义状态 / 模板）待做**。 **2026-12-03 3.2b 已落 2 项**：**#58**（模板占位符规范：公共实现 `include/agenticdsl/pdk/prompt_template.h`，`$N`/`$@`/`${N:-default}`/引号；守卫 10 例 / 43 断言，change `2026-12-03-prompt-template-placeholder-spec` 已归档）与 **#56**（资源目录可扩展：公共约定 `include/agenticdsl/pdk/resource_roots.h`，环境变量 `HYDRAFORGE_RESOURCE_DIRS` ⇒ 用户不改代码；守卫 6 例 / 24 断言 + 真实进程 e2e，change `2026-12-03-resource-discovery-extensible-roots` 已归档）⇒ **O1 47 / 加权 50.5/70 = 72.1%**（core 305/305 + examples 44/44）；**3.2b 余 #52 / #53 / #54 / #55****2026-12-03 验收债收口**：verifier 的 2 个守卫缺口已补（GAP-1 = RPC「后台路径异常不逃逸」的回归守卫 `test_pdk_chat_demo_rpc_error_containment` 2 例 / 10 断言；GAP-2 = frontmatter ⇒ capability ⇒ 子进程拒绝的端到端守卫 `test_skill_interpreter` 用例 7.4b + `test_skill_frontmatter.cpp` 头注释订正）⇒ change `2026-12-03-pi-alignment-guard-gaps` 已归档 ⇒ core 303/303 + examples 42/42。⚠️ **带外路径边界**：`handle_out_of_band` 的 8 条命令当前**无可达抛异常点** ⇒ 那侧 try/catch 是防御性代码（**按代码审阅记录，未假装有断言**）⇒ 待 3.2b 的 command 面 ABI 把扩展命令接进 RPC 后补一条带外用例）。**2026-12-03 3.2b 已落第 3 项 —— #53（扩展事件目录 + 门控面）**：公共 contract 头 `include/agenticdsl/contract/iextension_registry.h`（**目录单一真源** 15 个已接线主题 × 7 类别 × 通知/门控两类，⚠️ 只列已接线主题 ⇒ 插件不会订阅沉默主题）+ `IExtensionRegistry`（订阅/退订/派发/上下文变换）+ canonical ABI `pdk_register_extension`（ADR-0069 §8.3 ⇒ `PDK_CONTRACT_DEPS` 16 → **17** 头）+ 参考实现 `src/common/extensions/extension_registry.{h,cpp}`（通知类异常 fail-open / 门控类异常 **fail-closed**）+ loader 转发（宿主拥有 registry，ADR-0069 §8.1）+ harness 10 个派发点位。两条能力落地：`transform_context`（请求发出前**就地**剔除消息 ⇒ 该消息不出现在 provider 请求里）与 `tool.before_call` 门控（**阻断一次工具调用**，被拒调用仍回填错误结果 ⇒ 协议不断裂）。守卫 3 个文件：`test_extension_registry`（12 例）+ `test_extension_registry_e2e`（2 例，真实 `.so`）+ `test_pdk_chat_session_extension_events`（4 例，harness 接线）⇒ core 308/308 + examples 44/44；change `2026-12-03-extension-event-catalog` 已归档 ⇒ **O1 48 / 加权 51.0/70 = 72.9%**。**2026-12-03 3.2b 已落第 4 项 —— #54（组合语义 + 失败策略）**：订阅级 `ExtensionHandlerKind`（通知 / 就地变更 / 链式 / 门控 / 覆盖）+ `ExtensionFailurePolicy`（逐订阅 fail-open / fail-closed）+ 规则集 R1–R6（主题级否决权 / 链式认领 / 门控理由首条保留 / 失败 handler 无效果）+ **语义规范文档** `docs/specs/extension-events.md`（两层模型 + 五类语义表 + 派发算法 + 点位表 + 与 hook 面正交 + 扩展作者示例）⇒ 守卫 `test_extension_registry` 21 例 / 96 断言；change `2026-12-03-extension-handler-composition-semantics` 已归档 ⇒ **O1 49 / 加权 52.0/70 = 74.3%**（core 308/308 + examples 44/44）。**2026-12-03 3.2b 已落第 5 项 —— #55（扩展可持久化自定义状态）**：契约 `IExtensionStateStore`（追加 / 按扩展 id 读 / 读全部）+ 实现 `src/core/extension_state_store.{h,cpp}`（落**会话 entry 层**：写 = 追加 `type: "custom"` 的 entry；读 = 沿当前分支 entry 链过滤 ⇒ **重启后读回**；**不进模型上下文**）+ 投影把 `custom` / `custom_message` 认作**已知**类型（消除假告警）+ 宿主接线⇒ 守卫 `test_extension_state_store` 5 例 / 16 断言；change `2026-12-03-extension-persistent-state` 已归档 ⇒ **O1 50 / 加权 53.0/70 = 75.7%**（core 309/309 + examples 44/44；**加权阈值 ≥75% 达成**，O1 门 ≥53 仍差 3）。**2026-12-03 3.2b 已落第 6 项 —— #52（统一注册对象）**：插件经**同一个对象**（`IExtensionRegistry`）注册 tool / command / provider（命令面 ABI 由此诞生）；工具注册**转发**宿主 `IToolRegistry`（与既有 `pdk_register_tools` 同一份存储）；provider 创建**统一路径优先**、未注册回退 legacy 符号；装配顺序修正（命令注册表早于插件加载存在 ⇒ demo 提前构造 + 新增 `CommandRegistry::set_coordinator`）⇒ 守卫 `test_extension_registry` 25 例 + `test_extension_registry_e2e` 3 例；change `2026-12-03-extension-unified-registration` 已归档 ⇒ **O1 51 / 加权 53.5/70 = 76.4%**（core 309/309 + examples 44/44；O1 门 ≥53 仍差 2）。**2026-12-03 3.2c 残余已补 —— #57（`allowed-tools` ⇒ 未列工具对模型不可见）**：`HarnessConfig::skill_scope_resolver` ⇒ harness 每轮把作用域外工具放进 `ToolExposurePolicy::excludes`（复用 1.4 ⇒ 不下发 / 不进索引 / 按名调用被拒）；会话在「文件读命中技能 `SKILL.md`」时设作用域（粘性；空列表 ≠ 未声明）；守卫 `test_pdk_chat_session_skill_scope` 5 例 / 24 断言（含会话 E2E 与负向探针验证）⇒ change `2026-12-03-skills-per-turn-exposure` 已归档 ⇒ **O1 52 / 加权 54.0/70 = 77.1%**（core 310/310 + examples 44/44；O1 门 ≥53 仍差 1 = **#67**）。⚠️ **残余**：`session.before_fork`/`_switch` 门控点（未接线 ⇒ 未进目录） —— **2026-12-15 写死为「当前不立项」**（作者裁决，随 K 组 8 条同批）：**理由** = 门控点是**交互层宿主**的消费面（本仓 `IInteractionBus` 只提供投递，订阅方在下游）；而唯一的产品侧承接方 AgentForge 已裁决「定位 = 工程验证 ⇒ 不做 TUI」⇒ **无消费者**；且接线它们**不是**「加两个事件」—— 门控类 fail-closed + hook 寿命契约（`IToolHookRegistry` 无 unregister + `dlclose` 悬垂指针，见本文件六件套第 6 件）⇒ 约 2 人日且零观测者。**触发条件**：出现**带交互层的下游宿主**（AgentForge 定位升级为「正式产品」或另一个 SDK 消费方）**且**其提出该门控点的具体需求 ⇒ 届时与 #53 事件面补齐**合并成一个提案**接线。⚠️ 本裁决**不改任何条目的状态**（#53 仍 🟡、本提案仍 🟡 PARTIAL）—— 见 `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §六「K 组剩余 8 条写死为『当前不立项』」。


> **2026-12-16 作者批准翻牌 → ✅ SHIPPED**（上段为 2026-12-15 时的历史原文；其中「本提案仍 🟡 PARTIAL」已过时。唯一残余 `session.before_fork` / `_switch` 门控点已于 2026-12-15 写死「当前不立项」+ 触发条件 ⇒ 实质残余为零）

> ### metis 结论（2026-12-02，批量 1 轮；覆盖：本文件 + `coding-agent-tool-protocol` + `coding-agent-interfaces` + `chat-session-impl-dtor-race` + roadmap §五/§七/§十）
>
> **判定：本提案原稿有 2 处会让实施脱轨，已全部修入。** 逐条处置：
>
> | # | metis finding | 严重度 | 处置 |
> |---|---|---|---|
> | P0-2 | **五件套漏了「第 0 件」**：`PluginLoader::load_all/load_so` 只收 `IToolRegistry&`（`plugin_loader.h:74/85-88`），而 `pdk_register_hooks` 需要 `IToolHookRegistry&` ⇒ 做到第 2 件会卡住，最省事解法恰是 ADR-0069 §8.1 明文否决的「loader 自建 registry」 | 🔴 | ✅ 改为**六件套**（补第 0 件：loader 扩参）；loader 腿判据扩为「dlsym ≥1 **且实参来自宿主转发**」 |
> | P0-3 | 宿主腿 grep 可被 `// TODO: set_hook_registry` 骗绿；「两处实例注入同一个 registry」**无任何验证方法**（各 new 一个也能把其它 AC 做绿）；`tool.audit.denied` 不断言 payload 归因；WARN 自检无断言方式 | 🔴 | ✅ AC 全部加固：grep 钉 `set_hook_registry(` 带左括号；新增**行为判据**（注册一个 hook → chat 与 command 两路径各触发一次 Deny）；Deny 断言须带 hook 名 + `deny_reason`；Deny 与 ToolNotRegistered **比 `error_code`**；WARN 断言方式与**两个触发条件**写死 |
> | 歧义 | 「同一个 registry」在本仓有 4 个候选类型；「宿主」边界未定义（测试自建 coordinator 按字面全违规）；「宿主拥有」可能被读成**进程级 Meyers 单例**（本仓有 default logger 先例） | 🟠 | ✅ 新增「术语与边界」段：写明 = **`IToolHookRegistry`**；定义宿主 + **测试豁免**；**明文禁止 Meyers 单例**并说明差别在寿命/所有权；补多会话形态 |
> | 歧义 | 🔴 **第二种治理倒置**：`set_tool_backend` 可选 ⇒ 不注入 backend 的宿主，chat 主路径**根本没有 coordinator**，hook 静默不触发，而只查「registry 未注入」的自检**发现不了** | 🟠 | ✅ 自检补第二触发条件（① registry 未注入；② 已注入但 chat 路径无 backend），并要求两个条件都被测 |
> | 边界 | **hook 寿命 × dlclose**：`IToolHookRegistry` 只有 register 无 unregister，hook 是 `.so` 内函数指针；demo 关闭序列 `dispose() → dlclose` ⇒ dlclose 后 registry 全是悬垂指针 | 🟠 | ✅ 补第 6 件（卸载契约），并在 `coding-agent-interfaces` 登记与「卸载插件」RPC 命令的交叉 |
> | P0-1 | **「插件能阻断一次危险工具调用」的判据载体缺失**：objective §六.1 六条里没有、§6.2 P2 门禁只要求 print/json 等价 —— 而 roadmap 标了「（objective §六.1）」= **引用落空**。⇒ 3.2a 的 P0 地位此前靠一条无家可归的判据撑着 | 🔴 | ✅ **已核实为真**。改法：#36 的硬依赖作为**唯一站得住的硬理由**；该判据改为 **roadmap 自持** + 定义「危险 = budget 超限代理」+ 验收形式；「升级为正式门禁需改 objective §6.2」列为 **architect 待办**（planner 不代改） |
> | 隐藏意图 | 「3.2b/3.2c 依赖 3.2a」是**假依赖**：事件目录/组合语义/资源发现都不消费 hook ⇒ 真实原因只是同文件冲突 | 🟠 | ✅ 分段表与 Impact 均改为「**无硬依赖，排期约束**」；同时把「不接 hook ⇒ 出口物理不可达」的强断言收窄 |
> | 边界 | 「危险」与「超预算」不是同一语义类：budget-deny 过了 ≠ 越界写/危险命令也过 | 🟡 | ✅ 写明本批用 budget 作**可复现代理**，并指出 PathPolicy/ShellGuard 属 4.3，两者不混 |
> | P0-5 | **V5 × hook 的两不管地带**：3.2a 后 hook 首次真执行，V5 后 hook 首次**在 worker 线程并发执行插件代码**，而 ADR-0091 §二.7.2 的并发封口清单**只字未提 hook**、ADR-0069 §4 只说「同步钩子 only」 | 🟠 | ⚠️ **部分处置**：AC 已加「含 hook 的并行批次须一并 TSan」+ 并发自查项，并**如实标注「ADR 补齐前只能当实施自查项，不是已定契约」**；**ADR 层修订列为 architect 待办**（移交清单） |
> | P2-11 | 措辞：「canonical ABI 声明落 contract 头（建议 `itool_hook_registry.h`）」—— 该头**已存在**，缺的只是其中的声明 ⇒ 措辞会诱导新建头 | 🟡 | ✅ 改为「补进**既有**头，**不要新建头**」 |
> | 缺失 AC | 3.2c 的 AC 只测 frontmatter 四键中的两个（`disable-model-invocation` 无断言） | 🟡 | ✅ 补该 AC |
## Why

已有设施不少，但不成面：
- `ToolCoordinator` 有 pre/post hook（ADR-0069），**但这条通路今天在生产里从不执行** —— 2026-12-02 取证：`plugin_loader.cpp:394-417` 只 dlsym 5 个符号（**不含 `pdk_register_hooks`**），且 `ToolCoordinator::set_hook_registry`（`src/common/tools/tool_coordinator.h:99`）在 `src/` `pdk/` `examples/` **零调用方** ⇒ `hook_registry_` 恒 `nullptr`。（本行原文「chat 主路径绕过它（`chat_session.cpp:502` 直连 registry）」已过期 —— 1.7 起 chat 主路径经 `CoordinatorBackend` 走 pipeline；真正的缺口换成了「hook 未被加载/注入」。详见 `docs/adr/adr-0069-tool-coordinator-hooks.md` 修订记录 2026-12-02。）
- **agent 面同样是死通路**：`pdk/temporal_agent/src/pdk_entry.h:27` 导出 `pdk_register_agent`，但 loader 不查该符号、且其签名与 ADR-0053 §决策 3 漂移；**command 面无 ABI 符号**。
- `IInteractionBus` 有事件，但缺 session/model/compact 的**门控型**事件（可取消、可改写）。
- 无组合语义文档：多个插件订阅同一事件时，谁先、能否改、出错怎么办，都没定义。
- `.skill.md` 是命令式脚本，不兼容 Agent Skills 的 frontmatter 约定；prompt 模板无参数展开。

## 分段路线（2026-12-02，依 D3 = ADR-0069 §决策 8）

| 段 | 范围 | 条目 | 估时 | 前置 |
|----|------|------|------|------|
| **3.2a｜D3-B** | **只接通 hook 通路**（**六件套**，见下；⚠️ 原列五件，metis 指出漏了第 0 件 ⇒ 补上，否则做到第 2 件就会卡住并退化成 ADR 明文否决的「loader 自建 registry」） | **#36** | ≈2 人日 | **#36 的本体即 hook 面**（硬理由）；与 Phase 3 出口验收判据的关系见 roadmap（该判据的 objective 引用已判定落空） |
| **3.2b｜D3-A 余下** | command 面 ABI + 统一事件目录 + 五类组合语义 + 门控事件 + `transform_context` + 资源发现 + 自定义状态持久化 + prompt 模板 | #52 #53 #54 #55 #56 #58 | ≈5 人日 | **无硬依赖**（事件目录/组合语义/资源发现都不消费 hook）；排在 3.2a 之后仅是**同文件冲突规避**（`tool_coordinator.*` / `main.cpp` 装配区）⇒ 排期约束，非语义依赖 |
| **3.2c** | Agent Skills frontmatter 兼容（`name`/`description`/`allowed-tools`/`disable-model-invocation`），全文按需加载 | #57 | ≈1.5 人日 | 2.1 尾巴已落的 skills 目录约定（复用，不重造） |

**为什么 3.2a 必须打头（2026-12-02 经 metis 校正论证强度）**：
- ✅ **硬理由（唯一站得住的）**：**#36 的本体就是 hook 面**（调用前 block/改参 + 结果可改）。
  不做 3.2a，#36 不可能转 ✅。
- ⚠️ **原先的第二条承重被推翻**：我原写「因为 Phase 3 出口验收判据『插件能阻断一次危险工具调用』」
  并把它归给 objective §六.1 —— **核实后该引用落空**：objective §六.1 的 6 条里没有，
  §6.2 的 P2 门禁只要求「`--print` 与 `--mode json` 跑同一任务产出等价结果」。
  ⇒ 现按 **roadmap 自持判据**处理（定义见 roadmap §五 Phase 3 出口注）；
  若要升级为正式门禁，需改 objective §6.2 —— 那是 architect 的事，本提案不代改。
- ⚠️ **「危险」≠「越界写 / 危险命令」**：本批用 **budget 超限** 作可复现代理；
  budget-deny 通过**不代表** PathPolicy / ShellGuard 也生效（那属 4.3 的 #60/#61/#63）。两个语义类别混。

**术语与边界（metis 指出的四类歧义，此处钉死）**：
- **「同一个 registry」= `IToolHookRegistry`**，**不是** `IToolRegistry` / `SecureToolRegistry`。
  本仓有四个名字带 registry 的类型，写「同一个 registry」是真实混淆源。
- **「宿主」= 构造 `ToolCoordinator` / `CoordinatorBackend` 的那一方**（demo 是 `main.cpp`；SDK 是嵌入方）。
  **测试自建的 coordinator 豁免**（它们本就是为了隔离验证，不构成生产治理路径）。
- **禁止把 hook registry 做成进程级 Meyers 单例** —— 「宿主拥有」≠「进程唯一懒汉单例」；
  差别在**寿命与所有权**（dlclose 前谁负责清空）。本仓有 default logger 的 Meyers 先例，容易误抄。
- **多会话形态**：一进程多个 `ChatSession` 时，每个 backend 各有内部 coordinator，**都必须注入同一个宿主 registry**。
- ⚠️ **第二种治理倒置（WARN 自检的第二触发条件）**：`ChatSession::set_tool_backend` 是**可选**的
  （`chat_session.h:313`）⇒ **不注入 backend 的宿主，chat 主路径根本没有 coordinator**，
  hook 在主路径静默不触发，而「只查 registry 未注入」的自检**发现不了这一种**。
  ⇒ 自检须覆盖两个条件：① registry 未注入；② registry 已注入但 chat 路径无 backend。

**顺带（同批实施项，非决策）**：修 `src/modules/pdk/manifest_validator.cpp:227-238`
在 `entry_tool` 校验失败后**提前 return**、导致后续可选字段（`capabilities` / `interface_versions` /
schemas）全部不校验的缺陷。已在 ADR-0052 / ADR-0053 修订记录登记。

**本提案刻意不做**：不在 3.2b 擅自改 `pdk_register_agent` 的签名 —— 该 ABI 归 **ADR-0053 §决策 3**。
若 3.2b 需要改参数形态（如改用 `IAgentRegistry`），**必须走 ADR-0053 修订流程**（见 ADR-0069 §8.3）。

## What Changes

1. **（3.2b）** 统一事件目录（session / turn / message / tool / model / compact / input），标注五类语义：通知、就地变更、链式变换、门控、最后覆盖。
2. **（#36 → 3.2a 做 block/改参/改结果；`transform_context` 与 `session_before_*` → 3.2b）** 门控事件：`tool_call`（block/改参）、`tool_result`（改结果）、`transform_context`（请求前修剪）、`session_before_compact` / `session_before_fork` / `session_before_switch`。
3. **（3.2b）** 错误策略：门控类 fail-closed；通知类只记录。（hook 侧的 `HookErrorPolicy{FailClosed, FailOpen}` 已在 ADR-0069 §4 定，本条是事件面侧）
4. **（3.2b）** command 注册 + prompt 模板展开（`$1` / `$@` / `${1:-default}` / shell 风格引号）。⚠️ 2.1 尾巴已落**会话侧**的模板展开（`request_assembly`，只读 `<cwd>/.hydraforge/prompts/` 等固定目录）⇒ 本条要做的是**扩展可注册**的 command 面 + 可扩展的资源目录，不是重做展开逻辑。
5. **（3.2c）** Skills 兼容 Agent Skills frontmatter（`name` / `description` / `allowed-tools` / `disable-model-invocation`）；「启动只注入 name/description/path」**已在 2.1 尾巴落地**（`request_assembly.cpp` 的 skills 段）⇒ 本条只剩 frontmatter 规范化 + `allowed-tools` 与暴露度策略（1.4）对接 + 按需全文加载。
6. **（3.2b）** 扩展可持久化自定义状态（append entry），恢复时读回。⚠️ 依赖已定的 entry 形状层：ADR-0079 v1.3 D18 的 append-only + 表驱动投影已 ship，`custom` / `custom_message` 类型在清单内 ⇒ 本条只补「扩展写 + 恢复读」的通路。
7. **（3.2b）** 资源发现路径可扩展：`skills/` / `prompts/` / `themes/` 目录约定（全局 + 项目），与 `.so` 插件并列扫描。现状：`skills/` 与 `prompts/` 的**固定**目录约定已在 2.1 尾巴落地（`.hydraforge/skills/*/SKILL.md`、`prompts/*.md`，全局 + 项目两级）⇒ 本条是**把目录列表变成可扩展**，不是从零建。

## Acceptance Criteria

**3.2a（D3-B，hook 通路接通）— ✅ 已完成（2026-12-02，`openspec/changes/2026-12-02-extension-hook-wiring/`）**
- [x] **经 PluginLoader 真实加载**的 .so 插件，其 pre-hook 能**阻断**一次危险工具调用：
      结果为 `ok=false` + 工具**未执行** + 发出 `tool.audit.denied`。
      ⚠️ 已走 PluginLoader + 宿主注入路径（`tests/test_hook_wiring_e2e.cpp`）；私有 dlopen 接线不计入。
- [x] `tool_result` post-hook 改写后，**模型下一轮看到的**是改写值
      （`tests/test_pdk_chat_session_hook_result_rewrite.cpp` 断言下一轮 `role:"tool"` 消息内容）。
- [x] ADR-0069 §决策 7 **条件 6 三条腿**全绿（loader 腿 / 宿主腿 / E2E 腿；
      证据见 ADR-0069「Ship Evidence (2026-12-02)」）。
- [x] 两处 `ToolCoordinator` 实例注入**同一个** `IToolHookRegistry`，且**用行为证明**
      （一个 hook 令 chat 与 command/DSL 两路径各 Deny 一次）。
- [x] 宿主腿防注释骗绿：`main.cpp` 实有 3 处 `set_hook_registry(` 调用（带左括号）。
- [x] 未注入时启动期 WARN（不 fail），**两个触发条件都被测**：
      纯函数 `check_hook_wiring` 返回消息即断言载体（`tests/test_hook_wiring.cpp`）。
- [x] Deny 与 ToolNotRegistered **用 `error_code` 区分**（`PermissionDenied` vs `Unknown`）。
- [x] dlclose 之后无悬垂 hook 调用（`clear()` + 卸载顺序用例）。
- [x] `manifest_validator` 在 `entry_tool` 非法时**仍继续**校验后续可选字段（回归用例已加）。

**3.2b（D3-A 余下）**
- [x] .so 插件可订阅 5 类事件（session / turn / message / tool / model / compact / input 中的 5 类）。
      > **✅ 达成（2026-12-03，baseline #53）**：真实 `.so` 经 canonical ABI `pdk_register_extension`
      > 订阅 **session / turn / message / tool / model** 5 类 ⇒ 派发后**插件侧命中计数**各 +1
      > （守卫 `tests/test_extension_registry_e2e.cpp`；真实加载 + 真实派发，不是「注册成功」）。
      > 目录 `extension_event_catalog()` 是**单一真源**（15 个已接线主题 × 7 类别 × 通知/门控两类）。
- [x] `transform_context` 能剔除指定消息（模型不可见）。
      > **✅ 达成（2026-12-03，baseline #53）**：变换器**就地**改写即将下发的消息列表 ⇒
      > 被剔除的消息**不出现在 provider 收到的请求里**（守卫
      > `tests/test_pdk_chat_session_extension_events.cpp`：断言 provider 收到的请求，而非「变换器被调用过」）。
- [x] 插件抛异常：通知类不中断 agent；门控类拒绝执行（fail-closed）。
      > **✅ 达成（2026-12-03，baseline #53 段）**：通知类异常 ⇒ fail-open（记 warning、事件仍放行）；
      > 门控类异常 ⇒ **fail-closed**（事件被拒、reason 记录异常）⇒ 门控点不存在「插件抛异常就放行」的窗口。
      > ⚠️ **残余（#54）**：**五类组合语义**（通知 / 就地变更 / 链式变换 / 门控 / 最后覆盖）
      > + **per-subscription 失败策略** + **组合语义文档**尚未落地（本段只做「通知 / 门控」两类）。
      > **✅ 已于 2026-12-03 由 #54 段补齐**：订阅级 `ExtensionHandlerKind`（五类）+
      > `ExtensionFailurePolicy`（逐订阅 fail-open / fail-closed，缺省按主题推导 ⇒ 本段行为不变）
      > + 规则集 R1–R6 + 语义规范文档 `docs/specs/extension-events.md`（派发算法与实现逐条对应）
      > ⇒ 守卫 `test_extension_registry` 21 例 / 96 断言；change
      > `2026-12-03-extension-handler-composition-semantics` 已归档。
- [x] 模板命令 `/review src/a.cpp` 正确展开 `$1`（可扩展目录来源）。
      > **✅ 展开部分达成（2026-12-03，baseline #58）**：占位符规范落在**公共单一实现**
      > `include/agenticdsl/pdk/prompt_template.h`（**header-only**）：`$N`（多位）/ `$@` /
      > `${N}` / `${N:-default}` / `$$` + shell 风格**引号**切分；未知 `$x` 与未闭合 `${` 原样保留。
      > 历史语义不变（`$ARGUMENTS` = 原始串、仅首个替换；无占位符 ⇒ 参数追加）⇒ 由**既有**
      > core 守卫 `tests/test_pdk_chat_session_request_assembly.cpp` 独立锁定。
      > 守卫 `examples/pdk_chat_demo/tests/test_prompt_template.cpp`（10 例 / 43 断言）
      > ⇒ core 304/304 + examples 43/43；change
      > `2026-12-03-prompt-template-placeholder-spec` 已归档。
      > ⚠️ **残余**：括注里的「**可扩展目录来源**」属 **#56**（`discover_prompt_templates` 的
      > 目录可扩展）—— 展开入口本就接受外部模板表 ⇒ 换目录不改展开逻辑。
- [x] 自定义资源目录被扫描：新增 `prompts/x.md` 后模板命令可用（**不改代码**）。
      > **✅ 达成（2026-12-03，baseline #56）**：公共约定落在
      > `include/agenticdsl/pdk/resource_roots.h`（**header-only**）：`ResourceKind`（开放枚举）/
      > `ResourceRoot` / `parse_resource_roots`（`kind=path`、裸 path ⇒ 全部类别、未知 kind 忽略）/
      > `resource_roots_from_env`（环境变量 `HYDRAFORGE_RESOURCE_DIRS`，单一真源）；
      > 发现层（prompts / skills）支持追加目录，扫在默认目录**之后** ⇒ 同名时追加目录胜；
      > 宿主（demo）用 `resource_roots_from_env()` 填充 ⇒ **用户只 export 环境变量即可**。
      > 守卫 `examples/pdk_chat_demo/tests/test_resource_roots.cpp`（6 例 / 24 断言）
      > + **真实进程 e2e**（`HYDRAFORGE_RESOURCE_DIRS=prompts=… --mode rpc` ⇒ `/rev src/a.cpp alice`
      > 展开为「审查目标: src/a.cpp / 作者: alice」）⇒ core 305/305 + examples 44/44；
      > change `2026-12-03-resource-discovery-extensible-roots` 已归档。
      > ⚠️ **themes 未实现**：本仓无 theme 的内容格式与消费者 ⇒ 该类别不存在
      > （按 #35 / #41 同口径：无适用对象 ⇒ 不造死代码；**不声称已实现 themes**；机制已 kind-可扩展）。
- [x] 扩展自定义状态重启后读回（append entry 路径 + 恢复）。
      > **✅ 达成（2026-12-03，baseline #55）**：落点 = **会话 entry 层**
      > （`type: "custom"` 的 entry，`meta` = `{extension_id, payload}`）⇒ 复用 ADR-0079 v1.3 D18
      > 的 append-only entry + 表驱动投影（**不新造持久化**）；读侧沿当前分支 entry 链过滤
      > ⇒ **重启后读回**（`open` + `load_jsonl`，与 `ChatSession::hydrate_from_resume` 同路径）。
      > **不进模型上下文**（与 `usage` / `compaction` 同口径）。
      > 顺带把 `custom` / `custom_message` 在投影里认作**已知**类型（此前落进「未知 type ⇒ WARN」
      > ⇒ 每写一条扩展状态就产生一条**假告警**）。
      > 守卫 `tests/test_extension_state_store.cpp`（5 例 / 16 断言）⇒ core 309/309 + examples 44/44；
      > change `2026-12-03-extension-persistent-state` 已归档。
      > ⚠️ **边界**：扩展状态**不跨会话**（与会话同生命周期）——「跨会话的扩展全局状态」需另立设计。（backlog：跨会话的扩展全局状态设计）
- [x] 既有 12 个 .so 插件加载不回归（ABI 兼容）。
      > **✅ 达成（2026-12-03，#52 段）**：`pdk_register_tools` / `pdk_create_llm_provider`
      > 两个既有符号**保持可用**；新增的统一注册方法是**带默认实现**的虚函数
      > （未注入 ⇒ 拒绝）⇒ 无 ABI 破坏；core 309/309 + examples 44/44 全绿。
- [x] **统一注册对象**（进程内扩展模型：tool / command / provider / UI）。
      > **✅ 达成（2026-12-03，baseline #52）**：插件经**同一个对象**
      > （`IExtensionRegistry`）注册工具 / 命令 / provider ⇒ 三者都落到**宿主**的对应注册表
      > （工具：与既有 `pdk_register_tools` **同一份存储**；命令：**命令面 ABI 由此诞生**
      > —— 此前 `DECLARE_COMMAND` 只产出 spec、无注册通路；provider：按名存取）。
      > provider 创建**统一路径优先**、未注册回退 legacy 符号（同一份语义，不是两套存储）。
      > 守卫 `test_extension_registry`（25 例）+ `test_extension_registry_e2e`（3 例，
      > 真实 `.so` ⇒ 三类注册**全部落到宿主**）⇒ core 309/309 + examples 44/44；
      > change `2026-12-03-extension-unified-registration` 已归档。
      > ⚠️ **UI 面 = 显式 N/A**：本仓**无 UI 扩展消费面**
      > （`grep ui/panel/widget/status_line` 在 contract / pdk / core 零命中）
      > ⇒ 按 #56（themes）同口径**不造死代码**；机制可扩展（加一类 = 加一个方法 + 宿主转发）。
      > ⚠️ **agent 面不在本 change**：签名归 **ADR-0053 §决策 3**（ADR-0069 §8.3 明文
      > 「不另写一份签名、不取代它」）。

**3.2c（Skills 兼容）**
- [x] Agent Skills frontmatter（`name`/`description`/`allowed-tools`）被解析；
      `allowed-tools` 与 1.4 的暴露度策略对接后，未列工具对模型不可见。
      > **✅ 达成（2026-12-03）**：四键解析（公共解析点 `skill_frontmatter.h`）；
      > `allowed-tools` ⇒ **执行期**白名单（`skill_capability_from_frontmatter` 派生 capability；
      > 越权工具在子进程侧被拒 —— 执行侧检查本已存在于 `dispatch_call_tool`）。
      > **模型侧**（本轮补齐）：`HarnessConfig::skill_scope_resolver` ⇒ harness **每轮**把作用域外的
      > 已注册工具放进 `ToolExposurePolicy::excludes`（复用 1.4 ⇒ 不下发 / 不进索引 / **按名调用被拒**）；
      > 会话在「文件读命中某技能 `SKILL.md`」时把该技能的 `allowed-tools` 设为作用域（**粘性**）。
      > 守卫 `test_pdk_chat_session_skill_scope`（5 例 / 24 断言：作用域收窄 / 空作用域全隐藏 /
      > 无作用域零回归 / 作用域外按名调用被拒 / **会话 E2E**）⇒ core 310/310 + examples 44/44；
      > change `2026-12-03-skills-per-turn-exposure` 已归档 ⇒ **#57 🟡→✅**。
- [x] **`disable-model-invocation: true` 的技能不进模型可调用面**（此前漏测：四个键只测了两个）。
      > **✅ 达成（2026-12-03）**：`render_skills_section` 跳过该技能 ⇒ 模型看不见
      > （守卫 `test_skill_frontmatter` 的「隐藏技能不注入」用例）。
- [x] **（与 V5 的交界，metis 命中）** 3.2a 落地即写下「hook 在**并行**批次下的并发契约」：
      `ToolHookRegistry` 的查找是否只读安全、`budget_agent` 的 hook 读预算状态是否线程安全、
      FailOpen 往 audit meta 写 warning 是否写共享状态。
      > **✅ 达成（2026-12-03，architect）**：三项已逐条落成 **ADR-0091 §二.7.2 H1–H7**
      > （作者已裁 + oracle→critic 双审，留痕 `.rddf/reviews/adr-0091-hook-concurrency-amendment.md`）：
      > **H2** 查找只读（生产路径注册只在插件加载期 ⇒ 并发 `apply_*` 安全；批次在飞时不得注册）、
      > **H4** `budget_agent` 的 hook 读 `BudgetStore::remaining_usd()` 由内部 mutex 保护 ✓
      > （⚠️ check-then-act 不原子 ⇒ 并行批次可能双双放行 ⇒ 超支是**已接受限制**，硬上限属
      > budget_agent / ADR-0031 §8）、**H5** `hook_warnings` 是 per-call 局部 vector ⇒ FailOpen 写
      > warning **不跨线程共享**。另补 **H3/H6** 卸载前置条件（宿主先停会话 / join 再 `dlclose`；
      > `PluginLoader::unload_plugin` 不负责 clear ⇒ clear 是**宿主责任**）与 **H1/H7**（可重入 / 顺序非契约）。

## Capabilities

- 扩展可在不重启的情况下改变 agent 行为（权限门、审计、上下文修剪）。
- 技能与模板可被复用与分发（本地目录）。

## Impact

- **改动面**：`include/agenticdsl/contract/*`（事件契约 + **canonical hook ABI 声明**）、
  `src/modules/plugin/plugin_loader.*`（**3.2a 的 dlsym 点**）、
  `src/common/tools/tool_coordinator.*` + `src/common/tools/coordinator_backend.*`（**3.2a 的透传点**）、
  `examples/pdk_chat_demo/main.cpp`（**3.2a 的宿主注入点**）、`pdk/chat_session`、`pdk/skill_interpreter`、
  `src/modules/pdk/manifest_validator.cpp`（顺带缺陷）。
- **风险**：
  ① 事件契约一旦发布即 ABI；需版本化（`event_schema_version`）。
  ② **hook 注入的治理面**：ADR-0069 §8.1 已裁定「宿主拥有 registry、loader 只加载」⇒
     实施时**不得**让 loader 自建 registry（否则插件可静默装 fail-open hook，不可审计）。
  ③ **多实例陷阱**（ADR-0069 §8.1 多实例规则）：`CoordinatorBackend` 内部自构的 coordinator
     今天外部不可达；只注入 engine 那个实例 ⇒ hook 全落在 command/DSL 路径、**chat 主路径零 hook**，
     与治理意图倒置。这是本提案最容易做错的一处。
  ④ ADR-0051 已接受「跨线程 cycle 不可检测」；若与 ADR-0091 §二.7.2 的并行工具执行叠加，
     需按该条播种 tls，否则深度预算每代清零（属 ADR-0091 V5 的实施约束，此处仅提示耦合）。
- **估时**：原 7 天 → **8.5 人日**（3.2a 2 + 3.2b 5 + 3.2c 1.5）。
  上调原因：3.2a 是**新增识别出的前置**（原提案假设 hook 已可用）；
  agent 面签名收敛被显式推给 ADR-0053 修订流程，不计入本提案。
- **依赖**：`coding-agent-turn-loop`（已 ship）。**3.2a→3.2b/3.2c 不是语义依赖**：
  只有 **#36 硬依赖 3.2a**（它本身就是 hook 面）；3.2b/3.2c 与 3.2a 是**同文件冲突**
  （`tool_coordinator.*` / `main.cpp` 装配区）导致的**排期先后**，不是「不做 3.2a 就做不了 3.2b」。
  ADR-0091 §二.7（V5 并行）与本提案的 hook 面在「工具执行」处耦合 —— 实施顺序建议 **3.2a 先于 V5**，
  避免同时改 `execute_tool_calls` 与 hook 注入点造成冲突。
