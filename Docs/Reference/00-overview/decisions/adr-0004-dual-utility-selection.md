---
title: "ADR-0004: Dual utility for individual selection"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0004: Dual utility for individual selection

## Context
Individuals must weigh many factors (health, ammo, exposure, job, personality) smoothly, yet emergencies must always
win and tuning must not let low-importance options beat critical ones.

## Decision
Individual behaviour selection uses **dual utility**: options grouped into **ranked buckets** (e.g. Emergency >
Combat > SquadJob > Needs > Idle); the highest bucket with a valid option above threshold wins; inside it, scores are
products of curve-shaped considerations with compensation, weights, personality and seeded jitter; commitment bonus,
switch margins, minimum durations and cooldowns. Hard constraints live in enter conditions, not in considerations.

## Consequences
- + Emergencies structurally outrank everything; weights can't move options across ranks.
- + Same curve/LUT machinery reused for target selection, job bidding, HTN method scoring, A-Life goals, TQS.
- − Requires discipline in bucket design and fixtures for weight fitting.

See [utility-ai](../../04-decision/utility/utility-ai.md), [weight-fitting](../../04-decision/utility/weight-fitting.md).
