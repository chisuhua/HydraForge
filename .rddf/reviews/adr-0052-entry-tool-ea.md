# ADR-0052 / ADR-0053 `entry_tool` E-A 修订审稿记录

**对象**: `docs/adr/adr-0052-agent-plugin-manifest.md`（必填字段表 `entry_tool` 行 + 修订记录）、
`docs/adr/adr-0053-agent-descriptor-interface.md`（`AgentDescriptor::entry_tool` 注释 / 必填判据理由列 / 不变量表 + 修订记录）
**日期**: 2026-12-02
**档位**: arch
**性质**: **语义澄清** —— 字段形状、必填性、`entry_tool ∈ provided_tools` 校验规则**一字未改**，只改读法
**审稿通道**: 与 D3 同批（oracle 两轮 + critic 一轮），另见 `adr-0069-d3.md`

---

## 一、触发源

`docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md` §二.11：harness 成为 agent 入口后，
「agent = 一个 entry_tool」的描述符语义需修订。ADR-0090 §五 V8 因此挂了一项「未启动」。

冲突是具体的：`pdk/loop_agent/pdk_manifest.json` 声明 `"entry_tool": "loop/run"`，
而 ADR-0090 已裁定 run 循环归 C++ harness ⇒ 按旧读法该 manifest 在描述一个**已不成立的入口**。

---

## 二、取证

| 项 | 证据 |
|---|---|
| 字段定义 | `include/agenticdsl/pdk/manifest.h:38`：`std::string entry_tool;  // MUST ∈ provided_tools` |
| 校验行为 | `src/modules/pdk/manifest_validator.cpp:227-238`：不在 `provided_tools` ⇒ `not_in_provided_tools` 并**提前 return** |
| 决策源 | ADR-0052 §决策 1 示例 `:61` + §决策 2 必填字段表 `:87`；ADR-0053 `:82` / `:101` / `:131`。**不是 ADR-0082**（后者 2026-08-21 ✅ Approved 且正文 0 次提及 `entry_tool`，2026-11-30 T2 已订正） |
| 实际使用 | 7 份 `pdk/*/pdk_manifest.json` **全部**声明 `entry_tool` |

---

## 三、三个选项与裁定

| 选项 | 做法 | 结论 | 理由 |
|---|---|---|---|
| **E-A** | `entry_tool` 重定义为**描述性**「主入口能力」（跨 Agent 调用的默认目标 + 展示 / 检索 / 文档），**不是**「宿主必须从它启动」的规定 | ✅ **采纳** | 成本 = 纯文档（措辞修订）；**7 份 manifest 零改动**；同时消除与 ADR-0090 的矛盾 |
| E-B | 新增 `entry: {kind: "harness"\|"tool", name}` 可执行入口概念 | ❌ 否 | 今天**无任何消费者**需要可执行入口（coding agent 的入口写死在 C++ 层）。为不存在的消费者扩 ABI + 改 7 份 manifest = 过度设计。补强：agent 面（D3-A）接通后需要的是 `IAgentRegistry` 抽象，**不是** manifest 新字段 |
| E-C | 废弃 `entry_tool`（改可选 + deprecated） | ❌ 否 | 丢掉有用信息（跨 Agent 调用的默认目标）；且要改本 ADR 必填字段表，牵动面比 E-A 大 |

---

## 四、oracle 的两点追问与结论（2026-12-02）

**Q4：E-A 会不会误伤「跨 Agent 调用」这条真实用法？**
✅ **不会**。两处修订的否定措辞都**精确限定在「宿主」**：adr-0052 写「不表示**宿主**必须从它启动」，
adr-0053 写「不是『**宿主**必须从它驱动该 agent』的规定」，且 adr-0053 保留了
「其他 Agent **可以**通过 `call_tool(entry_tool, args)` 调用此 Agent」、adr-0052 的目的列保留
「跨 Agent 调用的默认目标」⇒ 跨 Agent 调用约定完整存活。

**残余风险与已采纳的硬化**：oracle 指出「最具代表性」是主观词，未来作者可能选一个
「亮眼但不驱动主循环」的工具 ⇒ 已按建议把措辞改为「**主入口能力**（跨 Agent 调用的默认目标 +
展示 / 检索 / 文档用途）」，把「可驱动」钉在「代表性」**之前**；
validator 的 `MUST ∈ provided_tools` 保证它至少可调用。

**Q5：`entry_tool` 必填但运行时几乎无消费者，是否等同 ADR-0091 §二.6 反对的「静默空值」？**
✅ **不是同类**。§二.6 反对的是「虚函数默认返回空 ⇒ 运行期功能静默退化」；
`entry_tool` 是**加载期元数据**：有 validator 消费（交叉校验强制执行）、有
`MUST ∈ provided_tools` 锚定（填不了垃圾值）、有已声明的消费者方向（展示 / 检索 / ADR-0054）。
属「已校验、暂无运行时消费者」的**发现期字段**，与 `capabilities` / `publisher` / `trust_level` 同类
—— 是 manifest 的固有性质，不是缺陷。风险有界，不阻塞。

---

## 五、跨 ADR 状态同步（oracle 第 1 轮 R3，已修）

**问题**：adr-0052/0053 写「ADR-0090 §五 V8 的『1 处未启动』自本修订起转为『已收敛』」，
但 **ADR-0090 自身文本没改** ⇒ 同一事实两个答案（读 ADR-0090 的 agent 看到「未启动」，
读 ADR-0052 的看到「已收敛」）。

**处置（采 oracle 的选项一：同步 ADR-0090）**：
- `adr-0090:57`（§实现现状 V8 行）：「1 处未启动」→「1 处已收敛（E-A）」+ T3 登记；
- `adr-0090:179`（§二.11 末尾）：「本项修订**未启动**」→「2026-12-02 收敛（作者裁定 E-A）」+ 缺陷另立说明；
- `adr-0090:318`（§七.2 表）：「登记（**未启动**）」→「**已收敛（2026-12-02，E-A）**」；
- 状态行 `:4` / `:16` 同步，并**诚实保留不代勾**：
  > V8 要求的是「逐条核对 §七 两栏」的**整体复核**，该复核未执行 ⇒ 不代勾。

复核：`grep -rn "entry_tool.*未启动\|未启动.*entry_tool" docs/adr/` = **0 命中**（2026-12-02）。
critic 第 1 轮亦独立确认「`entry_tool` 五处全部同步『已收敛 E-A』，`grep 未启动 adr-0090` 零命中」✅。

---

## 六、顺带登记的实施缺陷（不是决策）

`manifest_validator.cpp:227-238`：`entry_tool` 校验失败后 `return` ⇒
**后续可选字段（`capabilities` / `interface_versions` / schemas）全部不校验**。
一个交叉字段的错误静默吞掉本应继续的校验，与 §决策 3「推荐字段」的意图不符。
**修法**：记 error 后**继续**走完剩余校验。
⇒ 已在 ADR-0052 修订记录与 ADR-0053 不变量表就地登记；**实施另立项**，不改任何决策。

---

## 七、critic（arch 档，2026-12-02，第 1 轮）

对这两份 ADR **无 BLOCKER、无 SHOULD_FIX**。critic 在「跨 ADR 一致性」核查中确认：
`entry_tool` 相关表述在 **adr-0052 / adr-0053 / adr-0090 共 5 处已全部同步为「已收敛 E-A」**，
不存在「一个事实两个答案」；且本次修订**未触碰** ADR-0053 §决策 3 的 `pdk_register_agent` 签名
（该冲突出在 adr-0069 §8.3，见 `adr-0069-d3.md` 四 · B1，与本文件无关）。
