# pdk-chat-demo-v1-buildable Specification

## Purpose
TBD - created by archiving change 2026-07-17-pdk-chat-demo-buildable. Update Purpose after archive.
## Requirements
### Requirement: Plugin Entry Files Compile with Existing APIs

All 6 PDK plugin `pdk_entry.cpp` files MUST compile using HydraForge's already-shipped APIs (Phase 0/1/2/3) and MUST NOT reference unimplemented interfaces from ADR-0052~0065.

#### Scenario: PluginInfo uses correct POD struct in hydraforge namespace

- **WHEN** compiler processes `pdk_entry.cpp` in any of the 6 plugins
- **THEN** `pdk_plugin_info` MUST use type `hydraforge::PluginInfo` (not `agenticdsl::PluginInfo`)
- **AND** initialization MUST use POD aggregate form with all fields: `abi_version`, `name[64]`, `major_version/minor_version/patch_version`, `description[256]`, `capabilities[512]`, `dependencies[256]`
- **AND** MUST NOT use C++20 designated initializers (`.foo = bar`)

#### Scenario: register_tool_function uses correct handler signature

- **WHEN** `pdk_register_tools(IToolRegistry&)` registers tools
- **THEN** handler lambda MUST have signature `std::function<nlohmann::json(const std::unordered_map<std::string, std::string>&)>`
- **AND** MUST NOT use `std::function<nlohmann::json(const nlohmann::json&)>` signature
- **AND** handler internal MUST extract parameters from `std::unordered_map` entries

#### Scenario: ToolCategory uses only existing enum values

- **WHEN** `ToolMetadata` is constructed
- **THEN** `.category` MUST be one of: `ReadOnly`, `WriteFile`, `Execute`, `Network`, `StateModify`
- **AND** MUST NOT use `Register` or `Destructive` (do not exist)

#### Scenario: ApprovalPolicy uses correct struct fields

- **WHEN** `ToolMetadata` is constructed
- **THEN** `.approval` field name MUST be used (not `.approval_policy`)
- **AND** `ApprovalPolicy` struct MUST use fields: `requires_approval_in_plan`, `requires_approval_in_agent`, `requires_approval_in_yolo`, `force_approval_always`
- **AND** MUST NOT use `auto_approve`, `require_approval`, or `agent_only` (do not exist)

#### Scenario: No AgentDescriptor or pdk_register_agent references

- **WHEN** compiler processes `pdk_entry.cpp` in any plugin
- **THEN** MUST NOT contain `#include <agenticdsl/pdk/agent_descriptor.h>`
- **AND** MUST NOT contain symbols `AgentDescriptor`, `AgentForm`, or `pdk_register_agent`
- **AND** compile MUST succeed with zero errors

#### Scenario: Include paths use correct locations

- **WHEN** `#include` directives are processed
- **THEN** `plugin_info.h` MUST be included via `agenticdsl/plugin/plugin_info.h`
- **AND** `itool_registry.h` MUST be included via `agenticdsl/contract/itool_registry.h`
- **AND** MUST NOT include `agenticdsl/pdk/agent_descriptor.h`

### Requirement: main.cpp Compiles with Existing PluginLoader and Core APIs

`main.cpp` MUST compile using the correct PluginLoader API (`hydraforge` namespace, `load_so(path, registry)` with IToolRegistry parameter) and BudgetController API.

#### Scenario: PluginLoader uses correct namespace and API signature

- **WHEN** `main.cpp` uses PluginLoader
- **THEN** type MUST be `hydraforge::PluginLoader` (not `agenticdsl::PluginLoader`)
- **AND** `load_so(path, IToolRegistry&)` MUST pass registry reference as second argument
- **AND** `unload_plugin(name)` MUST be used for per-plugin unload (not `unload_all()`)
- **AND** include path MUST be `agenticdsl/plugin/plugin_loader.h`

#### Scenario: BudgetController uses correct constructor

- **WHEN** `main.cpp` creates BudgetController
- **THEN** constructor MUST accept `std::optional<ExecutionBudget>` (not `double`)
- **AND** budget limit MUST be set via `ExecutionBudget` struct fields

#### Scenario: Include paths for bus and contract headers are correct

- **WHEN** `#include` directives in `main.cpp` are processed
- **THEN** `iinteraction_bus.h` MUST be included via `agenticdsl/contract/iinteraction_bus.h`
- **AND** `inmemory_bus.h` MUST be included via `agenticdsl/contract/inmemory_bus.h`
- **AND** MUST NOT include `agenticdsl/pdk/agent_descriptor.h`

### Requirement: chat_session.cpp Adapts to Existing IToolRegistry and IInteractionBus Signatures

`ChatSession::chat()` MUST adapt to the existing `call_tool(name, unordered_map<string,string>)` and `emit(topic, ToolResult)` signatures.

#### Scenario: call_tool uses unordered_map<string,string> args

- **WHEN** `ChatSession::chat()` calls `registry->call_tool("loop/run", args)`
- **THEN** `args` type MUST be `std::unordered_map<std::string, std::string>`
- **AND** complex JSON parameters (e.g., `history` array, `tools` array) MUST be serialized to string values in the map
- **AND** compile succeeds

#### Scenario: IInteractionBus::emit uses ToolResult payload

- **WHEN** `ChatSession::chat()` calls `bus->emit(topic, payload)`
- **THEN** `payload` type MUST be `ToolResult` (not `nlohmann::json`)
- **AND** event data MUST be placed in `ToolResult::meta` field

### Requirement: event_handler.cpp Adapts to Existing IInteractionBus Subscribe Signature

`EventHandler` MUST adapt to the `subscribe(topic, function<void(const ToolResult&)>)` callback signature.

#### Scenario: subscribe callback uses ToolResult type

- **WHEN** `EventHandler` constructor calls `bus->subscribe(topic, callback)`
- **THEN** callback signature MUST be `std::function<void(const ToolResult&)>`
- **AND** MUST NOT be `std::function<void(const nlohmann::json&)>`
- **AND** `EventHandler::Impl::print_event` MUST extract data from `ToolResult::meta`

### Requirement: Tests Compile and Pass

Test files MUST implement the correct `IInteractionBus` interface (MockBus) and all test cases MUST pass.

#### Scenario: MockBus implements correct IInteractionBus interface

- **WHEN** `test_e2e_mock.cpp` defines MockBus
- **THEN** MUST override `emit(string, const ToolResult&)`
- **AND** MUST override `emit(string, const string&)` 
- **AND** `subscribe(string, function<void(const ToolResult&)>)` MUST return `size_t`
- **AND** `unsubscribe(size_t)` MUST be overridden
- **AND** test code MUST use `ToolResult{.ok=true, .meta=json}` for event payloads

#### Scenario: Single CATCH_CONFIG_MAIN per test executable

- **WHEN** test executables are linked
- **THEN** each executable MUST have exactly one translation unit with `#define CATCH_CONFIG_MAIN`
- **AND** linker MUST report zero duplicate symbol errors

### Requirement: CMake Configuration Succeeds

Demo and plugin CMakeLists.txt MUST be correctly configured with no project() conflicts, and test targets MUST link to the correct OBJECT library.

#### Scenario: No standalone project() call in subdirectory

- **WHEN** root `CMakeLists.txt` processes `add_subdirectory(examples/pdk_chat_demo)`
- **THEN** `examples/pdk_chat_demo/CMakeLists.txt` MUST NOT contain `project()` call
- **AND** cmake configure MUST succeed

#### Scenario: Tests link to correct OBJECT library

- **WHEN** `tests/CMakeLists.txt` links test executables
- **THEN** MUST link to `pdk_chat_demo_obj` OBJECT library (not non-existent `pdk_chat_demo_lib`)
- **AND** cmake configure MUST succeed

### Requirement: ctest Passes All Mock-Mode Tests

All mock-mode tests MUST pass when run via `ctest`.

#### Scenario: test_chat_session passes all 4 cases

- **WHEN** `ctest -R test_chat_session` is run
- **THEN** `ChatConfig::from_json parses valid config` MUST PASS
- **AND** `ChatConfig::validate rejects bad config` MUST PASS
- **AND** `ChatConfig::override_provider switches to mock` MUST PASS
- **AND** `ChatResult has success flag` MUST PASS

#### Scenario: test_e2e_mock passes all cases

- **WHEN** `ctest -R test_e2e_mock` is run
- **THEN** `EventHandler subscribes to expected topics` MUST PASS
- **AND** `Mock mode -- end-to-end flow` MUST PASS (at least 10 events, all 9 required topics found)

### Requirement: Zero Regression on Existing Tests

HydraForge core files MUST NOT be modified, and all existing tests MUST remain passing.

#### Scenario: All pre-existing ctest cases remain passing

- **WHEN** full `ctest` is run
- **THEN** all tests that passed before this change MUST still pass
- **AND** zero regression failures

