# master-plan-review-gates Specification

## Purpose
TBD - created by archiving change fix-master-plan-review-gates-sections. Update Purpose after archive.
## Requirements
### Requirement: Master Plan MUST contain §10 Architecture Drift Log

Every active master plan document MUST include a `## 十、Architecture Drift Log` section (or equivalent Chinese title) immediately after `## 九、Review Gates` (or equivalent). This section records historical architecture drift events.

#### Scenario: Drift event row format
- **WHEN** an architect records a drift event into §10
- **THEN** the entry uses 4-column markdown table format
- **AND THEN** the columns are `| Date | Scope | Status | Reference |`
- **AND THEN** `Date` is ISO 8601 with +08:00 timezone
- **AND THEN** `Status` is one of `⏸ Active`, `✅ Closed`, `🔒 Blocked`
- **AND THEN** `Reference` contains commit hash or doc path

#### Scenario: §10 minimum event count
- **WHEN** a master plan is finalized at end-of-Sprint governance review
- **THEN** §10 MUST contain at least 3 historical drift events
- **AND THEN** events cover drift scope (phase / change / ADR / file)

#### Scenario: §10 placeholder template at section end
- **WHEN** a master plan reader reaches the end of §10
- **THEN** a 4-row markdown template MUST appear
- **AND THEN** the template uses placeholders `YYYY-MM-DD`, `[drift 范围]`, etc.
- **AND THEN** the template enables automated future maintenance

### Requirement: Master Plan MUST contain §11 Change Adjustment Log

Every active master plan document MUST include a `## 十一、Change Adjustment Log` section. This section records historical OpenSpec change adjustments.

#### Scenario: Adjustment event row format
- **WHEN** a change author records an adjustment into §11
- **THEN** the entry uses 5-column markdown table format
- **AND THEN** the columns are `| Date | Change | Adjustment Reason | Resolution | Reference |`
- **AND THEN** `Adjustment Reason` MUST be one of: `descope`, `merge`, `split`, `defer`, `cancel`, `supersede`
- **AND THEN** `Resolution` is one of `✅`, `⏸`, `🔒`

#### Scenario: §11 minimum event count
- **WHEN** a master plan is finalized at end-of-Sprint governance review
- **THEN** §11 MUST contain at least 3 historical adjustment events
- **AND THEN** events cover at least one of the 6 enum values

### Requirement: Master Plan MUST contain §12 Strategic Pivots Log

Every active master plan document MUST include a `## 十二、Strategic Pivots Log` section. This section records historical strategic direction changes.

#### Scenario: Pivot event row format
- **WHEN** a strategist records a pivot into §12
- **THEN** the entry uses 5-column markdown table format
- **AND THEN** the columns are `| Date | Pivot | Trigger | Resolution | Reference |`
- **AND THEN** `Trigger` describes start condition / capacity / external dependency / governance exception

#### Scenario: §12 minimum event count
- **WHEN** a master plan is finalized at end-of-Sprint governance review
- **THEN** §12 MUST contain at least 2 historical pivot events

### Requirement: Master Plan MUST contain §13 Response Change Types

Every active master plan document MUST include a `## 十三、3 种响应 Change 类型` section (or equivalent Chinese title). This section defines the workflow when Review Gates discover issues.

#### Scenario: Type 1 immediate fix
- **WHEN** a Review Gate discovers a fixable issue (bug / test failure / immediate drift)
- **THEN** the workflow creates a response OpenSpec change
- **AND THEN** the change ships within the same Sprint
- **AND THEN** the Review Gate is re-run after the ship

#### Scenario: Type 2 cancel
- **WHEN** a Review Gate discovers an unreachable requirement in the current Sprint (capacity / external / risk)
- **THEN** the workflow records the decision in `active-status.md` §四 顺延项
- **AND THEN** the relevant ADR is maintained without modification

#### Scenario: Type 3 defer
- **WHEN** a Review Gate discovers a requirement that needs cross-Sprint deferral (pre-existing drift / structural / start condition unmet)
- **THEN** the workflow adds the requirement to the next Sprint's start conditions
- **AND THEN** the relevant ADR state is maintained
- **AND THEN** the requirement is re-evaluated at expiry

#### Scenario: §13 Type selection decision tree
- **WHEN** a Review Gate discovers an issue
- **AND WHEN** the issue is fixable in the current Sprint
- **THEN** the workflow selects Type 1
- **WHEN** the issue is structurally unreachable (capacity / external / risk)
- **THEN** the workflow selects Type 2
- **WHEN** the issue requires cross-Sprint deferral or start condition is unmet
- **THEN** the workflow selects Type 3

### Requirement: Cross-section invariants

The §10-§13 sections MUST maintain the following invariants for cross-master-plan compatibility.

#### Scenario: Section ordering invariant
- **WHEN** a reader navigates an active master plan
- **THEN** §十 → §十一 → §十二 → §十三 appear in this fixed order
- **AND THEN** the order matches `2026-06-26-sprint-11-to-18-roadmap.md` §10-§13

#### Scenario: Table column consistency
- **WHEN** a master plan adds a §10-§12 entry
- **THEN** the column count MUST match the section's table format definition
- **AND THEN** the column headers MUST be identical to the placeholder template

#### Scenario: §13 reference compatibility
- **WHEN** a master plan implements §13
- **THEN** Type 1/2/3 definitions MUST be identical to `2026-06-26-sprint-11-to-18-roadmap.md` §13
- **AND THEN** §13 MUST NOT redefine the type definitions

### Requirement: Validation contract

The completed change artifacts MUST be structurally valid and MUST define verifiable acceptance criteria for the master plan extension.

#### Scenario: openspec validate success
- **WHEN** the change artifacts (proposal.md + tasks.md + specs/master-plan-review-gates/spec.md) are complete
- **THEN** `openspec validate fix-master-plan-review-gates-sections --strict` exits with code 0
- **AND THEN** the change can be archived via `openspec archive <change-id>`

#### Scenario: master plan acceptance criteria
- **WHEN** a reader checks an active master plan
- **THEN** `grep -c "^## " <master-plan>.md` MUST return ≥ 13 (was 9 before §10-§13 extension)
- **AND THEN** §10 contains ≥ 3 drift events
- **AND THEN** §11 contains ≥ 3 adjustment events
- **AND THEN** §12 contains ≥ 2 pivot events
- **AND THEN** §13 contains Type 1/2/3 definitions + selection decision tree

