# 架构审稿报告 — `2026-12-08-phase4-mcp-project-config`（Pi 对齐 Phase 4.4）

> 审稿对象：commit `3fd1f7b8`（父 `d00bd866`）的**增量**（13 files / +1106 / -12）。
> 审稿者：critic（`review_profile: plan, build`）· 上下文由 `context-builder` 组装（7 字段）。
> 本报告由 **builder** 誊写（审查者只读）。

## 一、结论

| 项 | 值 |
|---|---|
| critic 第 1 轮判定 | **APPROVE_WITH_CONDITIONS** |
| `mergeable` | **yes** |
| `scope_exceeded` | **false** |
| BLOCKER | **0** |
| SHOULD_FIX | 4（**当批全处置**） |
| NITS | 3（**当批全处置**） |
| 复审 | **不需要**（无 BLOCKER ⇒ 按评审预算规则不触发复审） |

critic 逐条核对了：信任门控的每条路径、core 三个新函数的失败语义、全局路径零改动、
项目根唯一性、ADR-0092 的授权范围、design D9 的「不触发双仓同步」属实、
design D2「安全增量 = 0」的前提（已信任项目本就会 `dlopen` 项目级 `.so`）属实。

## 二、SHOULD_FIX（4 项）与处置

### S1（build）同名覆盖是**静默**的，用户级 server 可被项目级无声取代/停用

**critic**：整条覆盖这个决策本身有据，但本 change 在 D4/D5 反复援引
「以为生效」与「实际没生效」必须可区分 —— 覆盖恰好落在这条原则的盲区。
项目级一条 `enabled:false` 就能让用户全局配的 server 消失，且没有任何输出能区分
「用户级被项目级顶掉」与「用户级本来就没配」。

**处置（已做）**：
- `merge_mcp_configs` 增加可选出参 `std::vector<std::string>* overridden` ⇒ 报告
  **被 overlay 整条取代**的 base server 名（名字典序）；
- 宿主对每个被取代的名字打一行诊断：
  `[main] project MCP config overrides global server '<name>' (whole entry replaced)`；
- spec 补 **Requirement「被取代的 server MUST 可见」** + Scenario；
- 守卫：core 单测「merge reports which global servers the project entry replaced」
  （新增 1 case / 8 断言）；**真进程 e2e** 新增 1 case（全局 `fs` enabled + 项目级同名
  `fs` `enabled:false` ⇒ 断言诊断可见 **且** `fs` 确实没被拉起）。
- **负向对照实测变红**：把诊断打印去掉 ⇒ 该 e2e case 1 断言红（已还原）。

### S2（plan + build）项目级 `command` 归一与 `cwd` 的交互在任何工件里都没写

**critic**：归一把相对 `command` 变成**绝对**路径，于是 `cwd` 不再参与 command 解析；
而全局路径下 transport 先注册 `addchdir_np` 再 `posix_spawn` ⇒ 相对 command 的解析基准
取决于子进程 cwd。同一段 JSON 从全局搬到项目级会解析到**不同的可执行文件**，且无告警。
design D3 为「裸名不静默改写」给的理由与「相对 command 静默改锚点」不自洽。

**处置（已做）**：先做 critic 点名的**事实复核**（glibc 顺序），再改口径。
- **复核探针**（`/tmp/opencode/spawnprobe/probe.c`）：`addchdir_np("<root>/sub")` +
  `path="bin/srv"` ⇒ 子进程实际执行 `<root>/sub/bin/srv` ⇒ **相对 path 按 chdir 后的 cwd 解析**
  ⇒ **critic 的机制描述成立**。
- design D3 补一段（写明全局 vs 项目级的基准差异 + 后果 + 探针证据）；
- spec 补 Scenario「项目级相对 command 锚定项目根（与 cwd 无关）」；
- CLI 指南陷阱 #10 补一句同口径的话。
- ⚠️ **本批不加诊断**（超出 scope）：现象已文档化，未加运行时告警。

### S3（plan）AC-6（项目级损坏只降级项目级）无任何验证命令或用例

**critic**：T2.1 只有用例 A/B + AC-7 源码守卫，T1.1 的四组断言不含它，T4 是全量 ctest
⇒ 这条 AC 回归时**不会红**。实现本身满足，但按本 change 自己写的纪律
（proposal「无证据的 AC 一律不勾」），要么补用例，要么显式标"未验证"。

**处置（已做）**：补**真进程 e2e**（AC-6）：隔离 HOME 里的**全局**配置含一个真 server，
项目级配置写**非法 JSON** ⇒ 断言 ①出现「project MCP config ignored」告警
②全局 server 仍 `MCP server ready` ③server 侧原始字节含 `initialize`（真被拉起）。

### S4（build）`docs/security.md` 新小节未登记本 change 新引入的凭证面

**critic**：项目级 `.hydraforge/mcp.json` 位于**仓库内**（与 `~/.hydraforge/mcp.json` 性质不同）
⇒ `headers`（Bearer）/ `env` 里的凭证会随 clone / 提交分发；§三只覆盖 API key 环境变量
与落盘扫描，不覆盖"配置文件本身被提交"。这是 4.4 独有的新面。

**处置（已做）**：`docs/security.md` §四 项目级小节补一段事实声明
（不要把凭证写进项目级配置；改用用户级配置，或让 server 自己从环境变量读 ——
stdio server **继承宿主环境**，`env` 同名键才覆盖；项目级配置**不支持** `${VAR}` 插值）。

## 三、NITS（3 项）与处置

| # | 内容 | 处置 |
|---|---|---|
| N1 | spec「无项目根 ⇒ MUST NOT 产生告警」未限定 ⇒ 归档进主 spec 后可能被读成"不得有任何告警"（4.3 在同条件下会打印 NOTE） | **已收窄**为「MUST NOT 产生与**项目级 MCP 配置**相关的告警」，并注明宿主关于"找不到项目根"的 NOTE 不受此条约束 |
| N2 | `project_trusted` 与 `config.agent.include_project_scope` 由同一表达式赋值 ⇒ 当前恒等，留下未来漂移面（若有人日后只改后者的来源，MCP 门控会静默停在旧值） | **已加注释**钉住「两者当前**同源** ⇒ 改一处必须改另一处；语义不同 ⇒ 不共用一个变量」 |
| N3 | 新公开 API 的失败契约只写"解析失败 ⇒ ok=false + 可读原因"，未写「此时 `config` MUST NOT 被使用」（解析器逐个 push ⇒ `ok=false` 时 `config` 可能含**部分**已解析项；失败路径**不**做路径归一） | **已写进 `mcp_config.h`**：`ok == false` 时 `config` 不保证为空 ⇒ 调用方 MUST 先判 `ok` 再用 `config` |

## 四、critic 的验证建议（builder 执行情况）

| 建议 | 执行 |
|---|---|
| glibc 顺序事实复核 | **已做**（探针见 S2）⇒ critic 的机制描述成立 |
| 覆盖诊断的宿主级 e2e | **已做**（S1 的 e2e case） |
| AC-6 补测 | **已做**（S3 的 e2e case） |
| 全局零回归复核（4.1 的 MCP binary + 本批） | **已做**：`ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter` ⇒ **336/336**；examples ⇒ **50/50** |
| 负向对照复核（三条各自必须红） | **已做**（此前已做并记录；本轮另加 2 条：合并诊断去掉 ⇒ 1 红；`path` 的 `operator<<` 带引号 ⇒ JSON 非法 ⇒ 2 红，**真抓到 bug**） |

## 五、builder 对 critic 的异议

**无异议**。7 条 finding 全部成立且都指向本 change 自己的纪律（「以为生效 vs 实际没生效」必须可区分、
「无证据的 AC 一律不勾」、安全事实文档必须完整）。

## 六、边界登记（本 change 明确不做）

| 项 | 去向 |
|---|---|
| ADR-0092 组 B 的 **B1/B2**（注册元数据传递 + 无 coordinator 直调 fail-closed） | **另立项**（安全类，独立 change）—— 4.3 已显式划到范围外，本批不夹带 |
| 相对 `command` 在全局/项目级之间基准不同 ⇒ **运行时无告警**（S2） | 本批只文档化；加告警属独立决定 |
| `/mcp` 斜杠命令 | K 组 #72，未排期 |
| server 级 `trusted` 标记 | ADR-0092 §D ⏸ 暂不（信任声明的传播模型未定） |
| `mcp_config.h` 旧头注释里 `"command": "npx"` 的示例债 | 4.1 的文档债；本批只在**新**段落里写清「必须写路径」，不改旧示例 |
| 用户级 `mcp.json` **不受**项目信任门控（可指向项目内可执行文件） | 已写入 §四 的**边界**声明（本轮自查发现，非 critic 提出） |
