# fix-lib-dsl-end-soft-path

**优先级**: 🟢 P2（潜伏缺陷：当前无运行时影响，但标准库文件全部不可执行）
**来源**: 2026-12-09 立项 `fix-dsl-assert-jump-target` 时顺带实测发现（非提案自述）
**阶段**: pi-alignment 之后 / dsl-runtime | **分类**: dsl-runtime | **类型**: bugfix
**主题**: `lib/**/*.md` 的 `next: ["/end_soft"]` 指向不存在的路径（真实路径是 `/__system__/end_soft`）
**Baseline items**: （无；DSL 标准库资产正确性）

## Status: 🟡 PARTIAL（2026-12-09：方案 A 已落地 —— 9 文件 / 17 处 `next` 与 1 处散文已改为 `/__system__/end_soft`；守卫扩面 / 引用完整性校验 / 文档 / 加载用例仍未做）

## 决策与实施记录（2026-12-09）

**用户裁决：方案 A**（改路径，不加别名）。

**已落地**（机械替换 + 实测）：

| 项 | 结果 |
|---|---|
| `next: ["/end_soft"]` → `next: ["/__system__/end_soft"]` | **17 处**（9 文件，每文件 1–2 处） |
| 散文 `` `/end_soft` `` → `` `/__system__/end_soft` `` | **1 处**（`lib/math/add.md:31`） |
| 残留检查 | `grep -rn '"/end_soft"' lib/` = **0**；`grep '/end_soft'` 除 `/__system__/end_soft` 外 = **0** |
| 新路径处数 | `grep -rn '"/__system__/end_soft"' lib/` = **17** |

**修复前后实测**（探针 `/tmp/opencode/probe/libdsl_probe.cpp`；把 `lib/math/add.md` 的路径
`/lib/math/add` 改写为 `/main` 后执行，因为 `from_markdown` 要求 `/main` 子图）：

| | 结果 |
|---|---|
| 修复前 | `THROW: Next node not found: /end_soft` |
| 修复后 | 该错误**消失**；进到下一层 `Node execution failed: Template render error: variable 'inputs.b' not found`（无 `inputs` 跑模块的预期失败） |

⇒ 本缺陷（`next` 指向不存在路径）已消除；剩下的失败与路径无关。

**仍未做（本提案保持 PARTIAL）**：

1. 守卫扩面（`tools/check_dsl_schema.sh` 只扫 `*.agent.md`，覆盖 3/48 文件）；
2. 引用完整性校验（`next`/`on_failure` 目标必须存在于本文档或 `/__system__/*`）；
3. `docs/specs/dsl.md` 的系统节点路径约定；
4. 真实加载用例（当前只有解析级覆盖）。

**为什么没同批做**：本次用户授权的范围是「改 17 处」。上述 4 项是一个独立可验收的批次
（守卫 + 负向对照 + 文档 + 测试），需另行立项；**不静默扩大范围**。（backlog：fix-lib-dsl-end-soft-path 的守卫 + 负向对照 + 文档 + 加载用例）


## Why

### 1. 17 处 `next` 指向一个不存在的节点路径（实测必现）

`lib/` 下 **9 个** 文件共 **17 处** 写 `next: ["/end_soft"]`：

| 文件 | 处数 | 是否标注 PLACEHOLDER |
|---|---:|---|
| `lib/inference/batching.md` | 2 | 是（5 处） |
| `lib/inference/cloud_engine.md` | 2 | 是（4 处） |
| `lib/inference/engine.md` | 2 | 是（1 处） |
| `lib/inference/model.md` | 2 | 是（1 处） |
| `lib/inference/decoding.md` | 2 | **否** |
| `lib/inference/kv_cache.md` | 2 | **否** |
| `lib/inference/prefix_cache.md` | 2 | **否** |
| `lib/inference/session.md` | 2 | **否** |
| `lib/math/add.md` | 1 | **否** |

而 **没有任何地方定义过 `/end_soft`**（`grep "id: end_soft" lib/ src/` = 0）。
系统节点叫 `/__system__/end_soft`，且源码注释明写它是**给标准库用的**：

```cpp
// src/modules/system/system_nodes.cpp:15
// /__system__/end_soft → soft 终止（供标准库使用）
auto soft_end = std::make_unique<EndNode>("/__system__/end_soft");
```

**实测**（编译探针 `/tmp/opencode/probe/endsoft_probe.cpp`，链接 `build-test` 的同一批静态库）：

| 写法 | 结果 |
|---|---|
| `next: ["/end_soft"]`（标准库写法） | `THROW: Next node not found: /end_soft` |
| `next: ["/__system__/end_soft"]`（系统节点真实路径） | `success=1`，trace 含 `/__system__/end_soft` |

抛出点在 `topo_scheduler.cpp::parse_node_wait_for_deps`（`if (node_map_.count(next_path) == 0) throw ...`）。

### 2. 为什么现在是"潜伏"而不是线上故障

- `StandardLibraryLoader::instance()` 只调 `load_builtin_libraries()`（**纯元数据条目**：path + signature + schema，
  不含节点）；`load_from_directory("./lib")` 是**被注释掉的一行**（`library_loader.cpp:21`）。
- ⇒ 这 48 个 `lib/**/*.md` **今天根本没有被解析/执行**，所以没人踩到。

**风险**：一旦有人启用 `load_from_directory`（或把这批 DSL 复制进图里用），第一批报错就是这个。

### 3. 机制缺口：现有守卫**扫描不到**这些文件

`tools/check_dsl_schema.sh` 的文件选择是 `find "$lib_dir" -name "*.agent.md"`：

| 范围 | 文件数 |
|---|---:|
| `lib/**/*.agent.md`（守卫实际扫描） | 3 |
| `lib/**/*.md`（真实总量） | 48 |
| 含 `/end_soft` 且**不在**守卫范围 | **9** |

⇒ 这个 schema 守卫永远看不到带 `/end_soft` 的 9 个文件，也从不校验 `next` 目标是否存在。

### 4. 测试覆盖为零

`grep lib/inference|lib/math tests/` 只命中 `test_parser.cpp` 里**内联复制**的 `/lib/math/add` 片段
（只测解析、不执行）与 `test_module_state.cpp` 的 module_states 键名。
**没有任何测试执行过 `lib/` 下的图** ⇒ 这类"资产正确性"缺陷只能靠人眼发现。

## What Changes

1. **对齐路径**（二选一，需在 change 内决策）：
   - **方案 A（推荐）**：把 9 个文件的 17 处 `/end_soft` 改成 `/__system__/end_soft`。
     理由：系统节点已经是这个名字；不引入「同一节点两个路径」的第二套命名；
     改动是纯文本替换，可机械校验。
   - **方案 B**：在加载期加别名（`/end_soft` → `/__system__/end_soft`）。
     理由：标准库与用户 DSL 可以写短名。代价：同一个节点有两条路径，
     spec 里要额外定义「别名优先级 / 是否允许用户覆盖」，且 `next` 校验要理解别名。
     ⇒ 仅当确实希望对外暴露短名时才选。
2. **守卫扩面**：`tools/check_dsl_schema.sh` 的文件选择从 `*.agent.md` 扩到 `*.md`
   （并注意 `lib/` 下 48 个文件里有些是文档而非图 —— 用「是否含 `# --- BEGIN AgenticDSL ---`」筛选，
   而不是靠扩展名）。
3. **新增引用完整性校验**：对 `lib/` 下每个图块校验 `next` / `on_failure` 目标
   「要么在本文档内定义，要么是 `/__system__/*`」——这正是能拦住本缺陷的判据。
4. **文档**：`docs/specs/dsl.md` 的标准库约定段补「系统节点路径」一节
   （`/__system__/end_soft` / `budget_exceeded` / `noop` 的用途与写法），避免下一个人再猜。
5. **测试**：至少 1 个真实加载用例（`load_from_directory` 指向临时目录内的一个真实 `lib` 片段）
   证明「标准库文件可被解析 + 执行」。

## Acceptance Criteria

- [ ] `grep -rn '"/end_soft"' lib/` = **0**（方案 A）或该写法有显式别名定义（方案 B）。
- [ ] `lib/math/add.md` 的图能被加载并执行成功（真实跑一次，不是解析通过）。
- [ ] `tools/check_dsl_schema.sh` 扫描范围覆盖 `lib/**/*.md` 中含图块的**全部**文件
      （当前 3/48 ⇒ 扩面后的实际数值写进脚本注释）。
- [ ] 新增「引用完整性」校验：在 `lib/` 下造一个 `next: ["/nope"]` 的探针文件 ⇒ 脚本 MUST exit 1
      （负向对照，证明判据非空断言）；移除探针后 exit 0。
- [ ] `docs/specs/dsl.md` 含系统节点路径约定（`/__system__/end_soft` 等）。
- [ ] 既有 `housekeeping` 系列 ctest 与 `lib/loop/*.agent.md` 相关测试零回归。

## Capabilities

- 标准化库 DSL 从「写了但跑不起来」变为「有机械校验的可执行资产」。
- 为将来启用 `load_from_directory` 铺路（否则一启用必然整批报错）。
- 把「资产正确性」纳入 CI，而不是靠人眼发现（本次就是这样发现的）。

## Impact

- **改动面**：`lib/**/*.md`（9 文件 / 17 处文本）、`tools/check_dsl_schema.sh`（扩面 + 新增校验，
  或用新脚本）、`docs/specs/dsl.md`、`tests/`（新增 1 个加载用例）。
  **不改** `src/` 生产代码（若选方案 B 则需要改 `library_loader` / `topo_scheduler`，那属更大范围）。
- **风险**：扩面到 48 个 `.md` 后，守卫可能立刻暴露**其他**既有漂移（例如文档类 `.md` 被误当图块）
  ⇒ 必须先按「含 BEGIN AgenticDSL 标记」筛选，再逐步收敛；发现的其他漂移登记为独立项，不顺手改。
- **估时**：0.5–1 天（方案 A）；方案 B 另加 0.5–1 天（加载期别名 + spec 定义）。
- **依赖**：无。与 `fix-dsl-assert-jump-target` **正交**（那个改跳转语义，这个改资产路径），
  但两者都属 DSL 运行时正确性，可排在其后做。

## 与相邻提案的边界

- `fix-dsl-assert-jump-target`（🔴 OPEN，已立项 change `2026-12-09-...`）：管 `assert.on_failure`
  **跳转语义**（层 1 目标裁剪 / 层 2 短路 / 层 3 条件边）。
  **不改** `lib/` 里任何 `next` 的路径拼写 ⇒ 与本提案不重叠。
- 本提案**不移除** `load_from_directory` 的注释状态（启用它是另一件事，需先解决「48 个文件的正确性」）。
