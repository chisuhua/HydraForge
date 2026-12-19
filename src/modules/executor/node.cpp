// src/core/nodes.cpp
#include "core/types/node.h"
#include <stdexcept>
#include <memory>

namespace agenticdsl {

// ————————————————————————
// StartNode
// ————————————————————————

StartNode::StartNode(NodePath path, std::vector<NodePath> next_paths)
    : Node(std::move(path), NodeType::START, std::move(next_paths)) {}

// Sprint 20 (2026-07-01) / OpenSpec migrate-context-to-layered:
// 接受 LayeredContext 签名 (5-层结构化, ADR-0008)。
// 旧签名 execute(Context&) 通过 Node 基类默认实现桥接 (3.4)。
LayeredContext StartNode::execute(LayeredContext& ctx) {
    return ctx; // 无操作
}

std::unique_ptr<Node> StartNode::clone() const {
    auto node = std::make_unique<StartNode>(path, next);
    node->metadata = metadata;
    node->signature = signature;
    node->permissions = permissions;
    return node;
}

// ————————————————————————
// EndNode
// ————————————————————————

EndNode::EndNode(NodePath path)
    : Node(std::move(path), NodeType::END) {}

LayeredContext EndNode::execute(LayeredContext& ctx) {
    return ctx; // 无操作
}

std::unique_ptr<Node> EndNode::clone() const {
    auto node = std::make_unique<EndNode>(path);
    node->next = next;
    node->metadata = metadata;
    node->signature = signature;
    node->permissions = permissions;
    return node;
}

// ————————————————————————
// AssignNode
// ————————————————————————

AssignNode::AssignNode(NodePath path,
                       std::unordered_map<std::string, std::string> assigns,
                       std::vector<NodePath> next_paths)
    : Node(std::move(path), NodeType::ASSIGN, std::move(next_paths)),
      assign(std::move(assigns)) {}

LayeredContext AssignNode::execute(LayeredContext& ctx) {
    return ctx; // 实际逻辑在 NodeExecutor
}

std::unique_ptr<Node> AssignNode::clone() const {
    auto node = std::make_unique<AssignNode>(path, assign, next);
    node->metadata = metadata;
    node->signature = signature;
    node->permissions = permissions;
    return node;
}

// ————————————————————————
// DSLNode (v3.10)
// ————————————————————————

DSLNode::DSLNode(NodePath path,
                 std::string prompt,
                 std::string llm_tool,
                 LLMParams params,
                 std::vector<std::string> output_keys,
                 std::vector<NodePath> next_paths)
    : Node(std::move(path), NodeType::DSL_CALL, std::move(next_paths)),
      prompt_template(std::move(prompt)),
      llm_tool_name(std::move(llm_tool)),
      llm_params(std::move(params)),
      output_keys(std::move(output_keys)) {}

LayeredContext DSLNode::execute(LayeredContext& ctx) {
    return ctx; // 实际逻辑在 NodeExecutor
}

std::unique_ptr<Node> DSLNode::clone() const {
    auto node = std::make_unique<DSLNode>(path, prompt_template, llm_tool_name, llm_params, output_keys, next);
    node->metadata = metadata;
    node->signature = signature;
    node->permissions = permissions;
    return node;
}

// ToolCallNode
// ————————————————————————

ToolCallNode::ToolCallNode(NodePath path,
                           std::string tool_name,
                           std::unordered_map<std::string, std::string> arguments,
                           std::vector<std::string> output_keys,
                           std::vector<NodePath> next_paths)
    : Node(std::move(path), NodeType::TOOL_CALL, std::move(next_paths)),
      tool_name(std::move(tool_name)),
      arguments(std::move(arguments)),
      output_keys(std::move(output_keys)) {}

LayeredContext ToolCallNode::execute(LayeredContext& ctx) {
    return ctx; // 实际逻辑在 NodeExecutor
}

std::unique_ptr<Node> ToolCallNode::clone() const {
    auto node = std::make_unique<ToolCallNode>(path, tool_name, arguments, output_keys, next);
    node->metadata = metadata;
    node->signature = signature;
    node->permissions = permissions;
    return node;
}

// ————————————————————————
// ResourceNode
// ————————————————————————

ResourceNode::ResourceNode(NodePath path,
                           ResourceType type,
                           std::string uri,
                           std::string scope,
                           nlohmann::json metadata)
    : Node(std::move(path), NodeType::RESOURCE, {}, std::move(metadata)),
      resource_type(type),
      uri(std::move(uri)),
      scope(std::move(scope)) {}

LayeredContext ResourceNode::execute(LayeredContext& ctx) {
    return ctx; // 资源注册由 TopoScheduler::build_dag() 完成
}

std::unique_ptr<Node> ResourceNode::clone() const {
    auto node = std::make_unique<ResourceNode>(path, resource_type, uri, scope, metadata);
    return node;
}

// ————————————————————————
// ForkNode (v3.1)
// ————————————————————————

ForkNode::ForkNode(NodePath path, std::vector<NodePath> branch_paths, std::vector<NodePath> next_paths)
    : Node(std::move(path), NodeType::FORK, std::move(next_paths)),
      branches(std::move(branch_paths)) {}

LayeredContext ForkNode::execute(LayeredContext& ctx) {
    return ctx; // 实际逻辑在 TopoScheduler
}

std::unique_ptr<Node> ForkNode::clone() const {
    auto node = std::make_unique<ForkNode>(path, branches, next);
    node->metadata = metadata;
    node->signature = signature;
    node->permissions = permissions;
    return node;
}

// ————————————————————————
// JoinNode (v3.1)
// ————————————————————————

JoinNode::JoinNode(NodePath path, std::vector<NodePath> deps, std::string strategy, std::vector<NodePath> next_paths)
    : Node(std::move(path), NodeType::JOIN, std::move(next_paths)),
      wait_for(std::move(deps)),
      merge_strategy(std::move(strategy)) {}

LayeredContext JoinNode::execute(LayeredContext& ctx) {
    return ctx; // 实际逻辑 in TopoScheduler
}

std::unique_ptr<Node> JoinNode::clone() const {
    auto node = std::make_unique<JoinNode>(path, wait_for, merge_strategy, next);
    node->metadata = metadata;
    node->signature = signature;
    node->permissions = permissions;
    return node;
}

// ————————————————————————
// GenerateSubgraphNode (v3.1)
// ————————————————————————

GenerateSubgraphNode::GenerateSubgraphNode(NodePath path, std::string prompt, std::vector<std::string> output_keys, std::vector<NodePath> next_paths)
    : Node(std::move(path), NodeType::GENERATE_SUBGRAPH, std::move(next_paths)),
      prompt_template(std::move(prompt)),
      output_keys(std::move(output_keys)) {}

LayeredContext GenerateSubgraphNode::execute(LayeredContext& ctx) {
    return ctx; // 实际逻辑 in NodeExecutor
}

std::unique_ptr<Node> GenerateSubgraphNode::clone() const {
    auto node = std::make_unique<GenerateSubgraphNode>(path, prompt_template, output_keys, next);
    node->metadata = metadata;
    node->signature = signature;
    node->permissions = permissions;
    node->signature_validation = signature_validation;
    node->on_signature_violation = on_signature_violation;
    node->on_invalid = on_invalid;
    return node;
}

// ————————————————————————
// AssertNode (v3.1)
// ————————————————————————

AssertNode::AssertNode(NodePath path, std::string condition, std::optional<NodePath> on_fail, std::vector<NodePath> next_paths)
    : Node(std::move(path), NodeType::ASSERT, std::move(next_paths)),
      condition(std::move(condition)),
      on_failure(std::move(on_fail)) {}

LayeredContext AssertNode::execute(LayeredContext& ctx) {
    return ctx; // 实际逻辑 in NodeExecutor
}

std::unique_ptr<Node> AssertNode::clone() const {
    auto node = std::make_unique<AssertNode>(path, condition, on_failure, next);
    node->metadata = metadata;
    node->signature = signature;
    node->permissions = permissions;
    return node;
}

} // namespace agenticdsl
