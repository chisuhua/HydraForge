# 设计 — prompt 模板占位符规范（Pi #58）

## 1. 为什么落在 **PDK 公开头**（而不是 contract）

| 候选 | 判定 |
|------|------|
| `include/agenticdsl/contract/`（contract 集） | ❌ contract 是**接口**层（`IInteractionBus` / `IToolRegistry` …）；模板展开是**纯文本函数**，不是接口 ⇒ 且新增 contract 头会改动 `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS`（**16 头**硬编码清单 + `tests/test_sync_pdk_contract.sh` 的期望值）⇒ 无谓的连锁 |
| `src/common/utils/`（core 实现） | ❌ 纯函数放 core 会让 **PDK 反向依赖 core**（ADR-0021 §3.5：PDK 头只依赖 contract） |
| **`include/agenticdsl/pdk/`（PDK 公开头，header-only）** | ✅ **选它**：① 模板规范是**面向扩展作者**的 API（与 `tool_macros.h` / `command_macros.h` 同层）；② header-only ⇒ **零链接依赖**，core / PDK / 插件任一层都能用；③ 不动 contract 清单 ⇒ 不触发 sync-pdk 的连锁 |

## 2. 语义设计（逐条决策）

| 形态 | 语义 | 理由 |
|------|------|------|
| `$1` / `$2` / … | 第 N 个参数；**未提供 ⇒ 空串** | shell 风格；缺参数不是错误（模板可以容错） |
| `$12`（**多位**） | 第 12 个参数 | 规范明确写死（避免「$1」+「2」的歧义）；需要单数字时用 `${1}2` |
| `$@` | 全部参数，单空格连接 | Pi 语义；文本模板里不需要保留逐参数引号 |
| `${1}` | ≡ `$1` | 与 `$N` 等价，便于在数字后紧跟文字时消歧 |
| `${1:-default}` | `$1` **缺失或为空** ⇒ `default` | shell 的 `:-` 语义（`-` 只判未设置，`:-` 还判空） |
| `$$` | 字面 `$` | 转义出口，避免 `$` 无法出现在正文里 |
| 未知 `$x` | **原样保留** | 不吞占位符 ⇒ 模板作者能看出自己写错了什么 |
| 未闭合 `${` | **原样保留** | 同上 |
| `$ARGUMENTS` | **原始**参数串、**仅首个**替换 | **历史兼容**（Phase 2.1）：既有模板结果逐字节不变 |

## 3. 引号语义（切分阶段）

```
src/a.cpp  "two words"  'three words'  escaped\ space
   ↓
["src/a.cpp", "two words", "three words", "escaped space"]
```

| 规则 | 细节 |
|------|------|
| 引号外空白 | 分隔参数 |
| `"…"` | 保留空白；`\` 转义下一个字符 |
| `'…'` | **全字面**（连 `\` 也不转义） |
| `\`（引号外） | 转义下一个字符 |
| 空引号 `""` | 产出**一个空参数**（不是「没有参数」） |
| 未闭合引号 | 其余内容整体作为该参数（**不报错**） |

⚠️ **切分只影响新占位符**（`$N` / `$@` / `${…}`）；`$ARGUMENTS` 仍用**原始**串
（历史兼容）⇒ 「引号被吃掉」这件事对既有模板不可见。

## 4. 接线点与「无占位符 ⇒ 追加」的历史规则

`request_assembly.cpp::expand_prompt_template` 是 chat 主路径实际调用的入口
（`chat_session.cpp:674` / demo `main.cpp:882`）：

```
/name args
   ↓
命中模板？
   ├─ 否 ⇒ nullopt（原文透传，上层决定）
   └─ 是 ⇒
        ① args = parse_template_args(raw_args)
        ② out  = expand_template_placeholders(body, args, raw_args)
        ③ 若 body **无任何占位符** 且 raw_args 非空 ⇒ 追加 raw_args（末尾补换行）
```

③ 是 **Pi #12 的原语义**（`$ARGUMENTS` 出现之前就有的兜底）⇒ 保留。
② 内部已覆盖 `$ARGUMENTS` ⇒ **两条路径不重叠**（有 `$ARGUMENTS` ⇒ 不追加）。

## 5. 行为变化矩阵（诚实边界）

| 模板正文 | 参数 | 旧行为 | 新行为 |
|----------|------|--------|--------|
| 含 `$ARGUMENTS` | 任意 | 首个 `$ARGUMENTS` ← **原始串** | **相同** |
| 无任何占位符 | 非空 | 末尾追加**原始串** | **相同** |
| 含 `$1`（新语法） | 非空 | 末尾追加原始串（`$1` 当普通文本） | **`$1` ← 第 1 个参数**（不再追加） |
| 含 `$1` | 空 | `$1` 原样留在正文 | `$1` → **空串** |

⇒ **仅第 3、4 行变化**（这正是 #58 要引入的语义）。仓内**无**既有
`.hydraforge/prompts/` 模板 ⇒ 无实际影响；用户既有模板（用 `$ARGUMENTS`）**不受影响**。

## 6. 守卫

| 层 | 守卫 | 抓什么 |
|----|------|--------|
| **既有**（零新增） | `tests/test_pdk_chat_session_request_assembly.cpp`（core） | `$ARGUMENTS` 替换 + 无占位符追加 + 未命中 nullopt ⇒ **历史行为** |
| **新增** | `examples/pdk_chat_demo/tests/test_prompt_template.cpp`（10 例 / 43 断言） | 新规范的每条形态 + AC 正例 + 历史语义再锁一次 |
