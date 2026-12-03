# 提案 — 扩展 handler 组合语义与失败策略（Pi #54 / 3.2b 第二段）

## Why

baseline #54「handler 组合语义（通知/变更/链式/门控/覆盖）」= **❌（无明确语义文档）**。

#53 落地后，扩展面已能订阅与派发，但**多个 handler 订阅同一主题时怎么叠加**仍然未定义：

- 两个插件都改 payload ⇒ 谁赢？累加还是覆盖？
- 一个插件想「认领」这次事件 ⇒ 有没有「首个产出结果者胜出」的机制？
- 一个插件抛异常 ⇒ 事件放行还是拒绝？**逐订阅可配**还是全主题一个口径？
- 订阅方能不能否决一个**通知类**点位？

⇒ 没有语义 = 插件作者只能猜 ⇒ 多插件场景下行为不可预测 ⇒ 扩展面无法被信任。

## What Changes

1. **订阅级组合语义**（`ExtensionHandlerKind`，五类）：`kNotify`（通知·知情不改）/
   `kTransform`（就地变更·累积）/ `kChain`（链式·首个认领者胜出）/ `kGate`（门控·可否决）/
   `kOverride`（覆盖·最后一个写入者胜出）。
2. **订阅级失败策略**（`ExtensionFailurePolicy`）：`kFailOpen` / `kFailClosed`；
   缺省由主题的目录属性推导（门控类 ⇒ fail-closed，通知类 ⇒ fail-open）。
3. **链式认领机制**：`ExtensionEvent::chain_resolved` ⇒ 首个认领者之后**后续 handler 不再执行**。
4. **规则集固化**（三层）：
   - R1（主题级否决权）：只有**门控类主题**的取消请求有否决效力；
   - R2（订阅级组合语义）：见上表；
   - R3（失败策略）：fail-open = 跳过该 handler；fail-closed = 门控类主题上拒绝事件。
   另加 R4（链式认领）/ R5（门控理由：首条保留、其余进 warnings）/ R6（失败 handler 无效果）。
5. **语义文档**（**新增** `docs/specs/extension-events.md`）：两层模型 + 规则集 + 五类语义表 +
   失败策略表 + 派发算法 + 点位表 + 与 hook 面的正交关系 + 并发说明 + 扩展作者示例。

## Acceptance

- [x] 五类组合语义各自可判：
      通知（payload 改写被回滚）/ 就地变更（改写累积、后一个看到前一个的）/
      链式（首个认领者之后不再执行）/ 门控（可否决、理由首条保留）/
      覆盖（最后一个**实际写入**者胜出）。
- [x] 失败策略**逐订阅可配**：fail-open（事件结果不受影响）vs fail-closed
      （门控类主题上事件被拒且理由含异常信息）。
- [x] fail-closed 落在**通知类主题**上时**退化为「无效果」**（主题不允许否决 ⇒ 无处可拒）。
- [x] 缺省语义由主题属性推导（门控类 ⇒ kGate + fail-closed；通知类 ⇒ kNotify + fail-open）。
- [x] **既有行为不变**（#53 的两参订阅入口逐字保持原语义）⇒ #53 的 12 个用例全绿。
- [x] 语义文档 `docs/specs/extension-events.md` 落地（含点位表与扩展作者示例）。
- [x] 守卫：`tests/test_extension_registry.cpp` 增 8 例（21 例 / 96 断言）。
- [x] 门禁 core **308/308** + examples **44/44**。

## Capabilities

- agent-extensions：多插件订阅同一事件时的行为**可预测**（谁赢、能否决、崩了怎么办）。

## Impact

- 修改：`include/agenticdsl/contract/iextension_registry.h`（新增两个枚举 + `chain_resolved`
  字段 + 四参订阅重载）、`src/common/extensions/extension_registry.{h,cpp}`（组合语义实现）、
  `tests/test_extension_registry.cpp`（+8 例）。
- 新增：`docs/specs/extension-events.md`（语义文档）。
- **无 ABI 破坏**：既有两参订阅入口保留；新增枚举与重载是**增量**。
