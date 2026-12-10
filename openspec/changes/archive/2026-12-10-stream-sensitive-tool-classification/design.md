# Design — 工具「输出敏感性」的可机判来源

## D0. 事实基线（2026-12-10 实测，可复跑）

```bash
# ① 真流式生产者（contextual）的生产注册点：只有一个
grep -rn "register_tool_function_contextual" src/ pdk/ include/
#   → src/common/tools/registry.cpp:132（定义）、secure_tool_registry.cpp:319（转发）、
#     include/agenticdsl/contract/itool_registry.h:167（接口）、
#     pdk/shell_tools/src/pdk_entry.cpp:64（**唯一生产注册** = shell/exec）
# ② V1 切片回放：**任何** tool_call 节点 stream:true 都会把结果写出
sed -n '256,305p' src/modules/executor/node_executor.cpp
#   → stream_requested && stream_sink_ => dispatch_to_tool => streamed_chunks==0 时
#     V1 切片回放（把 tool_result.data.dump() 切块 push 给 sink）
#   → 生效 spec 明文：openspec/specs/adr-0072-stream-runtime/spec.md:41-49
#      「2 类节点 (tool_call / dsl_call) 运行时流式触发」+ Scenario「tool_call 节点 stream: true 触发切片回放」
#   → 既有测试实证：tests/test_stream_runtime.cpp:330-349（plain echo 工具的内容进了 sink）
# ③ 「read_only 但输出是秘密」的反例
sed -n '288,315p' pdk/shell_tools/src/pdk_entry.cpp        # shell/env
sed -n '61,99p'   pdk/fs_tools/src/pdk_entry.cpp           # fs/read
# ④ ToolMetadata 现有字段（无敏感性维度）
sed -n '84,150p' src/common/policy/execution_policy.h
```

**两条必须区分的事实（第一版 design 在这里犯了错，已订正）**：

| 面 | 谁能产出 chunk | 例子 |
|---|---|---|
| **真流式生产者**（contextual handler） | 只有注册了 contextual handler 的工具 | 今天只有 `shell/exec` |
| **V1 切片回放** | **任何**工具，只要它被 `stream: true` 的 tool_call 节点调用 | 今天 `fs/read` 就能把文件内容切片写出 |

⇒ 「只有 1 个工具能产流」是**错的**：V1 回放让**任意**工具都能把结果写进 sink。
这就是为什么敏感性判定**不能**只覆盖 contextual 工具，也**不能**按 `category` 猜「只读就安全」——
`fs/read` 恰恰是「只读 + 今天就能把内容写出 + 最可能读出秘密」的那一类。

---

## D1. 敏感性来源 = **显式三态声明**；未声明 ⇒ **按敏感处理**

**字段**（`ToolMetadata` 末尾追加）：

```cpp
std::optional<bool> sensitive_output;   // nullopt = 未声明；true/false = 显式表态
```

**判定**（唯一入口）：

```cpp
enum class SensitivityBasis { kExplicitTrue, kExplicitFalse, kUndeclared };

struct ToolSensitivity { bool sensitive; SensitivityBasis basis; };

inline ToolSensitivity classify_tool_sensitivity(const ToolMetadata& meta) {
  if (meta.sensitive_output.has_value()) {
    return {*meta.sensitive_output,
            *meta.sensitive_output ? SensitivityBasis::kExplicitTrue
                                   : SensitivityBasis::kExplicitFalse};
  }
  return {true, SensitivityBasis::kUndeclared};   // fail-safe：未声明 ⇒ 敏感
}
```

**三条设计理由**：

1. **为什么是三态而不是 `bool`**：裸 `bool` 的默认值 `false` 与「作者显式写了 `false`」在类型上
   不可区分 ⇒ 「显式声明才放行」这条 fail-safe 判据**无法成立**（实测：按裸 bool 实现，
   「Execute 工具显式声明 false ⇒ 非敏感」这条断言恒红）。三态让「未表态」与「已确认安全」分开。
2. **为什么默认是敏感而不是按 category 推断**：`ReadOnly` 与「输出安全」不是同一件事 ——
   `fs/read` 与 `shell/env` 都是只读，而它们恰恰最可能读出秘密。任何「按注解推断为安全」的
   兜底都会把这两类**静默放行**（第一版 design 的兜底正是这个错误，已由评审否决）。
3. **为什么 `basis` 必须返回**：闸口（要不要过闸）与默认策略（敏感工具是否默认允许流式）对
   「为什么」的需求不同；只传 bool 会让两侧各自重建判定逻辑，必然漂移（本仓先例：`session_id` 两位置）。

**代价（必须承认）**：默认敏感意味着**所有未表态的工具**（含第三方 PDK 插件、MCP 动态注册工具）
都落进敏感侧。若将来 H 的 B 部分接「敏感 ⇒ 默认关流式」且不做批量表态迁移，会**大范围改变行为**。
⇒ 这正是 H 的默认方向应选 **B2（允许但强制过闸）+ fail-closed 降级**而不是「默认关闭」的原因：
B2 下「敏感」只意味着「必须过闸」，不牺牲实时性。

---

## D2. 为什么**不**按 `category` / 现有注解兜底

| 方案 | 结论 | 理由 |
|---|---|---|
| **A. 三态显式声明 + 未声明⇒敏感（本 design）** | ✅ **采纳** | 唯一能表达「我确认过安全」的通道；未表态时落保守侧；不依赖任何注解猜测 |
| B. 显式声明 + 兜底 `Execute`/`open_world` | ❌ 否决（**第一版采用的方案，评审后废弃**） | `ReadOnly` 工具（`fs/read` / `shell/env`）落 `kNone` ⇒ 判非敏感；而它们今天就能经 V1 回放把内容写出 ⇒ **最该保护的路径静默放行** |
| C. 复用 `destructive` | ❌ 否决 | 描述**副作用**；`fs_tools` 的 write/delete 是 destructive 但输出只是路径 |
| D. 复用 `read_only`（「只读 ⇒ 安全」） | ❌ 否决 | 最危险的反向结论：`shell/env` / `fs/read` 都是只读且最可能读出秘密 |
| E. 复用 `open_world` | ❌ 否决 | 只覆盖外部交互，漏掉本地命令执行与本地文件读取 |
| F. 不做工具级声明，只按输出内容判 | ❌ 否决（本期） | 逐块判定需敏感词表/正则/实体识别，属 redaction 面；且「已流出不可撤回」让内容判据的延迟不可接受 |

---

## D3. 「未声明」的处置与它的准确含义

- **未声明 ⇒ 敏感**（`kUndeclared`）。这是默认姿态，不是指控。
- **`kUndeclared` ≠ 已验证敏感**，正如 **`kExplicitFalse` ≠ 已证明安全**：
  本函数只回答「默认姿态」，不是内容审计。这一点 MUST 写进函数注释与 `docs/specs/dsl.md`。
- **第三方插件 / 未表态工具**：本 change **不强制**其声明显式位（改成 MUST 会破坏既有插件），
  兜底照常（⇒ 敏感），并由守卫保证「新增的 contextual 生产者必须表态」（D5）。
- **本 change 不做批量表态迁移**：给所有既有工具逐个写 `sensitive_output` 属 H 的 B 部分
  （那时才需要「哪些工具可以放行」的完整清单）。本 change 只给**已有证据表明输出性质**的工具表态
  （`shell/exec` / `shell/env` / `shell/which`）。

## D4. 放置位置

- **字段**：`src/common/policy/execution_policy.h` 的 `ToolMetadata`（该文件在 `PDK_CONTRACT_DEPS`）。
- **判定函数**：同头文件内 `inline`（`classify_tool_sensitivity`），理由：① 插件也能调，不需链宿主符号；
  ② 判定无状态无依赖；③ 放 `.cpp` 会让 PDK `.so` 需要宿主符号。
- **不放进 `ToolMetadata` 的成员函数**：保持 aggregate —— 仓内大量使用
  `{.name = ..., .read_only = ...}` 指定初始化，加成员函数会破坏它。

## D5. 守卫（「能产流但未表态」必须机判）

**判据 1（静态）**：`scripts/check-tool-sensitivity.sh` —— 对每个 **contextual 注册点**
（`register_tool_function_contextual(` 的生产调用点）做**括号配对**定位其 `ToolMetadata{...}` 块，
要求**块内**出现 `sensitive_output`。

- **排除清单**（不排除会恒红）：`src/common/tools/registry.cpp`（定义）、
  `src/common/tools/secure_tool_registry.cpp`（转发）、`include/**`（接口）、`tests/**` / `examples/**`（fixture）。
- **必须块内**：全文 grep 不够 —— 「声明写在块外」应判红（自检突变体 2 专门测这个）。
- **覆盖边界（写清，不越界宣称）**：本判据**只**覆盖 contextual 生产者；
  **V1 切片回放路径不在本判据范围** —— 那条外发面由 `adr-0072-d1-stream-redaction` 的闸口负责。

**判据 2（运行时）**：`tests/test_tool_sensitivity.cpp` —— 三态判定逐格断言（含真实插件元数据）；
对照组 `shell/which`（显式 false）证明放行通道真实可用。

⚠️ **判据 2 不是「注入假工具让静态守卫点出」**：静态脚本只能看源码，注入运行时对象与它无关
（第一版 tasks 写错了这一点，会写出假绿断言）。

**自检**：`--self-test` 两个突变体（删 `shell/exec` 声明 / 把声明挪到块外）+ 空变异对照。

## D6. 与 H 的 B 部分、redaction 的关系（本 change 只提供依据）

```
本 change:  classify_tool_sensitivity()  ──►  「默认姿态 = 敏感」可判定
                           │
        ┌──────────────────┴──────────────────┐
        ▼                                     ▼
redaction 闸口（另立）                H 的 B 部分（另立）
「要不要过闸、怎么替换」              「敏感工具默认是否允许流式」
```

**本 change 不改任何运行时默认**：`stream: true` 的行为逐字节不变（AC-6 用既有流式测试钉住）。

## D7. 本 change **不**把 `sensitive_output` 加进 `tool.execution.start` 的 annotations payload

`tool_call_executor.h:114-118` 显式列 4 个 key（`read_only` / `destructive` / `idempotent` / `open_world`）
构造 `annotations`。本 change **不动**该 payload —— 否则会改变既有事件载荷，与 AC-6「既有断言不变」冲突。
若要把它加入审计，属独立 change（且需同步 ADR-0068 附录 A 的 payload 栏）。

## D8. ABI 边界的准确表述（DSO by-value）

`ToolMetadata` 经 `IToolRegistry::register_tool_function_contextual(std::string, ToolMetadata, ...)`
**按值跨 DSO 传递**（`pdk/shell_tools/src/pdk_entry.cpp:64` → `registry.cpp:132`）。追加字段改变 `sizeof`。
`CURRENT_ABI_VERSION=2` / `SUPPORTED_ABI_VERSIONS={1,2}`（`plugin_info.h:76-77`）**拦不住**用旧头编译的插件
（其 `abi_version` 仍是 2）⇒ 宿主按更大尺寸拷贝 ⇒ 新成员读到越界内容。

**准确结论**：
- **in-tree 插件**：同仓重编（`--target ShellTools` 等）后一致 ⇒ 本 change 的验证前提。
- **独立 PDK 仓**：`execution_policy.h` 在 `PDK_CONTRACT_DEPS` ⇒ `scripts/sync-pdk.sh` 同步头文件后重编一致。
- **部署期 stale `.so`**：这是**既有 11 次追加沿用的模式**（`execution_policy.h:79-81` 自陈），不是本 change 引入；
  故 AC-7 的「非 BREAKING」应表述为「**源码级非破坏**（既有注册点零修改可编译）」，
  **不**主张「任意旧 `.so` 可混跑」。
