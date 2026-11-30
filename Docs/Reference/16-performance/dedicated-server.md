---
title: AI on Dedicated Servers
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 16-performance/budgets.md
  - 01-core-runtime/threading-and-frame-timeline.md
  - 01-core-runtime/determinism-and-rng.md
related-adrs: []
---

# AI on Dedicated Servers

## Purpose

Describe how the same AI code scales from a singleplayer client (one ~100-agent bubble) to a dedicated server hosting several players in different places, each with their own near bubble.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Server threading model for AI | Server networking architecture (custom replication owns it) |
| Bubble/island partitioning | |
| Server budgets | |

## Concepts

### What changes on the server

| Client (singleplayer) | Dedicated server |
|---|---|
| Rendering, animation for presentation | No rendering; animation only where gameplay needs it (eye/muzzle/hitboxes) |
| 1 bubble | N bubbles (e.g. 4 co-op players apart) |
| ~100 near | Up to 100 near **per bubble** → up to 400 |
| 6–8 cores shared | ~16 cores, mostly for simulation |

Non-host clients run **no AI**; they receive replicated body components only. AI pools are never replicated.

### Threading: orchestrator + parallel phases

One AI thread cannot handle 400 near agents. The architecture already separates per-agent work, so on the server:

```
AI orchestrator thread (60 Hz, or 30 Hz if server net tick is 30)
  phase 1: snapshot ingest, spatial index           (parallel-for by region)
  phase 2: perception cognitive, beliefs            (parallel-for by agent groups)
  phase 3: squad sensors + HTN                      (parallel-for by squad; single-writer per squad)
  phase 4: utility + HFSM                           (parallel-for by program group)
  phase 5: far tier                                 (parallel-for)
  phase 6: very far events                          (single, budgeted)
  phase 7: merge command buffers (sorted by agent id) → publish
```

Determinism: merges sorted (commands by agent id, tickets by ticket id, snapshot rows by entity id) → identical results for any worker count.

### Relevance bubbles (islands)

- Each player defines a relevance bubble (near radius + far radius).
- **Disjoint bubbles** are naturally independent: squads in different bubbles do not share job boards, reservations are partitioned by region.
- **Overlapping bubbles merge** into one island.
- Shared structures (A-Life world graph, faction intel) are written only in the single-threaded phase 6 or via queued events.

## Data

| Item | Server target |
|---|---|
| Players per server | e.g. 4 (co-op) |
| Near agents | ≤ 100 per bubble, ≤ 400 total |
| Far agents | 1,000–1,500 |
| Records | ~10,000–20,000 |
| Server CPU | ~16 cores |
| AI share | orchestrator core + ~8 workers |

### Server budgets (per 16.67 ms tick at 60 Hz)

| Budget | Target |
|---|---|
| Orchestrator wall time | ≤ 10 ms |
| Worker core-time (all AI phases + rays + TQS) | ≤ 60 ms core-time (≈ 7.5 ms wall on 8 workers) |
| Ray cap | 6,000 (1,500 per bubble) |

At 30 Hz server tick: perception remains 30 Hz, HFSM/aim run at 30 Hz; budgets per tick double.

## Runtime

- Relevance manager computes bubbles per player at 2–4 Hz; island assignment changes with hysteresis.
- Promotions are batched per bubble (1–2 squads per frame per bubble).
- A-Life discrete-event queue is global, budgeted per tick.

## Interfaces

- Server preset selects pool sizes ([memory.md](memory.md)) and caps.
- Server telemetry: per-bubble AI cost, island merges, overload steps.

## Parameters

| Parameter | Default |
|---|---|
| AI tick (server) | 60 Hz (30 Hz option) |
| Bubble near radius | same as client tiers |
| Island merge distance | bubble far radius overlap |
| Workers for AI | 8 |

## Budgets

See table above; perf ladders up to 4 × 100 near on server hardware ([../15-testing-quality/performance-and-scale.md](../15-testing-quality/performance-and-scale.md)).

## Failure modes & fallbacks

| Situation | Behaviour |
|---|---|
| All players in one spot with 300 nearby agents | Near cap per island applies (relevance-sorted); excess demoted to far |
| Server CPU saturated | Same degradation order per bubble, balanced across bubbles |
| Player bubble churn (fast travel) | Batched promotions, invisible placement waits |

## Debugging

Server AI overlay via admin client: bubbles, island boundaries, per-bubble costs; trace streaming of selected agents to a dev client.

## Tests & KPIs

Determinism with 1 vs 8 workers on server config; 4-bubble scale ladder; `perf.ai_tick_p99` per bubble.

## Modding

Server operators can set AI quality preset (caps) per server; mods cannot exceed.

## Open questions

- Server tick rate decision (30 vs 60 Hz) owned by networking team.

## See also

- [budgets.md](budgets.md), [caps-and-degradation.md](caps-and-degradation.md)
