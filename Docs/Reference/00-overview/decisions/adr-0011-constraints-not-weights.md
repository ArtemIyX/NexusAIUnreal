---
title: "ADR-0011: Constraints are never weights"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0011: Constraints are never weights

## Context
Tuning weights must not be able to break safety or fairness (friendly fire, double healing, grenade-in-hand rushes,
open-ground crossings under fire, firing without visibility).

## Decision
All safety, correctness and fairness rules are **hard constraints**: enter conditions, filters, preconditions,
reservations with `maxClaimants`, hands requirements, ROE and friendly-fire lanes, fairness rules (visibility-gated
aim, warning before lethal fire for neutrals), budgets. Weights only express preferences within those constraints.
Sensitivity tools that find cliffs caused by score terms recommend promoting them to constraints.

## Consequences
- + Tuning changes style, never safety; invariants testable across full parameter ranges.
- − Designers must classify each rule as constraint or preference (review checklist).

See [principles](../principles.md), [sensitivity-and-regression](../../15-testing-quality/sensitivity-and-regression.md).
