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
- `PluginLoader::default_plugin_paths()`（`src/modules/plugin/plugin_loader.cpp:218-240`）
  —— 同理，未信任时不 `push_back("./plugins/")`。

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
/// 找不到 `.git` ⇒ 返回 kUntrusted（**失败即不信任**）。
std::optional<std::filesystem::path> find_project_root(const std::filesystem::path& work_dir);

/// 决策顺序：CLI 显式 → 已存决策 → 询问（非交互 ⇒ kUntrusted）。
/// `cli_override` 为 `std::nullopt` 表示"CLI 没给"。
Decision resolve_project_trust(const std::filesystem::path& project_root,
                              std::optional<Decision> cli_override);
}
```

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

**为什么不是项目级（`<root>/.hydraforge/trust.json`）**：那是**被审对象自带通行证** ——
clone 一个仓库就得到一份"请信任本项目"的文件。这是本 change 最容易犯的设计错误。

**写路径**：只在"用户显式决策"时写（`--trust` 或交互确认）。**读路径失败**（文件损坏 / JSON 非法）
⇒ 当作"无已存决策"，走询问分支；**不**静默信任。

⚠️ **测试必须用 hermetic HOME**（`setup_hermetic_home()` 先例）—— 否则会写进真实 `$HOME`，
污染开发机且让测试互相干扰（`AGENTS.md` 已记录过同类事故）。

## D5 审批接线：独立 transport + 无交互立即失败

**决策**：三条硬约束（对应 ADR-0092 的 B3/B4/B5）。

1. **`--yolo` 开关**：`CliOptions` 加 `bool yolo = false`；解析 `--yolo`。
   **默认关** ⇒ 危险工具走审批。三档矩阵见 ADR-0092 §D1（plan 是**拒绝**不是询问）。
2. **独立 transport**：审批不碰 `STDIN_FILENO`。demo 的形态：
   - 交互模式（stdin 是 TTY 且 `enable_input_thread` 开）⇒ 用**独立 fd**（`/dev/tty` 打开）
     或在同一 stdin 上做**多路复用**（审批请求走 bus + 输入线程识别前缀）—— 二选一，
     **选 `/dev/tty` 打开**（改动面最小，且不与 `StdinInputSource` 的 `poll` 争）；
   - 打开失败（无 TTY）⇒ 立即 `kUntrusted` 式拒绝（见下条）。
3. **无交互通道 ⇒ 立即失败**：审批回调检测"这个 transport 能否拿到答复"（不是猜 TTY），
   拿不到就**立刻**返回 `false`，**不进 300s 等待**。判据用 wall-clock 上界（AC-8）。

⚠️ **不做的**：不改 `ToolCoordinator` 的审批锁结构（`coordinator_backend.cpp:94-112` 的
head-of-line blocking 是 ADR-0092 §D4 登记的已知面，本 change 不修）。

## D6 ADR-0092 的取代义务落地清单（AC-10）

| # | 义务 | 本 change 的落点 |
|---|---|---|
| 1 | 归档 `phase4-mcp-client/design.md:168`「属实现选择」被 ADR-0092 取代 | 在**本** design 里记一句指针（归档正文不改） |
| 2 | 归档 `design.md:125`（D5 四档）降级 | 同上（指针） |
| 3 | 归档 `tasks.md:57`（8b「凭证 = exposure==kModelOnly」）被否定 | 同上 |
| 4 | 归档 `tasks.md:58`（8c 冲突待裁）已被 ADR-0092 裁定 | 同上 |
| 5 | 归档 `spec.md:91-95`（"同权受治理（含审批）"无路径限定）降级 | **spec delta 写成 `## ADDED`**（见下） |
| 6 | 归档 `spec.md:125-130`（"审批被拒 MUST NOT 执行"无路径限定）降级 | 同上 |
| 7 | 「ADR-0092 不复用 `Deny` 编码」登记 | `docs/active-status.md` |

⚠️ **spec delta 形态写死**：`openspec/specs/` 下**没有** `phase4-mcp-client` 基线
（`git ls-files openspec/specs | grep -ci mcp` = 0）⇒ 对 #5/#6 的降级 MUST 写
**`## ADDED Requirements`**；**MUST NOT** 用 `## MODIFIED`（基线不存在 ⇒ 归档失败）。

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
4. **T3 CLI 与交互**（`--trust` / `--no-trust` / `--yolo`；询问分支；可读提示）
5. **T4 审批 transport**（D5）+ AC-6/AC-7/AC-8
6. **T5 文档与收口**（`docs/security.md` / spec delta `## ADDED` / AC-9 回归 / AC-10 清单）
