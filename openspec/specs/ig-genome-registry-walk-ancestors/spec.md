# ig-genome-registry-walk-ancestors Specification

## Purpose
TBD - created by archiving change 2026-09-20-ig-genome-registry-walk-ancestors. Update Purpose after archive.
## Requirements
### Requirement: ig-genome-registry-walk-ancestors-extension
`IGenomeRegistry` MUST be extended from 5 to 6 public methods, adding `walk_ancestors(name, from_version, to_version=nullopt)` returning `Result<LineageWalk, GenomeError>`. Per ADR-0088 D9 + Oracle dual-agent review Critical C1, the implementation MUST be a **default implementation** returning `Result::failure(GenomeError::NotImplemented)` (NOT pure virtual `= 0`) to avoid LSP cascade for test mocks and future derivations (AGENTS.md pattern #9 ITimerService precedent).

#### Scenario: walk_ancestors signature per Oracle 🔴-5
- **WHEN** `walk_ancestors(name, from_version, to_version=nullopt)` is called
- **THEN** signature MUST be `Result<LineageWalk, GenomeError> walk_ancestors(const std::string& name, uint64_t from_version, std::optional<uint64_t> to_version = std::nullopt)`
- **AND** `walk_ancestors` MUST be **non-pure virtual with default body** (NOT `= 0`), so derived classes inherit default `Result::failure(NotImplemented)` if they do not override

#### Scenario: LineageWalk.intermediate_metadata type per Oracle 🔴-6
- **WHEN** `walk_ancestors` returns `Result::success(LineageWalk)`
- **THEN** `LineageWalk::intermediate_metadata[i]` MUST be type `agenticdsl::genome::Genome` (含 `metadata.name` + `spec.harness` 字段)
- **AND** it MUST NOT be `GenomeMetadata` (lacks spec.harness)

#### Scenario: walk_ancestors default implementation per Oracle Q6 CRITICAL (D9)
- **WHEN** a class derives `IGenomeRegistry` without overriding `walk_ancestors`
- **THEN** the inherited default MUST return `Result::failure(GenomeError::NotImplemented)`
- **AND** compilation MUST succeed (no pure virtual cascade)

#### Scenario: FilesystemGenomeRegistry override per ADR-0088 D5
- **WHEN** `FilesystemGenomeRegistry::walk_ancestors` is called
- **THEN** it MUST perform full lineage walk via filesystem traversal + **lightweight parse path** (NOT public `load()`, reuse anonymous namespace `parse_genome_yaml`; skip per-step HMAC verify + cycle validation, walk itself detects cycles via visited set) + append-only cache (`unordered_map<string, Genome>` + single mutex, no invalidation since registry is immutable)
- **AND** return `Result<LineageWalk, GenomeError>` with `intermediate_versions` + `intermediate_metadata`

#### Scenario: walk_ancestors endpoint semantics per Oracle 🟠-3 (AC-11)
- **WHEN** `walk_ancestors(name, from_version, to_version)` is called
- **THEN** `intermediate_metadata[0]` MUST equal the `Genome` at `from_version` (**self-inclusive, closest-first**)
- **AND** if `to_version` is provided and is an ancestor of `from_version`, walk MUST stop at `to_version` (**inclusive stop**)
- **AND** if `to_version` is provided and is NOT an ancestor of `from_version`, return `Result::failure(GenomeError::BrokenLineage)` with reason `"to_version is not an ancestor of from_version"`

#### Scenario: walk_ancestors cross-name lineage semantics per AC-8
- **WHEN** walking lineage encounters a `parent` pointer to a different `name` (e.g., `"a@3"` has parent `"b@5"`)
- **THEN** `FilesystemGenomeRegistry::walk_ancestors` MUST return `Result::failure(GenomeError::BrokenLineage)` with reason `"cross-name lineage not supported in v1"`
- **AND** future v2 may extend cross-name support; v1 explicitly rejects

#### Scenario: walk performance per ADR-0088 D5 + Oracle 🟠-2 (AC-4)
- **WHEN** walk traverses lineage of ≥100 versions
- **THEN** the **second** walk (warm cache) MUST complete < 100ms (deterministic map lookups after first walk populates cache)
- **AND** the **first** walk (cold cache) MUST complete in functionally correct state but timing assertion MUST NOT be made (per AGENTS.md pattern #7 — flaky timing in ctest parallel environment)

---

### Requirement: ig-judge-data-freshness-full-implementation (D6)
`VersionPairDiff::judge_data_freshness(data, current, registry)` MUST be fully implemented per ADR-0086 v1.1 decision 9 algorithm (5 cases, replacing the v1.1 stub returning `AttributionVerdict::Insufficient`).

#### Scenario: fast-path per ADR-0086 step 1
- **WHEN** `data.name == current.name && data.version == current.version`
- **THEN** `judge_data_freshness` MUST return `AttributionVerdict::Attributed` immediately (no registry call)

#### Scenario: cross-name rejection per AC-8 (Critical C4)
- **WHEN** `data.name != current.name`
- **THEN** `judge_data_freshness` MUST return `AttributionVerdict::Confounded` with `reason = "cross-name lineage not supported in v1"`
- **AND** MUST NOT call `registry.walk_ancestors` (v1 explicit limitation)

#### Scenario: data not in lineage per ADR-0086 step 2
- **WHEN** `data.name == current.name` AND `data.version` is NOT found in `walk_result.intermediate_metadata` (using `(name, version)` pair match, NOT bare version)
- **THEN** `judge_data_freshness` MUST return `AttributionVerdict::Confounded` with `reason = "data not in lineage"`

#### Scenario: harness changed after data generation per ADR-0086 step 3 (Critical C4)
- **WHEN** `data.name == current.name` AND `data.version` IS found at `intermediate_metadata[data_idx]`
- **AND** any version at index `< data_idx` (in closest-first order, i.e., between data and current) has `spec.harness` differing from `intermediate_metadata[data_idx].spec.harness`
- **THEN** `judge_data_freshness` MUST return `AttributionVerdict::Confounded`
- **AND** `confounders[0].kind` MUST be `ConfounderKind::HarnessChange`
- **AND** `reason` MUST be `"harness changed after data generation"`

#### Scenario: attributed when no harness change per ADR-0086 step 4
- **WHEN** `data.name == current.name` AND `data.version` IS found at `intermediate_metadata[data_idx]`
- **AND** NO version at index `< data_idx` has `spec.harness` differing from `intermediate_metadata[data_idx].spec.harness`
- **THEN** `judge_data_freshness` MUST return `AttributionVerdict::Attributed`

#### Scenario: walk_ancestors failure → Insufficient per Critical C2 (AC-7 第 5 条规则)
- **WHEN** `registry.walk_ancestors(current.name, current.version)` returns `Result::failure(GenomeError)` (any error: `NotImplemented`, `NotFound`, `BrokenLineage`, `IOError`, etc.)
- **THEN** `judge_data_freshness` MUST return `AttributionVerdict::Insufficient` (**fail-closed**, consistent with stub semantics; preserves AC-13 zero-regression for the existing test `data != current returns Insufficient`)

---

### Requirement: ig-genome-registry-type-unification (Critical C1)
The empty stub `struct IGenomeRegistry {};` in namespace `agenticdsl::evolution` (at `include/agenticdsl/types/attribution_record.h:106`) MUST be replaced with a forward declaration `namespace agenticdsl::genome { class IGenomeRegistry; }`. The `judge_data_freshness` signature MUST take `agenticdsl::genome::IGenomeRegistry&` (not unqualified `IGenomeRegistry&`).

#### Scenario: attribution_record.h stub removal
- **WHEN** the unification is applied
- **THEN** `include/agenticdsl/types/attribution_record.h` MUST contain `namespace agenticdsl::genome { class IGenomeRegistry; }` forward declaration
- **AND** the stub `struct IGenomeRegistry {};` MUST be deleted
- **AND** zero source files MUST reference `agenticdsl::evolution::IGenomeRegistry` (verified by `grep -rn "agenticdsl::evolution::IGenomeRegistry" src/ include/ tests/`)

#### Scenario: judge_data_freshness signature unification
- **WHEN** `judge_data_freshness` declaration is read
- **THEN** signature MUST be `static AttributionVerdict judge_data_freshness(const GenomeVersion& v, const GenomeVersion& current, agenticdsl::genome::IGenomeRegistry& registry)`
- **AND** `version_pair_diff.cpp` MUST `#include "agenticdsl/genome/genome.h"` (full type for `Result` factory use)

#### Scenario: test_credit_assignment.cpp MockRegistry migration
- **WHEN** `test_credit_assignment.cpp` is updated for AC-13 zero regression
- **THEN** the 2 existing `struct MockRegistry : IGenomeRegistry {};` (lines 193, 204) MUST derive from `agenticdsl::genome::IGenomeRegistry` (NOT the evolution stub)
- **AND** MockRegistry MUST override the 5 existing pure virtuals (`load` / `commit` / `fork` / `list_versions` / `diff`) with stub implementations returning `Result::failure(GenomeError::NotFound)` (or NotImplemented for unsupported ops)
- **AND** MockRegistry MUST NOT override `walk_ancestors` (uses D9 default returning `NotImplemented`, leading to `judge_data_freshness` returning `Insufficient` via Critical C2 scenario)

---

### Requirement: ig-genome-error-not-implemented-enum (Critical C3 MODIFIED)
`agenticdsl::genome::GenomeError` enum MUST be extended from 6 to 7 variants, adding `GenomeError::NotImplemented` to support the D9 default implementation.

#### Scenario: enum extension
- **WHEN** `include/agenticdsl/genome/genome.h` is updated
- **THEN** `enum class GenomeError { NotFound, SchemaViolation, IntegrityViolation, BrokenLineage, CycleDetected, IOError, NotImplemented }` MUST be defined (7 variants, `NotImplemented` appended at end for binary compat)
- **AND** canonical `openspec/specs/genome-registry/spec.md` MUST register a `MODIFIED Requirement` for `GenomeError` enumerator count
- **AND** canonical `openspec/specs/transition-guard/spec.md` cross-reference MUST be updated to reflect 7 variants

---

