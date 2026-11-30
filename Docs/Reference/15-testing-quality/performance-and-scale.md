---
title: Performance and Scale Testing (L4)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 16-performance/budgets.md
  - 16-performance/caps-and-degradation.md
  - 15-testing-quality/headless-sim-and-mock-ports.md
related-adrs: []
---

# Performance and Scale Testing (L4)

## Purpose

Prove that the AI layer meets the budgets in [../16-performance/budgets.md](../16-performance/budgets.md) on min-spec hardware, scales roughly linearly up to caps, **degrades gracefully** under overload, and stays deterministic over long runs.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Scale ladders, worst cases, soak, determinism | Rendering/animation performance (game teams), though AI scenarios report them |
| Per-agent cost perf gates on MRs | |
| Min-spec hardware runs | |

## Concepts

### Scale ladders

| Ladder | Steps | Assert |
|---|---|---|
| Near agents | 10 → 25 → 50 → 100 → (server) 200 → 400 | AI thread p99 ≤ budget; cost ~linear |
| Far agents | 100 → 500 → 1,000 → 1,500 | Far tier ≤ 1.2 ms peak at 500 (client) |
| Records | 1,000 → 5,000 → 10,000 | Very-far events within cap; queue latency bounded |
| Swarms | 100 → 500 → 1,000 rats | Boids ≤ cap, rest density; Flecs-side cost bounded |
| Hazards | 10 → 100 → 256 | Field updates within budget |

### Worst-case scenarios

| Scenario | Stresses |
|---|---|
| 100 near agents in one firefight (2 factions) | Rays, TQS, aim, perception, squads |
| Grenade + molotov spam (10/s for 30 s) | Emergency TQS priority, hazard fields, fire cells |
| All squads lost-track simultaneously | Particle filters, viewsheds, search queries |
| Mass promotion (player teleport / fast travel into busy area) | Transition batching, placement queries |
| 1000-rat swarm through camp | Swarm budget, density fallback, damage queries |
| Emission with 2,000 agents seeking shelter | A-Life events, shelter reservations, routing |
| 4 players apart on dedicated server, 100 near each | Parallel bubbles |
| Mod script abuse (slow script) | Sandbox time limits |

### Graceful degradation tests

Force budgets down artificially (e.g. 50% ray budget) and assert:
- Degradation order followed (very far deferred first, … demotion last).
- **Never degraded**: emergency hazard reactions, engaged perception/aim, command emission.
- Frame-time p99 stays within budget; latency rises instead.

### Soak

- 100 accelerated A-Life hours: memory stable (no growth), pools not exhausted, anomaly counters below thresholds, population stable (no species extinction or explosion; active-faction count within design band).
- 8 h real-time near-tier soak on min-spec machine with scripted player bot roaming.

### Determinism

- Same seed → same decision hash per tick, with 1 and N workers.
- Replay of recorded session reproduces identical decisions.
- Run on every nightly with a set of seeds; bisect first differing tick on failure.

### Perf gates (MR)

Micro-benchmarks per system and per-agent cost:

| Gate | Threshold |
|---|---|
| Near human avg cost | ≤ 45 µs/tick |
| Far agent avg cost | ≤ 2 µs/tick |
| HTN plan (typical domain) | ≤ 200 µs |
| TQS cover query (256 cand., top-K 16) | ≤ 150 µs core-time + ray batch |
| Utility eval (20 options) | ≤ 8 µs |
| Snapshot build (100 near + 500 far) | ≤ 0.4 ms (Flecs side) |

Gate: > 10% regression vs baseline fails MR (with noise control: median of 5 runs on dedicated perf agents).

## Data

- Perf results JSON (per system ms p50/p95/p99, counts, overload steps).
- Hardware profile tags (min-spec, recommended, server).

## Runtime

| Run | Where | When |
|---|---|---|
| Perf gates | Dedicated perf CI agents | Every MR |
| Scale ladders | Min-spec + server hardware | Nightly |
| Worst cases | Min-spec | Nightly |
| Soak | Min-spec + server | Weekly |

## Interfaces

- `AIPerfRunner --ladder near --hw minspec --out perf.json`
- In-engine variants use Unreal Insights channels `AI.*` and the AI perf overlay.

## Parameters

| Parameter | Value |
|---|---|
| Min-spec reference | 6C/12T Zen 2 class ~3.6 GHz (assumed) |
| Server reference | 16 cores |
| Regression threshold | 10% |
| Runs per gate | 5 (median) |

## Budgets

See [../16-performance/budgets.md](../16-performance/budgets.md). This doc only enforces them.

## Failure modes & fallbacks

| Problem | Handling |
|---|---|
| Noisy perf agents | Dedicated machines, CPU pinning, median of runs |
| Headless differs from in-engine | Nightly in-engine run on same scenarios |
| Budget exceeded legitimately (new feature) | Budget change requires perf review + doc update |

## Debugging

Perf captures with AI trace channels; per-agent cost histogram identifies outliers (e.g. one agent stuck in expensive replanning).

## Tests & KPIs

p99 AI tick, ray budget saturation %, overload steps per hour, memory peak, determinism pass rate.

## Modding

Modkit perf check: run a mod's scenarios with perf counters; warn when mod content exceeds caps (e.g. swarm counts).

## Open questions

- Exact min-spec CPU model to buy for CI.

## See also

- [../16-performance/caps-and-degradation.md](../16-performance/caps-and-degradation.md), [../16-performance/dedicated-server.md](../16-performance/dedicated-server.md)
