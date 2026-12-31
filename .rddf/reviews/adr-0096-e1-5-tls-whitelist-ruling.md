# ADR-0096 E1.5「TLS 命中行白名单」脆弱化裁决记录（architect · 2026-12-31）

> **裁决者**: architect（HydraForge Solo Dev 单人开发模式下由 agent 代拟）
> **触发**: `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 的 E1.5 V1-e 用例
> `E1.5: no TLS authority on scope path — hit lines are whitelisted (V1-e)` 以**源码行号**做
> `tls_parent_provider` 命中行白名单（当前 `whitelist{510, 517, 945, 947, 949, 1439, 1447, 1486, 1496}`，
> 并保留 `#if 0` 的旧行号表）。`adr-0023-v1-1-subengine-wire-envelope` 切片因 `pdk/loop_agent/src/pdk_entry.cpp`
> 净行数变化（−1 行）撞白名单（`.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-verify.md` §7.1），
> 当时以「行数中性重排」规避 —— 脆弱性仍在 ⇒ 需 architect 裁决处置方向（handoff task 4）。
> **输入**: ① 上述验收报告 §7.1；② 用例现状；③ `.rddf/improvements/loop-runtime-execution-scope-e1-5.md` V1-e 行
> （「判据 = `tls_parent_provider` **命中行集合 ⊆ 白名单行集合**（列白名单 file:line）」）；
> ④ ADR-0096 V1 与 E1.5 回归记录；⑤ 本轮 `pdk/loop_agent/src/pdk_entry.cpp` 实测 9 处命中
> （file-scope 声明 / `resolve_loop_provider` / `loop/set_parent_provider` handler / `loop/run_plan` handler / `loop/run_verify` handler）。

---

## 一、裁决结论

**采纳「符号锚点」白名单**：把 V1-e 的白名单键从**绝对行号**改为**命中行所属的符号标识**，
判据形态仍是「命中行集合 ⊆ 白名单」（判据语义不变，仅白名单的键换为抗行号漂移的符号锚）。
**否决**继续用绝对行号、改计数判据、或在生产源码打测试标记。

- **白名单符号集（as-of 本裁决，5 个）**：`tls_parent_provider`（file-scope 声明）、`resolve_loop_provider`
  （legacy 兜底读取）、`loop/set_parent_provider`（setter handler）、`loop/run_plan`、`loop/run_verify`
  （legacy 直调兜底路径）。每个符号仍须有命中数上界（当前 9 处：1/1/3/2/2；只允许 ≤ 上界，不因行移位而变化）。
- **判定方式**：扫描 `pdk/loop_agent/src/pdk_entry.cpp` 中非注释的 `tls_parent_provider` 命中行，
  解析其**所属符号**（实现手法由 change design 定，允许行号相对偏移不参与判定）⇒ 命中符号 ∉ 白名单符号集、或任一符号命中数 > 上界 ⇒ FAIL。
  归属规则（写死，防三个落地陷阱）：① **文件作用域声明行**（`tls_parent_provider` 变量定义，当前 `:510`；紧跟 `extract_agenticdsl_block` 之后、不在任何函数体内）
  归符号 `tls_parent_provider`，**不得**归到前一个函数；② 函数体内的命中归所在**函数名**；③ 匿名 lambda 体内的命中归其所属
  `registry.register_tool_function("<name>")` 的**注册名**（支持跨行调用 —— 注册名在调用下一行；扫描前须剔除注释、普通字符串字面量、raw-string
  与字符字面量，避免 `{}`/`()` 计数漂移）。
  上界按**非重叠出现次数（occurrence）**计（同一行出现两次 `tls_parent_provider` 计 2，防「两行并一行」绕过上界）。
  保留「`hits` 非空」断言（防扫描失效假绿）。
- **ADR-0096 V1 是否要改**：**不需要** ADR 改动。V1 的判据句只要求「harness/chat 路径无 TLS 权威（legacy TLS 仅作显式
  fallback）」；括注里「TLS 命中行白名单」描述的是「命中行 ⊆ 白名单」这一判据形态，未规定白名单的**键**是行号（E1.5 已归档 improvement / `design.md §D4` 曾把键编码为 `file:line`，属已归档切片的历史实现编码，非现行 ADR 判据）⇒ 符号锚点
  仍是同一判据（白名单由符号派生）。E1.5 已归档的 improvement / verify 记录**不改写**（append-only 历史审计链）；
  方法学修订记入未来 change 的 design，并在本记录留指针。**无需 v1.2 amendment / 作者批准 / 24h cooling-off**。
- **范围与归属**：**纯测试改动**（`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`，允许加小型本地 helper；
  顺手清掉 `#if 0` 旧行号表）；**不改生产代码**（`pdk_entry.cpp` 零 diff），不改 `loop` 行为，不加事件/API/枚举。
  立项路径 = planner 起草 improvement（建议名 `e1-5-tls-whitelist-symbol-anchor`，Gate 5 独立 improvement + change）→
  builder 实施；**先得用户确认扩大治理范围前不得代立**（planner/architect 边界）。
- **注意**：该用例在 examples 树（`AGENTICDSL_BUILD_EXAMPLES=OFF` 的默认 CI 不编译）⇒ 其回归只在
  主仓口径（`EXAMPLES=ON`）门禁 / examples 目标构建中可见；本裁决不改变该构建矩阵。

## 二、选项对比

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. 符号锚点白名单（命中行 → 所属符号 ∈ 白名单符号集 + 每符号命中数上界）** | ✅ **采纳** | 抗行号整体漂移（本轮回退主因）；仍能抓「新增 TLS 读取点」（新符号 ∉ 白名单）（可做消融：在非白名单函数插一行引用 ⇒ 红）；纯测试改动，零生产风险 |
| B. 维持绝对行号白名单（现状） | ❌ 否决 | 任何 `pdk_entry.cpp` 行数变化（哪怕注释/空行）都会假红（已实测一次回归：`hit line 513`）；维护者被迫做「行数中性重排」的脆弱规避 |
| C. 生产源码打标记注释（如 `// E1.5-TLS-ALLOW`）再由测试 grep | ❌ 否决 | 改生产源码只为测试服务；标记与代码可能漂移（忘了标/误标）；且改变生产可读性 |
| D. 改计数判据（`grep -c tls_parent_provider <= N`） | ❌ 否决 | 位置无关 ⇒ 在 `loop/process_task` 等不应读 TLS 处新增同数替换（删一处加一处）也能过，失去「harness/chat 路径无 TLS 权威」的判别力（improvement 已列 AI slop 风险） |
| E. 删掉该用例 | ❌ 否决 | 丢失 V1-e 的机制守卫（被 ADR-0096 V1 引用的 5 子项之一） |

## 三、执行要求（交 planner / builder）

1. planner：按本裁决起草 improvement（AC 含：符号解析对行位移不敏感（`pdk_entry.cpp` 增/删注释或空行后用例仍 PASS）；文件级声明行归属正确（当前 `:510` 归 `tls_parent_provider`，**不得**归前一函数）；跨行 `register_tool_function` 与匿名 lambda 归属正确；剥离注释/普通字符串/raw-string 后解析；上界按非重叠 occurrence 计（同一行两次引用计 2）；负向消融（在非白名单函数插入 `tls_parent_provider` 引用 ⇒ 用例 FAIL 且报出符号/行号）；命中符号集与上界显式写死在用例并注释来源；清掉 `#if 0` 旧表；`hits` 非空断言保留；不改 `pdk_entry.cpp`；`EXAMPLES=ON` 门禁 `ctest -R test_meta_loop_bridge` 通过；**ADR-0096 V1 括注指针微回填为必备 AC**：change 验收后由 architect 在 ADR-0096 `:10` AC 映射与 `:101` V1 括注把 AC-E15-1(d)「TLS 命中行白名单」的现行实现编码指向符号锚点（不重写已归档 E1.5 记录））。
2. builder：实施（纯 examples 树测试 + 如需 `EXAMPLES=ON` 构建验证）；不得顺带改 `pdk/loop_agent/src/pdk_entry.cpp` 或放宽其它断言。
3. architect：无需回填 ADR-0096 评语；未来 change 验收后如需在 V1 括注加指针，可另做微回填。

## 四、效力边界

本记录只裁定**方法学**（白名单键类型）与范围；不改 ADR-0096 判据句 / D1–D5 / V1–V6 勾选、不改 ADR-0094 D5、不改
已归档 E1.5 记录、不改 `pdk_entry.cpp`、不新增 ADR。

**分工边界**：符号白名单只锁「位置 / 符号归属」，锁不住**同符号内的分支条件放宽**（如把 `resolve_loop_provider` 的
`if (binding.scope_hit && binding.resolver)` 改成 `if (binding.resolver)` —— 命中仍在 `resolve_loop_provider` 且计数不变）；
该运行时语义由 AC-E15-1(a)–(c) 的运行时 provider 归属矩阵守护，不属 V1-e 静态守卫的覆盖面。

---

## 五、审稿状态

- **oracle（2026-12-31）**：首轮整体判定 `REJECT` **只针对同批 ADR-0094 `:91`/`:109` 新注**；对本裁决评为「成立，不需 amendment 站得住」，并给出 3 处落地陷阱（文件作用域声明归属 / 跨行 `register_tool_function` 与匿名 lambda 归属 + 剥离注释与字符串 / 按 occurrence 计上界）与笔误 —— **全部已采纳**（§一 归属规则、§三.1 AC、选项表）。复审 `APPROVE`（阻断闭合并复核本轮非阻断修改无误）。
- **critic（1 轮，`review_profile: arch`）**：`APPROVE_WITH_CONDITIONS` / `mergeable: yes` / `scope_exceeded: false` / **0 BLOCKER**；SHOULD_FIX 1 条（「未来 change 的 ADR-0096 V1 括注指针回填」不应是可选 → **已升级为必备 AC**，见 §三.1）；NIT 2 条（ADR-0094 新注补 as-of 行号锚 → **已采纳**；回执时点门禁复跑 → 落盘后复跑）已处理。


---

## 六、AC-9 指针回填回执（2026-12-31 · architect）

- **触发**：`e1-5-tls-whitelist-symbol-anchor` AC-9 architect 侧待办（builder 侧 done-when 已在验收报告 `.rddf/reviews/e1-5-tls-whitelist-symbol-anchor-verify.md`「architect 待办」登记；本文件 §三.1 与 §五 critic SHOULD_FIX 已将该回填升级为必备 AC）。
- **已回填**：`docs/adr/adr-0096-loop-execution-scope-authority.md` `:10`（AC 映射）与 `:101`（V1 括注）在「TLS 命中行白名单」后各加括注：现行实现编码 = 符号锚点（2026-12-31；5 符号 + occurrence 上界 1/1/4/2/2，见 `.rddf/reviews/e1-5-tls-whitelist-symbol-anchor-verify.md`；原行号白名单属 E1.5 归档记录，append-only 不改写）。**判据句 / D1–D5 / V1–V6 勾选 / 状态 / 决策内容逐字未改**；未改 ADR-0094、未改归档 E1.5 记录 / verify / 本文件 §一–§五原文。
- **依据**：本裁决 §一；验收报告 `.rddf/reviews/e1-5-tls-whitelist-symbol-anchor-verify.md`；实现 commit `eacb31ae`（main `476d529e`）；归档 `openspec/changes/archive/2026-12-31-e1-5-tls-whitelist-symbol-anchor/` + `openspec/specs/e1-5-tls-whitelist-symbol-anchor/spec.md`。
- **审稿**：oracle 1 轮（2026-12-31，审查域: 其他审查）判定 `APPROVE`（无 blocking：确认不需 amendment/签批、措辞不过度声称、不扩面；NIT 2 条按最小 diff 保持不改）。回填后门禁 `adr_lint` / `check_adr_status_parity` / `docs_drift_audit` 全绿。
- **（可选，未做）objective §11 待办字面行**：objective 不在 architect 写集（`arch-docs.json` 仅 `docs/adr`、`docs/architecture`、`docs/specs`）；如需台账闭环由有写集的角色 append-only 追加，不原地改 `:222`。
