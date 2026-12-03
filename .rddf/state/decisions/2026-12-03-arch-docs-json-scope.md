# 决策记录 — 项目级 `arch-docs.json` 扩面（`docs/specs` 进 / `docs/research` 不进）

> **日期**：2026-12-03｜ **决策人**：作者（授权「切 architect 处理三项」）｜ **执行**：architect
> **落点**：`.rddf/config/arch-docs.json`（新建）
> **来源**：critic 对 ADR-0091 §二.7.2 并发契约修订的 SHOULD_FIX 4 ——「这是角色写集扩面，需留决策记录，
> 否则未来会话无法区分『刻意扩面』与『顺手加的文件』」。

## 背景

本仓此前**没有**项目级 `.rddf/config/arch-docs.json` ⇒ 按 §架构文档范围 的判定三态，architect 的
架构文档面落 **fallback 目录集**（`docs/adr` / `docs/architecture` / `docs/architecture/adr` /
`docs/designs` / `docs/design` + 顶层 `adr/`、`rfc/`、`specs/`）。

2026-12-03 的 architect 批次需要同步 `docs/specs/extension-events.md` §八（「并发契约目前无 ADR
归属」⇒ 改为指向 ADR-0091 §二.7.2 H1–H7）。oracle 判定该同步**必须同批做**（不改则治理面自相矛盾：
本批的核心交付「关闭边界」被自家 spec 否定），但该文件**不在 architect 写集** ⇒ 首次编辑被角色门
**fail-closed 拒绝**（取证见 `.rddf/reviews/adr-0091-hook-concurrency-amendment.md`）。

## 决策

**新建 `.rddf/config/arch-docs.json`**，`arch_paths = ["docs/adr", "docs/architecture", "docs/specs"]`，
`exclude_paths = []`。

### 为何 `docs/specs` 进

1. 该目录放的是**规约/契约层**文档（`extension-events.md` = 扩展面 R1–R6 / 派发算法 / 并发 / 生命周期；
   `dsl.md` = DSL 语义规范），与 ADR 同属「决策的规约层」，不是实现细节。
2. ADR-0091 自己已登记下沉路径：「待实施 change 立项时把 §二.7.1/§二.7.2 的落地细节下沉到该 change 的
   design.md」⇒ **spec 是 ADR 的既定下游落点**，两份文档需要**同批同步**的能力。
3. 扩面后 architect 可保持「ADR ↔ spec ↔ 事实登记」三者一致，而不必等 builder 代改。

### 为何 `docs/research` 不进

`docs/research/2026-11-27-pi-capability-baseline.md` 是**冻结快照**（文件头明写「初评列保持 2026-11-27
快照原样」+「现况见 as-built」）⇒ **不属架构决策类文档目录**；它的 #36 行只需在**文件头**加一行指针
（不改单行），属**事实性文本同步** ⇒ 属 builder 面（`.rddf/**` 与 `docs/**` 的写集），不在 architect 面。

### 口径

- 本次是本仓**首次显式固化** arch 面（此前 = fallback 目录集）。固化后 **config 优先、fallback 兜底**。
- 扩面只涉及**architect 的写集**，不涉及治理面（`~/.config/opencode/**`）⇒ 不触发治理面必审通道。
- 决策依据（oracle + critic 双审结论）见 `.rddf/reviews/adr-0091-hook-concurrency-amendment.md`。

## 影响与回滚

- **影响**：architect 可写 `docs/specs/**`（含 `dsl.md` 的公开契约）。判据面不变（仍只审 ADR /
  架构文档面）。
- **回滚**：删除 `.rddf/config/arch-docs.json` ⇒ 自动回落到 fallback 目录集（`docs/specs` 再次对
  architect 只读）。**无代码依赖、无格式依赖** ⇒ 回滚零成本。
