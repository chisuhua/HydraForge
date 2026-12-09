# hydraforge-itoolregistry-json-args Specification

## Purpose
TBD - created by archiving change 2026-07-17-hydraforge-itoolregistry-json-args. Update Purpose after archive.
## Requirements
### Requirement: call_tool_json Non-Virtual Convenience Method

The system MUST provide a `call_tool_json(const std::string& name, const nlohmann::json& args)` method on `IToolRegistry` that accepts complex JSON arguments. This method MUST NOT be a pure virtual function; it MUST have a default inline implementation that converts `nlohmann::json` args to `std::unordered_map<std::string, std::string>` and delegates to the existing `call_tool(name, unordered_map)` virtual function.

#### Scenario: Flat string arguments are passed through directly

- **WHEN** `call_tool_json("calculate", {{"a", "5"}, {"b", "3"}, {"op", "+"}})` is called
- **THEN** the method MUST convert args to `unordered_map{{"a","5"},{"b","3"},{"op","+"}}` and call `call_tool("calculate", map)`
- **AND** the returned result MUST match the result from calling `call_tool("calculate", map)` directly

#### Scenario: Non-string values are serialized to JSON strings

- **WHEN** `call_tool_json("loop/run", {{"prompt", "hello"}, {"max_steps", 50}, {"tools", {"fs/read", "shell/exec"}}})` is called
- **THEN** string values MUST be passed as-is
- **AND** numeric values MUST be converted via `.dump()` (e.g., `50` → `"50"`)
- **AND** array values MUST be serialized via `.dump()` (e.g., `["fs/read","shell/exec"]` → `"[\"fs/read\",\"shell/exec\"]"`)
- **AND** object values MUST be serialized via `.dump()`

#### Scenario: Method is non-virtual with default implementation

- **WHEN** a subclass of `IToolRegistry` does not override `call_tool_json`
- **THEN** the default implementation MUST be invoked
- **AND** the subclass MUST NOT be required to provide an explicit override
- **AND** existing subclasses (`ToolRegistry`, `SecureToolRegistry`) MUST compile without modification

### Requirement: register_tool_function_json Non-Virtual Convenience Method

The system MUST provide a `register_tool_function_json(std::string name, ToolMetadata meta, ToolFuncJson fn)` method on `IToolRegistry` that accepts a JSON-native handler function. This method MUST NOT be a pure virtual function; it MUST have a default inline implementation that wraps the `ToolFuncJson` handler as a `ToolFunc` handler and delegates to the existing `register_tool_function(name, meta, ToolFunc)` virtual function.

#### Scenario: JSON handler receives map args as JSON object

- **WHEN** `register_tool_function_json("my_tool", meta, [](const nlohmann::json& args) { return args; })` is called
- **THEN** the default implementation MUST create a `ToolFunc` wrapper that converts `unordered_map<string,string>` args to `nlohmann::json`
- **AND** each key-value pair from the map MUST become a key-value pair in the JSON object with string values
- **AND** the wrapped handler MUST be registered via `register_tool_function(name, meta, wrapper)`

#### Scenario: Method is non-virtual with default implementation

- **WHEN** a subclass of `IToolRegistry` does not override `register_tool_function_json`
- **THEN** the default implementation MUST be invoked
- **AND** the subclass MUST NOT be required to provide an explicit override
- **AND** existing subclasses MUST compile without modification

### Requirement: ToolFuncJson Type Alias

The system MUST define a `ToolFuncJson` type alias in `IToolRegistry` with the signature `std::function<nlohmann::json(const nlohmann::json&)>`.

#### Scenario: ToolFuncJson is usable alongside existing ToolFunc

- **WHEN** code uses `IToolRegistry::ToolFuncJson` type
- **THEN** it MUST be equivalent to `std::function<nlohmann::json(const nlohmann::json&)>`
- **AND** it MUST coexist with the existing `IToolRegistry::ToolFunc` type alias without conflict

### Requirement: Existing Virtual Functions Unchanged

The 9 existing pure virtual functions on `IToolRegistry` MUST remain unchanged in signature. No existing code SHALL be broken by this change.

#### Scenario: All existing call_tool call sites compile unchanged

- **WHEN** any existing code calls `registry->call_tool(name, unordered_map<string,string>{...})`
- **THEN** the call MUST compile and behave identically to before the change
- **AND** no existing test MUST break

#### Scenario: All existing register_tool_function call sites compile unchanged

- **WHEN** any existing plugin calls `registry.register_tool_function(name, meta, ToolFunc{...})`
- **THEN** the call MUST compile and behave identically to before the change
- **AND** all 15 existing plugin `pdk_entry.cpp` files MUST compile without modification

### Requirement: Zero Regression on Full Test Suite

The full ctest suite MUST pass with zero regressions after this change.

#### Scenario: Full ctest suite passes

- **WHEN** `ctest --output-on-failure` is run
- **THEN** all 72+ pre-existing tests MUST pass
- **AND** the 6 new `test_itoolregistry_json_args` test cases MUST pass
- **AND** total test count MUST increase by 6

