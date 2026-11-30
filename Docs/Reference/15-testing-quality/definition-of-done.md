---
title: Definition of Done for AI Systems
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 15-testing-quality/test-strategy.md
related-adrs: []
---

# Definition of Done for AI Systems

## Purpose

A single checklist that decides when an AI **system** (perception, TQS, HTN, utility, aim, A-Life tier, daily life, creature archetype, hazard type, …) or an AI **content item** (a profile, domain, query, activity) is done. Without it, systems "work in the demo" but are untestable, untunable or slow.

## Responsibilities / Non-goals

- Applies to code systems and authored AI content.
- Does not replace design review of fun; it guarantees the system is **shippable and maintainable**.

## Concepts

### System checklist

| # | Item | Evidence |
|---|---|---|
| 1 | **Doc** written from template (purpose, data, runtime, interfaces, parameters with ranges, budgets, failure modes, debugging, tests, modding) | Doc status ≥ review |
| 2 | **Unit + property tests** for all invariants of the system | L0 suite, invariant catalogue updated |
| 3 | **Component tests** against mock ports (incl. failure paths: path blocked, ticket timeout, no TQS result) | L1 suite |
| 4 | **Scenario per intended behaviour** with temporal assertions, ≥ 16 seeds | L2 tags |
| 5 | **KPIs** defined in catalogue and included in regression baseline | `kpi-catalogue.md` |
| 6 | **Parameters** have units, defaults, declared ranges; included in sweep manifest | Cooker manifest |
| 7 | **Performance**: per-agent/per-call cost measured; perf gate added; entry in scale ladder within budget | Perf JSON |
| 8 | **Caps & degradation** behaviour defined and tested under forced overload | L4 test |
| 9 | **Trace records** + debug view (overlay or inspector) | Trace viewer |
| 10 | **Cook validation rules** for its data (ranges, fallbacks, references) | Validator tests |
| 11 | **Determinism**: replay hash stable with 1/N workers | Nightly |
| 12 | **LOD behaviour** defined for near/far/very far (or explicitly N/A) | Doc section |
| 13 | **Modding** surface defined (what is overridable, script hooks if any) | Doc section |
| 14 | **Fairness review** (no truth leaks, readable tells where relevant) | Review sign-off |

### Content checklist (profiles, domains, queries, activities)

| # | Item |
|---|---|
| 1 | Intent text written ("exists so that …") |
| 2 | Validates in cooker without warnings (or warnings justified) |
| 3 | Fixtures / scenarios cover main cases (e.g. utility decision fixtures, HTN golden plans) |
| 4 | Included in affected arenas; KPI diff reviewed |
| 5 | Sensitivity: no new cliff in nightly sweep |
| 6 | Debug names present (trace readable) |

### Gates by milestone

| Milestone stage | Required items |
|---|---|
| Prototype | 1 (draft), 2 (core invariants), 9 (basic) |
| Alpha | 1–9, 10 |
| Beta | All |
| Ship | All + 0 open invariant violations, perf on min-spec |

## Data

DoD status tracked per system in the docs index table (status column) and in the issue tracker (labels `dod:missing-<n>`).

## Runtime

Reviewers check DoD items in MR template; CI reports which automated items are missing (no tests tagged for system, no perf gate, no validation rules).

## Interfaces

MR template section:

```
### AI DoD
- [ ] Doc updated
- [ ] L0/L1 tests
- [ ] Scenarios (tags: …)
- [ ] KPIs / baseline
- [ ] Param ranges
- [ ] Perf gate
- [ ] Trace + debug view
- [ ] Validation rules
- [ ] LOD / Modding sections
```

## Parameters

None.

## Budgets

Writing tests is part of the system estimate (rule of thumb 30–40% of implementation time).

## Failure modes & fallbacks

System merged without DoD → tracked as debt; cannot pass Beta gate.

## Debugging

N/A.

## Tests & KPIs

% systems meeting DoD per milestone.

## Modding

Mod content checklist is a reduced version: validation clean + optional scenarios.

## Open questions

- Whether fairness review needs an external reviewer (QA lead) per system.

## See also

- [test-strategy.md](test-strategy.md), [kpi-catalogue.md](kpi-catalogue.md)
