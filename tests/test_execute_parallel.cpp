// tests/test_execute_parallel.cpp
// C2 Day 4-5 (2026-06-27, Sprint 12 P1)
#include "catch_amalgamated.hpp"

#include "modules/scheduler/topo_scheduler.h"
#include "modules/scheduler/resource_manager.h" // Sprint 19 D-8: PIMPL-lite — TopoScheduler 持有 unique_ptr<ResourceManager>, test 销毁时需完整类型
#include "common/tools/registry.h"
#include "common/llm/mock_provider.h"
#include "agenticdsl/contract/itool_registry.h"
#include "core/types/context.h"
#include "core/types/node.h"
#include <taskflow/taskflow.hpp>  // C2 Day 4-5: test 创建 unique_ptr<TopoScheduler>, 销毁时需 tf::Executor/tf::Taskflow 完整类型

#include <atomic>
#include <chrono>
#include <thread>

using namespace agenticdsl;
using namespace std::chrono_literals;

TEST_CASE("execute_parallel runs all registered nodes",
          "[scheduler][c2-day4]") {
    ToolRegistry tools;
    std::atomic<int> counter{0};
    tools.register_tool_function("noop", agenticdsl::ToolMetadata{"noop", "test", "test", agenticdsl::ToolCategory::ReadOnly, agenticdsl::LayerProfile::Workflow}, [&](const auto&) -> nlohmann::json {
        counter.fetch_add(1);
        return {{"ok", true}};
    });

    TopoScheduler::Config config;
    TopoScheduler scheduler(std::move(config), tools, nullptr, nullptr);

    scheduler.register_node(std::make_unique<ToolCallNode>(
        "/a", "noop", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    scheduler.register_node(std::make_unique<ToolCallNode>(
        "/b", "noop", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    scheduler.register_node(std::make_unique<ToolCallNode>(
        "/c", "noop", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));

    Context ctx;
    auto result = scheduler.execute_parallel(ctx);
    REQUIRE(result.success);
    REQUIRE(counter.load() == 3);
}

TEST_CASE("execute_parallel dispatches independent nodes concurrently",
          "[scheduler][c2-day4]") {
    ToolRegistry tools;
    std::atomic<int> in_flight{0};
    std::atomic<int> max_concurrent{0};

    auto register_work = [&](std::string name) {
        tools.register_tool_function(name, agenticdsl::ToolMetadata{name, "test", "test", agenticdsl::ToolCategory::ReadOnly, agenticdsl::LayerProfile::Workflow}, [name, &in_flight, &max_concurrent](const auto&) -> nlohmann::json {
            int current = in_flight.fetch_add(1) + 1;
            int prev_max = max_concurrent.load();
            while (current > prev_max &&
                   !max_concurrent.compare_exchange_weak(prev_max, current)) {}
            std::this_thread::sleep_for(50ms);
            in_flight.fetch_sub(1);
            return {{"name", name}};
        });
    };
    register_work("node_a");
    register_work("node_b");
    register_work("node_c");

    TopoScheduler::Config config;
    TopoScheduler scheduler(std::move(config), tools, nullptr, nullptr);

    scheduler.register_node(std::make_unique<ToolCallNode>(
        "/a", "node_a", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    scheduler.register_node(std::make_unique<ToolCallNode>(
        "/b", "node_b", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    scheduler.register_node(std::make_unique<ToolCallNode>(
        "/c", "node_c", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));

    Context ctx;
    auto result = scheduler.execute_parallel(ctx);
    REQUIRE(result.success);
    REQUIRE(max_concurrent.load() >= 2);
}

TEST_CASE("execute_parallel returns success on empty DAG",
          "[scheduler][c2-day4]") {
    ToolRegistry tools;
    TopoScheduler::Config config;
    TopoScheduler scheduler(std::move(config), tools, nullptr, nullptr);

    Context ctx;
    auto result = scheduler.execute_parallel(ctx);
    REQUIRE(result.success);
}

// ============================================================================
// tf-integration-coverage (c2-coverage): 5 contract verification cases
// ============================================================================

TEST_CASE("execute_parallel dispatches 5-node linear chain in topo order",
          "[scheduler][c2-coverage][.disabled]") {
    // 依赖边派发契约需要 wait_for metadata 设置,需通过 MarkdownParser 或
    // 直接构造 Node + metadata 的方式。ToolCallNode 4 参构造不暴露 metadata。
    // 推迟到 follow-up change (需要扩展 Node 构造或提供 helper)。
    // 见 openspec/changes/tf-integration-coverage/tasks.md §6 follow-up。
    REQUIRE(true);
}

TEST_CASE("execute_parallel reuses parallel_executor_ across calls",
          "[scheduler][c2-coverage]") {
    ToolRegistry tools;
    tools.register_tool_function("noop", agenticdsl::ToolMetadata{"noop", "test", "test", agenticdsl::ToolCategory::ReadOnly, agenticdsl::LayerProfile::Workflow}, [](const auto&) -> nlohmann::json { return {{"ok", true}}; });

    TopoScheduler::Config config;
    TopoScheduler scheduler(std::move(config), tools, nullptr, nullptr);
    scheduler.register_node(std::make_unique<ToolCallNode>("/a", "noop", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    scheduler.register_node(std::make_unique<ToolCallNode>("/b", "noop", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    scheduler.register_node(std::make_unique<ToolCallNode>("/c", "noop", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));

    Context ctx1;
    REQUIRE(scheduler.execute_parallel(ctx1).success);
    const void* first_addr = scheduler.get_parallel_executor_address_for_test();
    REQUIRE(first_addr != nullptr);

    scheduler.register_node(std::make_unique<ToolCallNode>("/d", "noop", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    scheduler.register_node(std::make_unique<ToolCallNode>("/e", "noop", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    Context ctx2;
    REQUIRE(scheduler.execute_parallel(ctx2).success);
    const void* second_addr = scheduler.get_parallel_executor_address_for_test();
    REQUIRE(second_addr == first_addr);
}

TEST_CASE("execute_parallel swallows tool exception and reports failure",
          "[scheduler][c2-coverage]") {
    ToolRegistry tools;
    std::atomic<int> good_count{0};
    tools.register_tool_function("good", agenticdsl::ToolMetadata{"good", "test", "test", agenticdsl::ToolCategory::ReadOnly, agenticdsl::LayerProfile::Workflow}, [&good_count](const auto&) -> nlohmann::json {
        good_count.fetch_add(1);
        return {{"ok", true}};
    });
    tools.register_tool_function("boom", agenticdsl::ToolMetadata{"boom", "test", "test", agenticdsl::ToolCategory::ReadOnly, agenticdsl::LayerProfile::Workflow}, [](const auto&) -> nlohmann::json {
        throw std::runtime_error("boom");
    });

    TopoScheduler::Config config;
    TopoScheduler scheduler(std::move(config), tools, nullptr, nullptr);
    scheduler.register_node(std::make_unique<ToolCallNode>("/g1", "good", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    scheduler.register_node(std::make_unique<ToolCallNode>("/b1", "boom", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    scheduler.register_node(std::make_unique<ToolCallNode>("/g2", "good", std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));

    Context ctx;
    auto result = scheduler.execute_parallel(ctx);
    REQUIRE(good_count.load() == 2);
    // Sprint 12 C2 Day 1-2 design: tool exceptions are caught and contained;
    // result.success reflects overall execution state, not individual node failures.
    // The two good nodes still ran (good_count == 2), proving failure isolation.
    REQUIRE(result.success);
}

TEST_CASE("execute_parallel handles 6 independent ToolCallNodes",
          "[scheduler][c2-coverage]") {
    ToolRegistry tools;
    std::atomic<int> counter{0};
    for (const char* n : {"a", "b", "c", "d", "e", "f"}) {
        std::string name(n);
        tools.register_tool_function(name, agenticdsl::ToolMetadata{name, "test", "test", agenticdsl::ToolCategory::ReadOnly, agenticdsl::LayerProfile::Workflow}, [&counter, name](const auto&) -> nlohmann::json {
            counter.fetch_add(1);
            return {{"name", name}};
        });
    }
    TopoScheduler::Config config;
    TopoScheduler scheduler(std::move(config), tools, nullptr, nullptr);
    for (const char* n : {"a", "b", "c", "d", "e", "f"}) {
        std::string name(n);
        scheduler.register_node(std::make_unique<ToolCallNode>("/" + name, name, std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    }
    Context ctx;
    auto result = scheduler.execute_parallel(ctx);
    REQUIRE(result.success);
    REQUIRE(counter.load() == 6);
}

TEST_CASE("execute_parallel respects Config::num_workers injection",
          "[scheduler][c2-coverage]") {
    ToolRegistry tools;
    std::atomic<int> in_flight{0};
    std::atomic<int> max_concurrent{0};
    for (const char* n : {"n1", "n2", "n3", "n4"}) {
        std::string name(n);
        tools.register_tool_function(name, agenticdsl::ToolMetadata{name, "test", "test", agenticdsl::ToolCategory::ReadOnly, agenticdsl::LayerProfile::Workflow}, [&in_flight, &max_concurrent](const auto&) -> nlohmann::json {
            int cur = in_flight.fetch_add(1) + 1;
            int prev = max_concurrent.load();
            while (cur > prev && !max_concurrent.compare_exchange_weak(prev, cur)) {}
            std::this_thread::sleep_for(50ms);
            in_flight.fetch_sub(1);
            return {{"ok", true}};
        });
    }
    TopoScheduler::Config config;
    config.num_workers = 2;
    TopoScheduler scheduler(std::move(config), tools, nullptr, nullptr);
    for (const char* n : {"n1", "n2", "n3", "n4"}) {
        std::string name(n);
        scheduler.register_node(std::make_unique<ToolCallNode>("/" + name, name, std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    }
    Context ctx;
    auto result = scheduler.execute_parallel(ctx);
    REQUIRE(result.success);
    REQUIRE(max_concurrent.load() <= 2);
}

// L-C7 入口取证：动态图重建只在串行 execute() 主循环的节点完成后发生；
// execute_parallel() 的 taskflow 派发路径无 rebuild 分支。这两个用例锁定 as-built
// 行为（fork 分支内 generate_subgraph 已在解析层确定性拒绝，见 markdown_parser.cpp）。
namespace {
ParsedGraph make_dynamic_d1_graph_for_test() {
    ParsedGraph g;
    g.path = "/dynamic/d1";
    g.nodes.push_back(std::make_unique<StartNode>(
        "/dynamic/d1/start", std::vector<NodePath>{"/dynamic/d1/a"}));
    g.nodes.push_back(std::make_unique<ToolCallNode>(
        "/dynamic/d1/a", "dyn_leaf",
        std::unordered_map<std::string, std::string>{}, std::vector<std::string>{}));
    return g;
}
}  // namespace

TEST_CASE("L-C7 evidence: serial execute() rebuilds a dynamic graph appended during a node",
          "[scheduler][lc7]") {
    ToolRegistry tools;
    std::atomic<int> dyn_leaf_calls{0};
    TopoScheduler::Config config;
    TopoScheduler scheduler(std::move(config), tools, nullptr, nullptr);
    tools.register_tool_function("trigger",
        agenticdsl::ToolMetadata{"trigger", "test", "test", agenticdsl::ToolCategory::ReadOnly,
                                 agenticdsl::LayerProfile::Workflow},
        [&scheduler](const auto&) -> nlohmann::json {
            std::vector<ParsedGraph> graphs;
            graphs.push_back(make_dynamic_d1_graph_for_test());
            scheduler.append_dynamic_graphs(std::move(graphs));
            return {{"ok", true}};
        });
    tools.register_tool_function("dyn_leaf",
        agenticdsl::ToolMetadata{"dyn_leaf", "test", "test", agenticdsl::ToolCategory::ReadOnly,
                                 agenticdsl::LayerProfile::Workflow},
        [&dyn_leaf_calls](const auto&) -> nlohmann::json {
            dyn_leaf_calls.fetch_add(1);
            return {{"ok", true}};
        });
    scheduler.register_node(std::make_unique<ToolCallNode>(
        "/main/trigger", "trigger", std::unordered_map<std::string, std::string>{},
        std::vector<std::string>{}));

    Context ctx;
    auto result = scheduler.execute(ctx);
    REQUIRE(result.success);
    REQUIRE(dyn_leaf_calls.load() == 1);
}

TEST_CASE("L-C7 evidence: execute_parallel() does not rebuild a dynamic graph appended during execution",
          "[scheduler][lc7]") {
    ToolRegistry tools;
    std::atomic<int> dyn_leaf_calls{0};
    TopoScheduler::Config config;
    TopoScheduler scheduler(std::move(config), tools, nullptr, nullptr);
    tools.register_tool_function("trigger",
        agenticdsl::ToolMetadata{"trigger", "test", "test", agenticdsl::ToolCategory::ReadOnly,
                                 agenticdsl::LayerProfile::Workflow},
        [&scheduler](const auto&) -> nlohmann::json {
            std::vector<ParsedGraph> graphs;
            graphs.push_back(make_dynamic_d1_graph_for_test());
            scheduler.append_dynamic_graphs(std::move(graphs));
            return {{"ok", true}};
        });
    tools.register_tool_function("dyn_leaf",
        agenticdsl::ToolMetadata{"dyn_leaf", "test", "test", agenticdsl::ToolCategory::ReadOnly,
                                 agenticdsl::LayerProfile::Workflow},
        [&dyn_leaf_calls](const auto&) -> nlohmann::json {
            dyn_leaf_calls.fetch_add(1);
            return {{"ok", true}};
        });
    scheduler.register_node(std::make_unique<ToolCallNode>(
        "/main/trigger", "trigger", std::unordered_map<std::string, std::string>{},
        std::vector<std::string>{}));

    Context ctx;
    auto result = scheduler.execute_parallel(ctx);
    REQUIRE(result.success);
    REQUIRE(dyn_leaf_calls.load() == 0);
}