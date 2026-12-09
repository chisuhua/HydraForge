# adr-0068-appendix-a Specification

## Purpose
TBD - created by archiving change 2026-09-20-adr-0068-appendix-a-evolution-themes. Update Purpose after archive.
## Requirements
### Requirement: evolution-transition-denied-topic-registration
ADR-0068 v2.2 Appendix A MUST register the topic `evolution.transition.denied` with payload schema `{ from: string, to: string, reason: string, current_genome: { name: string, version: uint64 }, last_harness_change: { name: string, version: uint64 } }`. Owner: `agenticdsl::evolution::TransitionGuard` (per ADR-0088 D8).

#### Scenario: docs registration
- **WHEN** reader queries ADR-0068 Appendix A for `evolution.transition.denied`
- **THEN** MUST find one entry with owner=`TransitionGuard` and payload schema listing all 5 fields
- **AND** entry status marker MUST be `✅`

#### Scenario: payload schema alignment
- **WHEN** a subscriber receives `evolution.transition.denied` event (post C4 integration)
- **THEN** payload MUST contain all 5 fields (from / to / reason / current_genome / last_harness_change)
- **AND** schema MUST match openspec/specs/transition-guard/spec.md §evolution-transition-denied-event verbatim

### Requirement: evolution-readiness-denied-topic-registration
ADR-0068 v2.2 Appendix A MUST register the topic `evolution.readiness.denied` with payload schema `{ failed_conditions: string[], attribution_verdict: string, eval_quality: string, budget_state: string }`. Owner: `agenticdsl::evolution::TransitionGuard` (per ADR-0088 D8).

#### Scenario: docs registration
- **WHEN** reader queries ADR-0068 Appendix A for `evolution.readiness.denied`
- **THEN** MUST find one entry with owner=`TransitionGuard` and payload schema listing all 4 fields
- **AND** entry status marker MUST be `✅`

#### Scenario: payload schema alignment
- **WHEN** a subscriber receives `evolution.readiness.denied` event (post C4 integration)
- **THEN** payload MUST contain all 4 fields (failed_conditions / attribution_verdict / eval_quality / budget_state)
- **AND** schema MUST match openspec/specs/transition-guard/spec.md §evolution-readiness-denied-event verbatim

### Requirement: backward-compatibility
ADR-0068 v2.2 amendment MUST NOT modify any existing Appendix A entries (zero replacement of existing topic payload schemas, status fields, or owner markers).

#### Scenario: existing entries unchanged
- **WHEN** `git diff` is run on `docs/adr/adr-0068-event-emission-contract.md` post-amendment
- **THEN** MUST show only addition lines for new evolution.* entries
- **AND** MUST show zero modifications to lines matching existing topic rows (excluding header status field, which is updated to add v2.2 marker)

---

