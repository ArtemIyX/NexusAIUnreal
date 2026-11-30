---
title: Design Principles
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [vision-and-goals.md]
related-adrs: [ADR-0001, ADR-0009, ADR-0011]
---

# Design Principles

These rules apply to every AI system. Reviews check new designs and code against them.

## 1. The brain is separate from the body

The AI core never touches UE, Box3D, Recast or Flecs directly. It **reads a snapshot**, **writes commands**, and
reaches the world through **ports** (physics, navigation, world queries, movement, inventory, weapons, sounds).
*Why:* engine independence, testability with mock ports, threading safety, editor previews with default UE ports.
→ [Ports and contracts](../01-core-runtime/ports-and-contracts.md), [ADR-0001](decisions/adr-0001-ports-and-async-tickets.md)

## 2. Every world query is asynchronous, batched and ticketed

No synchronous `LineTrace()` from AI code. Queries are submitted in batches and answered on later ticks.
The 1–2 frame latency is absorbed by human-like reaction delays — **latency is a feature**.
→ [Tickets](../01-core-runtime/tickets.md)

## 3. Beliefs, never truth

Perception is the only system that reads ground truth; it writes **beliefs** (tracks, hypotheses, hazard tracks).
Decision layers, TQS, aim, learning and mod scripts read only beliefs. Enforced by module boundaries and an
omniscience detector. → [Truth-leak guards](../03-memory-beliefs/truth-leak-guards.md)

## 4. Constraints are never weights

Safety and correctness are **hard constraints** (enter conditions, filters, preconditions, reservations, fairness
rules). Preferences are **weights**. No tuning can make an agent shoot through a friend, heal twice, rush with a
grenade in hand or cross open ground under fire without smoke/suppression.
→ [ADR-0011](decisions/adr-0011-constraints-not-weights.md)

## 5. Bounded, normalized, hysteretic

Inputs normalized through curves in physical units with absolute ranges; weights with declared ranges; commitment
bonuses, switch margins, cooldowns and stage hysteresis everywhere decisions could flicker.

## 6. Budgets are caps, overload degrades gracefully

Rays, TQS candidates, particles, planner steps, inboxes, scripts — all capped. Over budget, work is deferred by a
defined priority order; emergencies and engaged combat are never degraded.
→ [Caps and degradation](../16-performance/caps-and-degradation.md)

## 7. Everything reserves and everything releases

Cover points, jobs, slots, doors, nav links, shelters, grenade-escape points are **reserved with leases**.
Every verb's `Exit` releases its reservations, tickets and hand state — always.

## 8. The AI has the player's body and rules

Same movement limits, stances, leaning, traversal, weapons, recoil, ballistics, hearing propagation and visibility
rules as the player. Senses are symmetric: if you can hear them through a door, they can hear you.

## 9. Fair and readable

No hit on a body point that wasn't visible; perception delay plus acquisition time before aimed fire; physical misses
(tracers) before hits; attack tokens; telegraphed melee and psi; readable tells for every species; adaptation that is
bounded and visible through behaviour and barks. → [Difficulty and fairness](../07-combat/difficulty-and-fairness.md)

## 10. Explainable by construction

Every decision writes **why** into the trace: considerations, rejected methods with failing sub-expressions, TQS
filter reasons, aim error breakdown, provenance of beliefs. Deterministic replay reproduces any decision.
→ [Trace system](../14-tools/debugging/trace-system.md)

## 11. Deterministic

Seeded RNG per agent/squad, stable iteration order (snapshot sorted by entity ID, command merge by agent ID,
ticket completions by ticket ID), no wall-clock reads in the AI core.
→ [Determinism and RNG](../01-core-runtime/determinism-and-rng.md)

## 12. One record, many fidelities

An agent has one persistent record. Near, far and very-far tiers are different executors of the same intent.
Tier changes never change outcomes, gear or identity.
→ [LOD tiers](../09-alife-lod/lod-tiers-and-relevance.md)

## 13. Data-driven, validated, moddable

Behaviour lives in cooked assets (profiles, domains, queries, activities, hazards, species). The cooker validates
ranges, fallbacks, reachability and budgets. Mods layer data by ID and use sandboxed scripts only at low rate.

## 14. Specify behaviour, then fit and verify

Designers express intent as decision fixtures and scenarios; tools fit weights and report conflicts; CI checks
invariants, metamorphic directions, sensitivity cliffs and KPI regressions on every change.
→ [Weight fitting](../04-decision/utility/weight-fitting.md), [Sensitivity and regression](../15-testing-quality/sensitivity-and-regression.md)

## 15. Tools before behaviour

The headless simulator, mock ports, trace, scenario DSL and perf harness are built **before** AI behaviours.
→ [Build order](../20-roadmap/build-order.md)
