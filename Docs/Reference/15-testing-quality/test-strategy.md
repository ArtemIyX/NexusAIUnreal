---
title: AI Test Strategy (L0–L5 pyramid)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 01-core-runtime/ports-and-contracts.md
  - 01-core-runtime/determinism-and-rng.md
  - 14-tools/debugging/trace-system.md
related-adrs: [adr-0001]
---

# AI Test Strategy

## Purpose

Define how we prove that the AI layer is **correct**, **robust under tuning**, and **scalable** before and while behaviours are built. This document is the entry point of the `15-testing-quality/` folder; every other doc in this folder details one level or tool.

Two different problems are addressed:

1. **Code correctness** — planner, reservations, tickets, particle filter, VM, cooker do what they claim.
2. **Behaviour robustness** — changing a weight/curve/method does not make agents suicidal, oscillating, unfair or slow.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Define test levels, ownership, cadence, CI gates | Testing rendering, animation quality, audio mixing |
| Define what must be tested before a system is "done" | Replacing human playtests (they are L5 input, not removed) |
| Provide deterministic, headless infrastructure | Testing Recast's internal algorithms (we test only our port contract) |
| Turn designer intent into executable checks | |

## Concepts

### The pyramid

```
                  ┌──────────────────────┐
                  │ L5 Playtest telemetry│  real players, KPIs, anomaly captures
                 ┌┴──────────────────────┴┐
                 │ L4 Soak & scale         │  thousands of agents, hours, perf p99, determinism
                ┌┴────────────────────────┴┐
                │ L3 Statistical arenas     │  many seeds → distributions (hit curves, TTK, win rates)
               ┌┴──────────────────────────┴┐
               │ L2 Scenario tests           │  headless sim, real systems, temporal assertions
              ┌┴────────────────────────────┴┐
              │ L1 Component tests (mock ports)│ verbs, TQS, HTN, perception with fake world
             ┌┴──────────────────────────────┴┐
             │ L0 Unit + property + fuzz        │ pure functions, invariants, cooked-data fuzzing
             └──────────────────────────────────┘
```

| Level | What | Speed | Runs | Doc |
|---|---|---|---|---|
| L0 | Unit, property-based, fuzz | ms | Every build | [property-and-fuzz-tests.md](property-and-fuzz-tests.md) |
| L1 | Components with mock ports, golden tests | ms–s | Every build | [headless-sim-and-mock-ports.md](headless-sim-and-mock-ports.md) |
| L2 | Scenario tests (real systems, headless) | s | Every MR (affected subset), nightly (all) | [scenario-dsl.md](scenario-dsl.md) |
| L3 | Statistical arenas & calibration | min | Nightly, on tuning MRs | [arenas-and-calibration.md](arenas-and-calibration.md) |
| L4 | Soak, scale ladders, determinism | min–h | Nightly / weekly | [performance-and-scale.md](performance-and-scale.md) |
| L5 | Playtest telemetry, anomaly captures | days | Playtests | [kpi-catalogue.md](kpi-catalogue.md) |

### Why this is possible: ports

The AI core depends only on **ports** (physics, nav, world, movement, inventory, weapon, tactical, sound) and on the **snapshot/command** contract. Therefore almost everything runs in plain C++ test executables without UE world, Box3D, Recast or Flecs — fast, deterministic, parallel.

### Robust by construction (design rules that tests verify)

| Rule | Verified by |
|---|---|
| Constraints are never weights (safety in enter conditions/filters) | Property tests: invariants hold for random weights in declared ranges |
| Bounded normalized inputs, declared parameter ranges | Cook validation + fuzz |
| Hysteresis everywhere (commitment, cooldowns, stage thresholds) | Oscillation KPIs in scenarios and sweeps |
| Fallbacks (HTN fallback method, utility default, verb failure paths) | Cook validation + liveness assertions |
| Hard budgets (rays, candidates, planner steps) | Perf scale ladders, overload scenarios |

## Data

| Artifact | Format | Owner |
|---|---|---|
| Unit/property tests | C++ (`AITests` module, no UE dependency where possible) | Programmers |
| Golden fixtures | JSON/asset (world state → expected plan / ranking) | Designers + programmers |
| Scenarios | C++ DSL + scenario assets | Designers + QA |
| Arena configs | Asset (matchup, terrain, seeds, metrics, target bands) | Designers |
| Baselines | KPI baseline files per branch | CI |
| Recorded traces | `.aitrace` + replay inputs | QA / telemetry |

## Runtime (CI flow)

```
MR opened
  → build + L0 + L1 (all)                               ~5 min
  → cooker dependency graph → affected scenarios (L2)    ~5–15 min
  → if tuning assets changed → affected arenas (L3, reduced seeds) + KPI diff report
  → perf gates (per-agent cost micro-benchmarks)
Nightly
  → full L2, full L3, sensitivity sweeps, L4 scale ladders, determinism replay
Weekly
  → long soak (100 accelerated A-Life hours), worst-case scenarios on min-spec hardware
```

## Interfaces

- Test harness links `AICore` (no engine) + `AIMockPorts` + `AIHeadlessSim`.
- Engine-integration tests (default UE ports, Box3D/Recast/Flecs adapters) live in a separate suite `AIIntegrationTests`, run nightly.
- Results published as JUnit XML + KPI JSON for dashboards.

## Parameters

| Parameter | Default | Range | Notes |
|---|---|---|---|
| MR scenario time budget | 15 min | 5–30 min | Affected subset only |
| Seeds per L2 scenario (MR) | 16 | 8–64 | Nightly uses 64 |
| Seeds per L3 arena (MR) | 200 | 100–1000 | Nightly 1000 |
| KPI significance level | 0.01 | 0.001–0.05 | Sequential tests allowed |
| Flaky quarantine threshold | 2 fails / 50 runs | — | Auto-ticket |

## Budgets

- L0+L1 must complete < 5 minutes on CI agents.
- L2 per-scenario wall time < 30 s at 16 seeds (headless, accelerated time).
- No test may depend on wall clock; all time is simulation time.

## Failure modes & fallbacks

| Failure | Handling |
|---|---|
| Flaky test | Determinism check first (replay hash); if non-deterministic → bug in determinism, not quarantine |
| KPI drift without code change | Baseline corruption or nondeterminism → investigate, never auto-accept |
| Too slow CI | Dependency-based selection, seed reduction on MR, full on nightly |

## Debugging

- Every failing L2/L3 run stores the `.aitrace` of the failing seed and a replay bundle.
- "Re-run seed N locally" command reproduces exactly (determinism).
- Failure report links the asset/method/consideration involved (from the trace).

## Tests & KPIs

Meta-KPIs for the test system itself: CI duration, flaky rate (target 0), % systems meeting [definition-of-done.md](definition-of-done.md), mean time to reproduce a playtest bug from `.aitrace`.

## Modding

Mods run the same cook validation; modders can author scenarios with the scenario DSL asset form and run them in the modkit's headless runner (see [../17-modding/validation-and-versioning.md](../17-modding/validation-and-versioning.md)).

## Open questions

- CI hardware: dedicated min-spec perf agents vs cloud agents with normalization.
- Whether designers write scenarios in C++ DSL or only in asset form (likely both).

## See also

- [definition-of-done.md](definition-of-done.md)
- [sensitivity-and-regression.md](sensitivity-and-regression.md)
- [../16-performance/budgets.md](../16-performance/budgets.md)
