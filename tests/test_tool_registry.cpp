#include "catch_amalgamated.hpp"
#include "common/tools/registry.h"
#include "common/llm/llm_tool.h"

#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <nlohmann/json.hpp>

using namespace agenticdsl;
using nlohmann::json;

// Mock LLM tool for testing
class MockLLMTool : public ILLMTool {
public:
    MockLLMTool(const std::string& tool_name) : tool_name_(tool_name) {}

    LLMResult generate(const std::string& prompt, const LLMParams& params = {}) override {
        LLMResult result;
        result.success = true;
        result.text = "Mock response for: " + prompt;
        result.tokens_generated = 10;
        return result;
    }

    bool is_available() const override { return true; }
    std::string name() const override { return tool_name_; }

private:
    std::string tool_name_;
};

TEST_CASE("ToolRegistry can register LLM tool", "[tool_registry][llm_tool]") {
    ToolRegistry registry;
    
    auto llm_tool = std::make_unique<MockLLMTool>("test_llm");
    LLMParams params;
    params.temperature = 0.5f;
    params.max_tokens = 256;
    
    registry.register_llm_tool("test_llm", std::move(llm_tool), params);
    
    REQUIRE(registry.is_llm_tool("test_llm") == true);
}

TEST_CASE("ToolRegistry can check if tool is not LLM tool", "[tool_registry][llm_tool]") {
    ToolRegistry registry;
    
    REQUIRE(registry.is_llm_tool("web_search") == false);
    REQUIRE(registry.is_llm_tool("nonexistent") == false);
}

TEST_CASE("ToolRegistry can get LLM params", "[tool_registry][llm_tool]") {
    ToolRegistry registry;
    
    auto llm_tool = std::make_unique<MockLLMTool>("test_llm");
    LLMParams params;
    params.temperature = 0.5f;
    params.max_tokens = 256;
    params.model = "llama-2";
    
    registry.register_llm_tool("test_llm", std::move(llm_tool), params);
    
    const auto& retrieved_params = registry.get_llm_params("test_llm");
    REQUIRE(retrieved_params.temperature == 0.5f);
    REQUIRE(retrieved_params.max_tokens == 256);
    REQUIRE(retrieved_params.model == "llama-2");
}

TEST_CASE("ToolRegistry can call LLM tool", "[tool_registry][llm_tool]") {
    ToolRegistry registry;
    
    auto llm_tool = std::make_unique<MockLLMTool>("test_llm");
    registry.register_llm_tool("test_llm", std::move(llm_tool), LLMParams{});
    
    auto result = registry.call_llm_tool("test_llm", "Hello world", LLMParams{});
    
    REQUIRE(result.contains("success") == true);
    REQUIRE(result["success"] == true);
    REQUIRE(result.contains("text") == true);
}

TEST_CASE("ToolRegistry returns error for non-existent LLM tool", "[tool_registry][llm_tool]") {
    ToolRegistry registry;
    
    auto result = registry.call_llm_tool("nonexistent", "prompt", LLMParams{});
    
    REQUIRE(result.contains("error") == true);
}

TEST_CASE("ToolRegistry list_tools includes LLM tools", "[tool_registry][llm_tool]") {
    ToolRegistry registry;
    
    auto llm_tool = std::make_unique<MockLLMTool>("test_llm");
    registry.register_llm_tool("test_llm", std::move(llm_tool), LLMParams{});
    
    auto tools = registry.list_tools();
    
    bool found = false;
    for (const auto& t : tools) {
        if (t == "test_llm") {
            found = true;
            break;
        }
    }
    REQUIRE(found == true);
}

TEST_CASE("ToolRegistry has_tool works for LLM tools", "[tool_registry][llm_tool]") {
    ToolRegistry registry;
    
    auto llm_tool = std::make_unique<MockLLMTool>("test_llm");
    registry.register_llm_tool("test_llm", std::move(llm_tool), LLMParams{});
    
    REQUIRE(registry.has_tool("test_llm") == true);
    REQUIRE(registry.has_tool("nonexistent") == false);
}

TEST_CASE("ToolRegistry get_llm_params throws for non-LLM tool", "[tool_registry][llm_tool]") {
    ToolRegistry registry;

    REQUIRE_THROWS_AS(registry.get_llm_params("web_search"), std::runtime_error);
}

// ============================================================================
// R3 scenario 1 (Oracle bg_8237a316 SHIP-with-fixes Major #2):
// Spec R3 "并发 register + unregister 无数据竞争 (TSan 干净)"
// 2 线程并发不同工具名 register/unregister, 写-写通过 mutation_mutex_ 串行化.
// ============================================================================
#include <atomic>
#include <thread>

TEST_CASE("ToolRegistry concurrent register+unregister write-write safe",
          "[tool_registry][concurrency][mutex][oracle-ship-with-fixes]") {
    ToolRegistry registry;
    // Pre-register 2 个工具: a (后续不操作), c (被 t2 unregister)
    struct DummyFn {
        json operator()(const std::unordered_map<std::string, std::string>&) const {
            return json{{"ok", true}};
        }
    };
    ToolMetadata dummy_meta{};
    registry.register_tool("a", dummy_meta, DummyFn{});
    registry.register_tool("c", dummy_meta, DummyFn{});
    REQUIRE(registry.has_tool("a"));
    REQUIRE(registry.has_tool("c"));

    // 启动屏障: 双线程等到 barrier 后并发执行
    std::atomic<bool> start{false};
    std::atomic<int> done_count{0};
    std::atomic<bool> register_ok{false};

    std::thread t_register([&]() {
        while (!start.load(std::memory_order_acquire)) { /* spin wait */ }
        struct NewTool {
            json operator()(const std::unordered_map<std::string, std::string>&) const {
                return json{{"new", true}};
            }
        };
        registry.register_tool("b", dummy_meta, NewTool{});
        register_ok.store(true, std::memory_order_release);
        done_count.fetch_add(1, std::memory_order_release);
    });

    std::thread t_unregister([&]() {
        while (!start.load(std::memory_order_acquire)) { /* spin wait */ }
        // unregister 'c' — 不同 tool_name (与 register 路径不冲突)
        registry.unregister_tool_function("c");
        done_count.fetch_add(1, std::memory_order_release);
    });

    // 同步释放
    start.store(true, std::memory_order_release);
    t_register.join();
    t_unregister.join();

    // 终态断言
    REQUIRE(done_count.load() == 2);
    REQUIRE(register_ok.load());
    REQUIRE(registry.has_tool("a"));
    REQUIRE(registry.has_tool("b"));
    REQUIRE_FALSE(registry.has_tool("c"));
    // TSan cleanliness 在 tsan preset 下验证 (per spec R3 scenario 1)
}

// === change 2026-12-05-tool-registry-read-safety T3.1（AC-4）=================
// COW 重写**不得松动**四项策略校验（tasks.md ⓪ 硬约束 3 / design D6）：
// 校验必须仍发生在**写路径上**，不能因为"构建新快照"而被绕过。
// 第三项（危险类别 + plan&agent 都免审批 ⇒ 抛）尤其重要：Phase 4.1 的 MCP 工具
// 正是靠「category=Network + 要求审批」才不被这道校验拒掉 ⇒ 静默松动会让一个
// 本该 fail-closed 的守卫消失，而且症状是「注册成功了」而不是「报错」。
TEST_CASE("ToolRegistry write-path policy validations are enforced and reject without side effects",
          "[tool_registry][ac4]") {
    ToolRegistry registry;
    auto meta = [](const std::string& name) {
        ToolMetadata m{};
        m.name = name;
        m.description = "ac4 guard";
        m.domain = "ac4";
        m.category = ToolCategory::ReadOnly;
        m.min_layer = LayerProfile::Workflow;
        m.approval = ApprovalPolicy{true, true, false, false};
        m.input_schema = json{{"type", "object"}};
        return m;
    };
    auto fn = [](const std::unordered_map<std::string, std::string>&) {
        return json{{"ok", true}};
    };
    auto snapshot_names = [&registry]() {
        std::set<std::string> names;
        for (const auto& [name, m] : registry.list_metadata()) { (void)m; names.insert(name); }
        return names;
    };

    const auto before = snapshot_names();

    // ① 空名 ⇒ 抛，且点名原因
    REQUIRE_THROWS_AS(registry.register_tool_function("", meta(""), fn), std::invalid_argument);
    try {
        registry.register_tool_function("", meta(""), fn);
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("must not be empty") != std::string::npos);
    }

    // ② 重名 ⇒ 抛 already registered（内置 3 个工具之一即可当锚点）
    //    R2 Scenario 2 的后半句「已存在的同名工具 MUST **不被覆盖**」也要钉住内容层面，
    //    不能只钉名字集合（否则"抛了但顺手把 metadata 改了"这种实现也能全绿）。
    const auto web_search_meta_before = [&registry]() {
        for (const auto& [name, m] : registry.list_metadata()) {
            if (name == "web_search") return m.description;
        }
        return std::string("<absent>");
    }();
    REQUIRE(web_search_meta_before == "Search the web");
    REQUIRE_THROWS_AS(registry.register_tool_function("web_search", meta("web_search"), fn),
                      std::invalid_argument);
    try {
        registry.register_tool_function("web_search", meta("web_search"), fn);
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()).find("already registered") != std::string::npos);
    }

    // ③ 危险类别（Execute / Network / StateModify）+ plan&agent 均免审批 ⇒ 抛
    for (ToolCategory dangerous : {ToolCategory::Execute, ToolCategory::Network,
                                   ToolCategory::StateModify}) {
        const std::string name = "ac4/danger-" + std::to_string(static_cast<int>(dangerous));
        ToolMetadata m = meta(name);
        m.category = dangerous;
        m.approval = ApprovalPolicy{false, false, false, false};  // plan/agent 都免审批
        INFO("category=" << static_cast<int>(dangerous));
        REQUIRE_THROWS_AS(registry.register_tool_function(name, m, fn), std::invalid_argument);
        try {
            registry.register_tool_function(name, m, fn);
        } catch (const std::exception& e) {
            CHECK(std::string(e.what()).find("dangerous category") != std::string::npos);
        }
    }
    // ③b 对照：同一危险类别但**要求审批** ⇒ 必须注册成功
    //     （这一条是 Phase 4.1 MCP 工具能进注册表的前提；只有 ③ 没有 ③b 的话，
    //      「一律拒绝危险类别」这种更严的错实现也能让本用例全绿）
    {
        ToolMetadata m = meta("ac4/network-with-approval");
        m.category = ToolCategory::Network;
        m.approval = ApprovalPolicy{true, true, false, false};
        REQUIRE_NOTHROW(registry.register_tool_function(m.name, m, fn));
        CHECK(registry.has_tool("ac4/network-with-approval"));
    }

    // ④ allowed_layers 非空但不含 min_layer ⇒ 抛
    {
        ToolMetadata m = meta("ac4/layer-mismatch");
        m.min_layer = LayerProfile::Cognitive;
        m.allowed_layers = {LayerProfile::Workflow};  // 不含 Cognitive
        REQUIRE_THROWS_AS(registry.register_tool_function(m.name, m, fn), std::invalid_argument);
        try {
            registry.register_tool_function(m.name, m, fn);
        } catch (const std::exception& e) {
            CHECK(std::string(e.what()).find("min_layer not in allowed_layers") != std::string::npos);
        }
    }

    // ⑤ **失败零状态变更**：以上每一次拒绝都不得在表里留下任何痕迹
    //     （COW 下天然成立 —— 抛错时新快照根本没发布；旧实现也成立，因为校验在插入前。
    //      这条断言的价值是：将来若有人把校验挪到「构建快照之后」，这里会变红。）
    //     ⚠️ 基准必须取 ③b **之后**的集合：那一次是合法注册，算它才是对的
    //        （本条在第一版写错成 ①之前的集合，跑基线时才暴露 ⇒ 佐证「基线要真跑」）。
    // 被拒的同名注册**不得改动原条目**（内容层面，不只是名字集合）
    std::string web_search_meta_after = "<absent>";
    for (const auto& [name, m] : registry.list_metadata()) {
        if (name == "web_search") web_search_meta_after = m.description;
    }
    CHECK(web_search_meta_after == web_search_meta_before);

    const auto accepted = snapshot_names();
    CHECK(accepted.size() == before.size() + 1);  // 只有 ③b 那一条进来了
    // Execute=2 / Network=3 / StateModify=4（ToolCategory 声明序）⇒ 三条都被拒
    CHECK_FALSE(registry.has_tool("ac4/danger-2"));
    CHECK_FALSE(registry.has_tool("ac4/danger-3"));
    CHECK_FALSE(registry.has_tool("ac4/danger-4"));
    CHECK_FALSE(registry.has_tool("ac4/layer-mismatch"));
    CHECK_FALSE(registry.has_tool(""));

    // ⑥ unregister 未知名 ⇒ no-op（不抛、集合不变、已有工具不受影响）
    REQUIRE_NOTHROW(registry.unregister_tool_function("ac4/never-registered"));
    CHECK(snapshot_names() == accepted);
    CHECK(registry.has_tool("web_search"));
}
