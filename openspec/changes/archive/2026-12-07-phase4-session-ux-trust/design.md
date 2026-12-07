# 设计 — Phase 4.3：会话 UX 与信任/权限

> 判据来源：ADR-0092（✅ Approved 2026-12-07）的组 B + 路线图 4.3（#60/#61/#64）。
> 本设计只写**怎么做**；决策依据在 ADR-0092 与本 change 的 proposal。

---

## D1 信任判定的**位置**：在发现层之前，不是之后

**决策**：信任判定是**发现层的前置输入**，不是"加载后过滤"。

```
                      ┌─ 未信任 ─→ 扫描根列表里**不含**项目目录（等价于该目录不存在）
项目根 + 判定结果 ─→ ┤
                      └─ 已信任 ─→ 扫描根列表照旧
```

**为什么不是"加载后过滤"**：过滤意味着文件**已被读过**（技能 `SKILL.md` 要读才能知道名字与
`allowed-tools`）。此时恶意内容已经进了进程内存，且 prompt 模板的读取本身就可能触发副作用
（当前实现没有，但不该依赖这个）。**结构上不给机会**比"读了再丢"可靠。

**落点**：
- `discover_skills()` / `discover_prompt_templates()`（`pdk/chat_session/src/request_assembly.cpp`）
  —— 新增一个 **project-scope 开关**（见 D2 的接口形态），关掉时**不把 `<work_dir>/.hydraforge/*`
  加入扫描根列表**。
- `PluginLoader::get_search_paths()`（`src/modules/plugin/plugin_loader.cpp`）
  —— 同理，未信任时不 `push_back("./plugins/")`（`set_include_project_scope`）。

  > ⚠️ **实施期订正（2026-12-08，critic B2）**：这条开关**只影响自动发现**。
  > demo 的插件来自 `config.json` 的 `plugins[]`（**显式路径** → `load_so()`），
  > 而 `load_so` 走 `apply_path_whitelist`，**不看**该开关。
  > ⇒ 宿主用显式路径加载项目内插件时 MUST 自己判归属：
  > `trust::is_path_within_project(path, project_root)`（谁不信任谁跳过）。
  > demo 已在插件循环里接线，并有 e2e 实证（未信任 ⇒
  > `NOTE: project plugin ./plugins/x.so NOT loaded`；`--trust trusted` ⇒ 进入加载流程）。

⚠️ **不能只改 plugin 那一处**：技能与 prompt 模板是同一个威胁面（都能注入模型指令），
只挡 `.so` 会让人误以为"已经安全了"。

## D2 接口形态：**在既有 options 结构里加一个 `bool`，不新造抽象**

**决策**：不加 `IProjectTrustProvider` 之类的接口，只加字段：

```cpp
// SkillDiscoveryOptions / PromptDiscoveryOptions（既有结构体，末尾追加）
bool include_project_scope = true;   // 默认 true = 与今天行为一致（见 D3 的默认值讨论）
```

**为什么不加接口**：本仓只有一个信任判定来源（见 D3），抽象没有第二个实现 ⇒ 是死抽象。
`resource_roots.h` 的前例也是这样处理的（`ResourceRoot` 是**数据**不是接口）。

**但**判定本身要有一个**单一函数**，避免三处各判一次：

```cpp
// 新增 src/common/trust/project_trust.h
namespace agenticdsl::trust {
enum class Decision { kTrusted, kUntrusted };

/// 项目根 = 自 `work_dir` 向上找到的**最近**含 `.git` 的目录（与 docs/security.md §二 同口径）。
/// 找不到 `.git` ⇒ 返回 `std::nullopt`（**失败即不信任** —— 由**调用方**据此判 kUntrusted；
/// 本函数不返回 Decision，因为"没有项目根"与"判定为不信任"是两件事）。
std::optional<std::filesystem::path> find_project_root(const std::filesystem::path& work_dir);

/// 决策顺序：CLI 显式 → 已存决策 → 询问（非交互 ⇒ kUntrusted）。
/// `cli_override` 为 `std::nullopt` 表示"CLI 没给"。
/// `interactive` = 能否交互（`false` ⇒ **不询问**，直接 kUntrusted）；
/// `ask` = 询问回调；返回 `nullopt` = **拿不到答复**（环境故障，**不是**用户答 N）。
using AskFn = std::function<std::optional<Decision>(const std::filesystem::path&)>;

Decision resolve_project_trust(const std::filesystem::path& project_root,
                               std::optional<Decision> cli_override,
                               bool interactive,
                               const AskFn& ask = {});

/// candidate 是否落在 project_root 之内（按 `weakly_canonical` 的**路径段**比较，
/// 不用字符串前缀 —— `/repo2` 不能算在 `/repo` 之内）。
/// 用途：宿主判断「这个插件路径是不是项目级的」⇒ 未信任时跳过。
bool is_path_within_project(const std::filesystem::path& candidate,
                            const std::filesystem::path& project_root);
}
```

> ⚠️ **实施期订正（2026-12-08，critic S2）**：`AskFn` 初稿返回 `Decision`，
> 那样无法区分「用户答了 N」与「`/dev/tty` 打不开」。**前者要落盘，后者绝不能落盘**
> （否则一次 transport 故障会变成永久的 untrusted，用户失去再确认机会）⇒ 返回 `optional`。

> ⚠️ **实现偏差（实施期就地订正，2026-12-08）**：本节初稿写的签名是
> `resolve_project_trust(project_root, cli_override)`（2 参），
> **实现实际是 4 参**（多了 `interactive` 与 `ask`）。
> 原因：`interactive` 必须是**调用方显式传入**而不是在函数内部探测 ——
> 探测（`isatty`）会让**测试无法构造"非交互"场景**，而"非交互 ⇒ 不信任、不挂起"
> 正是本 change 最需要被断言的一条（design D3 的核心不变量）。
> `ask` 同理必须是**回调**：审批/询问不能裸读进程 stdin（同 D5 的理由），
> 做成回调让测试可注入且**不挂起**。

⚠️ **`find_project_root` 用 `.git` 当锚点**：这是本仓**已有**的约定
（`docs/security.md` §二 的上下文文件发现上界、"避免读到 `$HOME` 下与项目无关的 AGENTS.md"）。
**不新造第二个"项目根"定义** —— 两套定义迟早不一致。

## D3 默认值：**未信任**（这是本 change 唯一的行为破坏点）

**决策**：没有显式信任决策时，**项目资源不加载**。

**为什么不"默认信任 + 首次询问"**：那等于门控只在用户恰好走到询问分支时才存在；
而"用户 clone 一个仓库就跑"正是最需要门控的场景。**默认信任 = 默认无门控。**

**代价必须承认**（写进 proposal 的兼容性段与发布说明）：
- 现有 demo 与测试若依赖"项目资源自动加载"，会**红**。⇒ 开工第一件事是摸影响面（T0）。
- 用户第一次在已有项目里跑会觉得"技能不见了" ⇒ 需要**可读提示**：
  「`<path>` 未被信任，项目级技能/模板/插件未加载。用 `--trust` 或交互确认」。

**`AGENTS.md` 例外**：`include_project_scope` 只管 `.hydraforge/{skills,prompts}` 与 `./plugins/`，
**上下文文件发现（`discover_context_files`）不受影响** —— 那是 `request_assembly` 里另一条路径，
与 `include_project_scope` **无耦合**。AC-3 专门钉这一条。

## D4 持久化：`~/.hydraforge/trust.json`，**用户级**

**决策**：落用户级，键 = 项目根的**规范化绝对路径**（`weakly_canonical`）。

```json
{ "version": 1,
  "projects": { "/abs/path/to/repo": { "decision": "trusted", "at": "2026-12-07T09:00:00Z" } } }
```

> ⚠️ **实现偏差（实施期就地订正，2026-12-08）**：本节初稿的 JSON 示例里**没有** `at` 字段
> ⇒ 与 proposal 的 What Changes 第 2 条「记录内容 = 决策 + **决策时间**」不符。
> **已实施补齐**：写入时同时落 `at`（ISO-8601 UTC，与仓内既有实现同格式
> `compliance_decorator.cpp` / `registry_filesystem.cpp`），并加守卫
> （`tests/test_project_trust.cpp` 的「记录里带**决策时间**」SECTION，判据用**形状**
> 而非具体时刻；负向对照实测：去掉 `at` ⇒ 1 用例 / 1 断言失败）。
> 读取侧**忽略** `at`（只认 `decision`）⇒ 旧文件（无 `at`）仍可读。

**为什么不是项目级（`<root>/.hydraforge/trust.json`）**：那是**被审对象自带通行证** ——
clone 一个仓库就得到一份"请信任本项目"的文件。这是本 change 最容易犯的设计错误。

**写路径**：只在"用户显式决策"时写（`--trust` 或交互确认）。**读路径失败**（文件损坏 / JSON 非法）
⇒ 当作"无已存决策"，走询问分支；**不**静默信任。

> ⚠️ **实现偏差（实施期就地订正，2026-12-08）**：本节初稿写"**只在**用户显式决策时写"，
> 实现的生产入口条件是 `cli_decision.has_value() || interactive` ⇒ **交互环境下每次启动
> 都会重写一次**（若决策来自已存记录，写回的是**同一个值** ⇒ 幂等、无语义变化，
> 只是 `trust.json` 的 mtime 会变）。放宽这半句是为了让"交互确认过"这个状态**总能落盘**；
> 代价是已存决策在交互环境下会被无意义地重写一次（不改变判定结果）。

⚠️ **测试必须用 hermetic HOME**（`setup_hermetic_home()` 先例）—— 否则会写进真实 `$HOME`，
污染开发机且让测试互相干扰（`AGENTS.md` 已记录过同类事故）。

## D5 审批接线：独立 transport + 无交互立即失败

**决策**：三条硬约束（对应 ADR-0092 的 B3/B4/B5）。

1. **`--yolo` 开关**：`CliOptions` 加 `bool yolo = false`；解析 `--yolo`。
   **默认关** ⇒ 危险工具走审批。三档矩阵见 ADR-0092 §D1（plan 是**拒绝**不是询问）。

   > ⚠️ **实施期订正（2026-12-08，critic B1）**：初稿只写了"`--yolo` 显式放行"，
   > 实现第一版据此做成 **`--yolo ⇒ return true`**（无条件放行）—— 那会同时绕过
   > **ADR-0004 §7 的危险度底线**（`force_approval_always`，如 `shell/exec` / `fs/write`）
   > 与 **ADR-0092 §D1/§后果 1 的外部来源底线**（MCP 在 yolo 档**仍要逐次批**）。
   > ⇒ 修正后的语义：**`--yolo` 只放行 `force_approval_always == false` 的工具**；
   > 有底线的（含全部 MCP）仍走 `ask`，拿不到答复即拒。
   > 判据 = `needs_floor_approval(meta)`（只看 `approval.force_approval_always`，
   > **不**看 `exposure` —— ADR-0092 §D2）。
   > 守卫：`tests/test_approval_transport.cpp` 的 `AC-6: yolo skips only tools WITHOUT a
   > safety floor`（4 个 SECTION，负向对照实测 2 用例 / 3 断言变红）。
   > ⚠️ 放开外部工具的真·逃生口在 ADR-0092 §D5 里叫 **`--approve-mcp`**，不是 `--yolo`。
2. **独立 transport**：审批不碰 `STDIN_FILENO`。demo 的形态：
   - 交互模式（stdin 是 TTY 且 `enable_input_thread` 开）⇒ 用**独立 fd**（`/dev/tty` 打开）
     或在同一 stdin 上做**多路复用**（审批请求走 bus + 输入线程识别前缀）—— 二选一，
     **选 `/dev/tty` 打开**（改动面最小，且不与 `StdinInputSource` 的 `poll` 争）；
   - 打开失败（无 TTY）⇒ **立即拒绝**（不是等超时，见下条）。

   > ⚠️ **实现偏差（实施期就地订正，2026-12-08）**：本节初稿写"立即 `kUntrusted` 式拒绝"——
   > `kUntrusted` 是**信任**枚举（`trust::Decision`），与审批无关；实施时改写为"立即拒绝"。
   > 另：实现把 transport 抽成了**可注入的翻译层**
   > （`src/common/policy/approval_transport.h` 的 `make_approval_callback(yolo, ask)`），
   > demo 的 `/dev/tty` 只是它的一个 `ask` 实现 ⇒ "不裸读 stdin / 拿不到答复立即失败"
   > 由**类型**保证（回调不读任何 fd、不 sleep），不靠单个 demo 实现自觉。
3. **无交互通道 ⇒ 立即失败**：审批回调检测"这个 transport 能否拿到答复"（不是猜 TTY），
   拿不到就**立刻**返回 `false`，**不进 300s 等待**。判据用 wall-clock 上界（AC-8）。

   > ⚠️ **实施期订正（2026-12-08，critic S3）**：初稿把"有界等待"完全推给 `ask` 的自觉，
   > 而 demo 的 `/dev/tty` 读是**无界**的（有 TTY 但人不答时比 300s 更久）。
   > ⇒ `ApprovalAskFn` 增加 `int timeout_ms` 参数，翻译层**下传**它当**等待上界**
   > （demo 用 `poll(2)` 封顶，超时按 `nullopt` ⇒ 拒绝）。
   > 这样"最长等待"只有一个来源，实现不会自己发明一个更长的等待。

⚠️ **不做的**：不改 `ToolCoordinator` 的审批锁结构（`coordinator_backend.cpp:94-112` 的
head-of-line blocking 是 ADR-0092 §D4 登记的已知面，本 change 不修）。

## D6 ADR-0092 的取代义务落地清单（AC-10）

| # | 义务 | 本 change 的落点 |
|---|---|---|
| 1 | 归档 `phase4-mcp-client/design.md:168`「属实现选择」被 ADR-0092 取代 | 下方「取代指针」#1 |
| 2 | 归档 `design.md:125`（D5 四档）降级 | 下方「取代指针」#2 |
| 3 | 归档 `tasks.md:57`（8b「凭证 = exposure==kModelOnly」）被否定 | 下方「取代指针」#3 |
| 4 | 归档 `tasks.md:58`（8c 冲突待裁）已被 ADR-0092 裁定 | 下方「取代指针」#4 |
| 5 | 归档 `spec.md:91-95`（"同权受治理（含审批）"无路径限定）降级 | **spec delta 写成 `## ADDED`**（见下） |
| 6 | 归档 `spec.md:125-130`（"审批被拒 MUST NOT 执行"无路径限定）降级 | 同上 |
| 7 | 「ADR-0092 不复用 `Deny` 编码」登记 | `docs/active-status.md` |

### 取代指针（#1–#4）

> **归档正文不动**：取代关系**只在本 design / spec delta 与 `docs/active-status.md` 的状态索引里成立**
> （ADR-0092 §D3 末段：「若需归档侧可追溯，另起一个只改注释的 commit」）。

1. **归档 `design.md:168`**：「外部工具的审批默认档位是否需要写成 **ADR 级决策**
   （本设计取『一律走审批门』，**属实现选择**）」
   ⇒ 该归类**自 ADR-0092 签批（2026-12-07）起失效**：审批判据（来源 = `meta.domain` 前缀 `mcp:`、
   `exposure` 不承担审批语义、拿不到注册元数据必须 fail-closed）已是 **ADR 级决策**，
   不再是实现选择。
2. **归档 `design.md:125`**：「`exposure` … **复用 1.4 的四档**（direct / model_only / deferred / hidden）」
   ⇒ **降级**为「过渡期允许集合 = `model_only` / `hidden`」，其余取值**可读拒绝**；
   解除条件见 ADR-0092 §D2（策略不再读 `exposure` **且** 回调对需审批工具缺省拒绝 —— 两条都满足）。
   ⚠️ `hidden` **留在**允许集合（它是**可见性**轴上的取值，不提供任何审批属性 —— ADR-0092 §D2 裁决 2）。
3. **归档 `tasks.md:57`（8b）**：「**审批门真的生效**的凭证 = `ToolMetadata::exposure == kModelOnly`」
   ⇒ **被否定**：`exposure` MUST NOT 承担审批语义（ADR-0092 §D2）。
   8b 说的"凭证"改指**路径 1 的实现细节**（`CoordinatorBackend` 的 `kModelOnly` 分支），
   **不是**通用契约（裸 `ToolCoordinator` 无 exposure 分支 —— 见 `test_mcp_tool_registry`
   的 `MCP governance boundary` 用例）。
4. **归档 `tasks.md:58`（8c）**：标 **[冲突待裁]**、要求停下交回作者
   ⇒ **已由 ADR-0092 裁定**（§D2 的过渡约束 + 裁决 2 保留 `hidden`），该冲突**不再挂起**。

### #5/#6 的降级形态（写死，不留白）

`openspec/specs/` 下**没有** `phase4-mcp-client` 基线
（`git ls-files openspec/specs | grep -ci mcp` = 0）⇒ 对 #5/#6 的降级 MUST 写
**`## ADDED Requirements`**；**MUST NOT** 用 `## MODIFIED`（基线不存在 ⇒ 归档失败，
该失败模式已在 `.rddf/reviews/2026-12-07-pi-alignment-pending-dispositions.md` 记录过）。

落地 = `specs/session-trust-gate/spec.md` 的
`Requirement: 「同权受治理（含审批）」与「审批被拒 MUST NOT 执行」MUST 限定在路径 1 与路径 2`
—— 它把归档的无路径限定断言**收窄**到真实成立的路径上，并把路径 3 / 无 coordinator 直调
**显式记录为已知缺口**（ADR-0073:167 已登记），而不是静默略过。

### #7 的登记落点

`docs/active-status.md` 登记 6 项取代关系 + 1 项「ADR-0092 不复用 `Deny` 编码」
（可核对：`grep -c "ADR-0092" docs/active-status.md` ≥ 1）。

## D7 影响面摸底（**T0，开工第一件事**）

**决策**：在动任何代码之前，先跑这三条并记录结果，否则会大面积红且分不清是"新门控导致"
还是"本来就有"：

```bash
grep -rn "\.hydraforge/\(skills\|prompts\)" tests/ examples/ --include=*.cpp | head -30
grep -rn "\./plugins/" tests/ examples/ --include=*.cpp | head
ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter   # 基线
```

**基线值以 `T0` 实测为准**，不引用其它文档里的历史数字（本仓已有多次"表侧偏差"记录）。

## D8 回滚路径

| 决策 | 触发条件 | 撤销顺序 | 不可回滚项 |
|---|---|---|---|
| D3（默认不信任） | 用户群体性反馈"技能/插件消失"且 `--trust` 不便 | ① 默认改回信任；② 保留一条 WARN；③ 门控仍可经 CLI 开启 | 已写入 `docs/security.md` 的边界声明**不**回滚（它陈述事实） |
| D4（用户级落盘） | 若发现需要跨机共享信任 | 加**只读**的项目级"信任提示"文件（必须用户确认后才写用户级） | 「不把被审对象的文件当通行证」不回滚 |

---

## 实现顺序（与 tasks.md 对应）

1. **T0 影响面摸底**（D7）—— 不写代码，只记录
2. **T1 信任判定核心**（D2 的 `project_trust.{h,cpp}`）+ 单测（决策顺序 / 持久化 / hermetic HOME）
3. **T2 发现层接线**（D1：skills / prompts / plugins 三处）+ AC-1/AC-2/AC-3
4. **T3 CLI 与交互**（`--trust <trusted|untrusted>` / `--yolo`；询问分支；可读提示）
   > ⚠️ **实现偏差（实施期就地订正，2026-12-08）**：本节初稿写的是 `--trust` / `--no-trust`
   > **两个开关**，实现只落地了 **`--trust <trusted|untrusted>` 一个三态开关**
   > （与 proposal 的 What Changes 第 2 条一致：「顺序：CLI 显式参数 → …」，
   > 提案从未承诺 `--no-trust`）⇒ 本行按实现订正。
5. **T4 审批 transport**（D5）+ AC-6/AC-7/AC-8
6. **T5 文档与收口**（`docs/security.md` / spec delta `## ADDED` / AC-9 回归 / AC-10 清单）
