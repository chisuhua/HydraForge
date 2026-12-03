# Spec — 修 `g_cancellation_registry` 的双析构（缺陷 B）

## ADDED Requirements

### Requirement: 跨 `.so` 共享的 CancellationRegistry 全局 MUST 平凡可析构

跨可执行文件与 PDK 插件 `.so` 共享的 `g_cancellation_registry` MUST 是**平凡可析构**类型
（裸指针），MUST NOT 是带非平凡析构器的智能指针。

理由：宿主与插件 `.so` 各自注册静态析构器，而 ELF **符号插入**会让两者指向**同一个对象**
⇒ 非平凡析构器被调用两次 ⇒ 第二次对**已释放**的控制块减引用计数 ⇒ heap-use-after-free。

所有权 MUST 由**宿主**持有（`std::shared_ptr`），全局只发布**非拥有观察指针**；
插件侧 MUST 只读。

#### Scenario: 全局是平凡可析构类型

- GIVEN 编译 `pdk/chat_session` 的公共头
- WHEN 编译期求值 `std::is_trivially_destructible_v<decltype(g_cancellation_registry)>`
- THEN 该值 MUST 为 `true`
- AND 该事实 MUST 由**编译期断言**守卫（改动者改回智能指针 ⇒ 编译失败）

#### Scenario: 插件卸载后进程退出不产生 use-after-free

- GIVEN 一个加载了 PDK 插件（`libLoopAgent.so`）并在退出前 `dlclose` 的宿主进程
- WHEN 进程退出（宿主 atexit 析构器运行）
- THEN MUST NOT 对**已释放**的共享状态做引用计数递减
- AND 在 ThreadSanitizer 下 MUST 报告 **0** 条告警

### Requirement: 宿主的 registry 生命周期 MUST 覆盖插件使用期

宿主 MUST 以 `std::shared_ptr` 持有 CancellationRegistry，并保证其存活期**覆盖**
会话与插件的使用期；全局观察指针 MUST NOT 在插件仍可能被调用时悬垂。

#### Scenario: 局部变量声明顺序保证 registry 最后析构

- GIVEN 宿主同时声明 registry 持有者、会话对象与工具后端
- WHEN 离开作用域（逆序析构）
- THEN 会话与工具后端 MUST 先于 registry 析构
- AND 插件 `dlclose` MUST 发生在 registry 析构之前
