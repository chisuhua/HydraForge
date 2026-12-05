// src/common/mcp/mcp_registry.cpp
// 功能描述：MCP 工具进宿主注册表的实现（映射 / 收紧 / 注册 / 撤销 / 结果与参数往返）。
// 作者：Phase 4.1 T4.3–T4.5 + T5.1–T5.3 的落点
// 最后修改日期：2026-12-05
#include "common/mcp/mcp_registry.h"

#include "common/log/log.h"
#include "common/mcp/mcp_tool_naming.h"

namespace agenticdsl {
namespace mcp {
namespace {

/// 只有当该名字**确实**是本 server 上一轮注册的 MCP 工具时才注销
/// ⇒ 绝不因为一次工具集变动就误删宿主自有工具。
void unregister_if_ours(IToolRegistry& registry, const std::string& name,
                        const std::string& server) {
  if (!name_belongs_to_server(name, server)) return;
  if (registry.has_tool(name)) {
    registry.unregister_tool_function(name);
  }
}

/// 读一个布尔注解。**缺失或类型不符都按「没给」处理**（⇒ 落回收紧的默认），
/// 因为把坏注解当 false 等于让 server 用一个畸形字段放松安全默认。
bool bool_hint(const nlohmann::json& annotations, const char* key,
               std::vector<std::string>& notes, bool& out) {
  if (!annotations.is_object() || !annotations.contains(key)) return false;
  const nlohmann::json& value = annotations.at(key);
  if (!value.is_boolean()) {
    notes.push_back(std::string(key) + " is not a boolean; treated as absent (fail-closed)");
    return false;
  }
  out = value.get<bool>();
  return true;
}

}  // namespace

McpAnnotationFlags annotations_from_json(const nlohmann::json& annotations) {
  McpAnnotationFlags flags;
  if (!annotations.is_object()) {
    // 完全没有注解（或形态不对）⇒ 全部按最紧的默认。
    flags.read_only = false;
    flags.destructive = true;
    flags.idempotent = false;
    flags.open_world = true;
    if (!annotations.is_null()) {
      flags.notes.push_back("annotations is not an object; all hints treated as absent");
    }
    return flags;
  }

  // readOnlyHint：规范默认 false ⇒ 与本仓一致，缺 ⇒ false。
  bool_hint(annotations, "readOnlyHint", flags.notes, flags.read_only);
  // destructiveHint：规范默认 **true**，本仓默认 false ⇒ 必须翻转（缺 ⇒ true）。
  bool_hint(annotations, "destructiveHint", flags.notes, flags.destructive);
  // idempotentHint：规范默认 false ⇒ 一致。
  bool_hint(annotations, "idempotentHint", flags.notes, flags.idempotent);
  // openWorldHint：规范默认 **true**，本仓默认 false ⇒ 必须翻转（缺 ⇒ true）。
  bool_hint(annotations, "openWorldHint", flags.notes, flags.open_world);

  // 规则 2：注解**只能让审批更严**，不能更松。
  // readOnlyHint=true 且 destructiveHint=false 是本仓「只读、免审批」的自然组合，
  // 但本期**不做可信 server 标记**（proposal out of scope）⇒
  // 只读性只记在 `read_only` 标志上，**不**改 exposure、**不**改 category。
  return flags;
}

ToolMetadata build_mcp_tool_metadata(const McpServerConfig& config, const McpToolDef& tool,
                                    const std::string& assigned_name) {
  ToolMetadata meta;
  meta.name = assigned_name;
  // design D4.2：`title` 优先，缺失时用 `description`。
  // ⚠️ 这是**照设计实现**的取舍：title 是给人看的短名，有 title 的 server 因此
  //   不会把长 description 下发给模型。已在 tasks.md T4.3 登记为待作者裁决的可疑点。
  meta.description = !tool.title.empty() ? tool.title : tool.description;
  if (meta.description.empty()) {
    // 声明集里 `(no description)` 是兜底；这里留空让 tool_declarations 走它自己的文案。
    meta.description.clear();
  }
  meta.domain = "mcp:" + config.name;
  // 恒 Network：外部 API 调用。**不**因为 readOnlyHint 就降成 ReadOnly
  // （那会放松 layer 门禁，见头文件）。
  meta.category = ToolCategory::Network;
  meta.min_layer = LayerProfile::Workflow;

  // approval：三模式默认「plan/agent 要审批、yolo 不要」+ 外部工具**强制审批底线**。
  // ⚠️ 这张表**不是** fail-closed 的凭证（见头文件 8b）：真正的门是 exposure。
  // 留它的意义是让不经过 Coordinator 的旧路径也能看到「该工具需要审批」的意图。
  meta.approval = ApprovalPolicy{true, true, false, true};

  meta.timeout_ms = config.timeout_ms;

  // === 硬约束 8b + 8c：exposure 只允许 model_only / hidden ===
  if (config.exposure != ToolExposure::kModelOnly && config.exposure != ToolExposure::kHidden) {
    // config 加载期已拦（mcp_types.cpp）；走到这里说明有人绕过加载器直接构造 ⇒ 兜底收紧，
    // **不**沿用越界值（沿用就等于把外部工具挂在免审批档上）。
    LOG_WARN("[mcp] server \"" << config.name << "\" exposure "
                              << exposure_to_string(config.exposure)
                              << " is not permitted for MCP tools; forcing model_only");
    meta.exposure = ToolExposure::kModelOnly;
  } else {
    meta.exposure = config.exposure;
  }

  // === D4.2 schema ===
  if (tool.input_schema.is_object()) {
    meta.input_schema = tool.input_schema;  // ⇒ 宿主的参数校验生效
  } else if (!tool.input_schema.is_null()) {
    LOG_WARN("[mcp] tool " << tool.name << " inputSchema is not an object; registering without "
                           "schema (calls will skip schema validation)");
  } else {
    LOG_WARN("[mcp] tool " << tool.name << " declares no inputSchema (spec requires one); "
                           "registering degraded without schema");
  }
  if (tool.output_schema.is_object()) meta.output_schema = tool.output_schema;

  // === D4.4 注解（只收紧）===
  const McpAnnotationFlags hints = annotations_from_json(tool.annotations);
  meta.read_only = hints.read_only;
  meta.destructive = hints.destructive;
  meta.idempotent = hints.idempotent;
  meta.open_world = hints.open_world;
  for (const auto& note : hints.notes) {
    LOG_WARN("[mcp] tool " << tool.name << " annotation note: " << note);
  }
  return meta;
}

nlohmann::json restore_arguments(const std::unordered_map<std::string, std::string>& args) {
  // 宿主传进来的值全是字符串（`call_tool_json` 会把非字符串 `.dump()`，
  // itool_registry.h:98-106 的 type-loss 警告）⇒ 逐值还原，
  // 否则整数/布尔/数组到 server 端都成了带引号的字符串（硬约束 9）。
  nlohmann::json out = nlohmann::json::object();
  for (const auto& [key, value] : args) {
    nlohmann::json parsed = nlohmann::json::parse(value, nullptr, /*allow_exceptions=*/false);
    if (parsed.is_discarded()) {
      out[key] = value;  // 不是 JSON ⇒ 按**原字符串**送出（不猜、不丢）
      continue;
    }
    // ⚠️ 规范文本（D6 / 硬约束 9）就是「逐值 parse，失败按原字符串」⇒ 这里照做，
    // 不额外加「重新序列化必须等价」的收紧：`map<string,string>` 已经把类型信息丢了，
    // `"42"` 到底是整数还是两位字符串，**在这层无法判定**。
    // 想判对只能拿 `inputSchema.properties[key].type` 来定 —— 那是后续项，
    // 已登记在 tasks.md 的「已知边界」。
    out[key] = std::move(parsed);
  }
  return out;
}

McpContentExtraction extract_call_content(const nlohmann::json& call_result) {
  McpContentExtraction out;
  if (!call_result.is_object()) {
    out.warnings.push_back("tools/call result is not an object");
    return out;
  }
  if (call_result.contains("content") && call_result["content"].is_array()) {
    for (const auto& block : call_result["content"]) {
      const std::string type = block.is_object() ? block.value("type", std::string{}) : std::string{};
      if (type == "text" && block.contains("text") && block["text"].is_string()) {
        if (!out.text.empty()) out.text += "\n";
        out.text += block["text"].get<std::string>();
        continue;
      }
      // 非文本块（image/audio/resource_link/resource）⇒ 本期降级：忽略 + WARN（硬约束 10）。
      ++out.ignored_blocks;
      const std::string note = "ignored non-text content block (type=" +
                               (type.empty() ? std::string("<missing>") : type) +
                               "); this phase only surfaces text";
      out.warnings.push_back(note);
      LOG_WARN("[mcp] " << note);
    }
  }
  if (call_result.contains("structuredContent") && !call_result["structuredContent"].is_null()) {
    // 以 JSON 字符串附在尾部（D6）：模型看得见，且不需要额外的信封字段。
    if (!out.text.empty()) out.text += "\n";
    out.text += call_result["structuredContent"].dump();
  }
  return out;
}

McpRegistrationResult register_server_tools(IToolRegistry& registry,
                                           const McpServerConfig& config,
                                           const std::vector<McpToolDef>& tools,
                                           const McpRegistrationResult& previously,
                                           McpRequestFn request) {
  McpRegistrationResult result;
  // server 自报名越界诊断（规范 SHOULD 1–128）：不致命，但必须**可断言**。
  for (const auto& tool : tools) {
    if (tool.name.size() > kSpecRecommendedNameLength) {
      result.notes.push_back("server tool name is " + std::to_string(tool.name.size()) +
                             " chars, above the spec's recommended " +
                             std::to_string(kSpecRecommendedNameLength) + ": " +
                             tool.name.substr(0, 40) + "...");
      LOG_WARN("[mcp] server \"" << config.name << "\": " << result.notes.back());
    }
  }

  std::vector<std::string> remote_names;
  remote_names.reserve(tools.size());
  for (const auto& tool : tools) remote_names.push_back(tool.name);

  // 宿主已占用的名字（**含**本 server 上一轮的名字 —— 那批要走「更新」而不是「冲突」，
  // 所以从 taken 里排除掉自己上一轮的注册名）。
  std::vector<std::string> taken;
  for (const auto& existing : registry.list_tools()) {
    if (previously.remote_by_registered.count(existing) > 0) continue;
    taken.push_back(existing);
  }

  const std::vector<McpAssignedName> assigned =
      assign_tool_names(config.name, remote_names, taken);

  std::map<std::string, std::string> claimed;  // 本轮注册名 → 原始名
  for (std::size_t i = 0; i < tools.size(); ++i) {
    const McpToolDef& tool = tools[i];
    const McpAssignedName& name = assigned[i];
    if (!name.error.empty()) {
      result.failed.emplace_back(tool.name, name.error);
      continue;
    }
    if (!request) {
      result.failed.emplace_back(tool.name, "no tools/call channel supplied");
      continue;
    }

    // 「更新」= 先注销自己上一轮注册的同名，再注册新的 handler。
    // `ToolRegistry::register_tool_function` 对重名是**抛异常**的（registry.cpp 的
    // already registered），而 §三 5 要求重握手后能重新注册 —— 不做这一步就会
    // 在第二次刷新时直接抛到装配层。只对「确实是我们上一轮注册的名字」这么做，
    // 宿主工具走上面的 conflict 分支，绝不 unregister。
    if (previously.remote_by_registered.count(name.name) > 0 &&
        name_belongs_to_server(name.name, config.name) && registry.has_tool(name.name)) {
      registry.unregister_tool_function(name.name);
    }

    const ToolMetadata meta = build_mcp_tool_metadata(config, tool, name.name);
    const std::string remote = tool.name;
    const std::int64_t timeout_ms = config.timeout_ms;
    McpRequestFn invoker = request;

    // 参数还原在 handler 里做（硬约束 9）；结果转换见 extract_call_content（硬约束 10/11）。
    registry.register_tool_function(
        name.name, meta,
        [invoker, remote, timeout_ms](
            const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
          nlohmann::json params;
          params["name"] = remote;
          params["arguments"] = restore_arguments(args);

          auto call = invoker("tools/call", params, timeout_ms);
          if (!call.has_value()) {
            // 协议级错误（硬约束 11）：可读原因。`{"error": ...}` 是本仓约定的失败信封
            // （`tool_coordinator.cpp:745-749` 会翻成 ToolResult::error）。
            return nlohmann::json{{"error", "mcp tools/call failed: " + call.error()}};
          }
          const nlohmann::json& payload = *call;
          McpContentExtraction extracted = extract_call_content(payload);

          if (payload.is_object() && payload.value("isError", false)) {
            // 工具执行错误：**保留原文**给模型自纠，且不升级成协议级错误（硬约束 11）。
            std::string text = extracted.text;
            if (text.empty()) text = "MCP tool reported an error without any text content";
            return nlohmann::json{{"error", text}};
          }
          if (extracted.text.empty()) {
            return nlohmann::json{{"content", std::string("(empty result)")}};
          }
          return nlohmann::json{{"content", extracted.text}};
        });

    result.registered.push_back(name.name);
    result.remote_by_registered[name.name] = remote;
    claimed[name.name] = remote;
  }

  // 撤销失效名：上一轮注册、本轮不再出现的 ⇒ 注销（重握手后工具集可能变，§三 5）。
  for (const auto& [registered_name, remote_tool] : previously.remote_by_registered) {
    if (claimed.count(registered_name) > 0) continue;
    unregister_if_ours(registry, registered_name, config.name);
    result.unregistered.push_back(registered_name);
  }
  return result;
}

}  // namespace mcp
}  // namespace agenticdsl
