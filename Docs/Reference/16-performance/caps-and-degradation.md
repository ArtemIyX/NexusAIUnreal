---
title: Hard Caps and Graceful Degradation
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 16-performance/budgets.md
  - 01-core-runtime/scheduler-and-budgets.md
related-adrs: []
---

# Hard Caps and Graceful Degradation

## Purpose

Guarantee that no content, tuning, mod or emergent situation can blow the frame. Every expensive resource has a **cap**; when demand exceeds it, work is **deferred by priority** in a fixed order, raising latency instead of frame time — and never touching what keeps the game fair and alive.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Define caps per resource and hardware preset | Choosing content density (design) |
| Define degradation order and invariants | |
| Telemetry of overload | |

## Concepts

### Caps are limits, not targets

| Resource | Min-spec | Recommended |
|---|---|---|
| Vision rays/frame (solid + march) | **1,500** | 3,000 |
| TQS queries started/tick | 32 (+ emergency queue, uncapped) | 64 |
| TQS candidates/query | 256 | 256 |
| Rays per TQS query (top K) | 16 | 32 |
| Tracks per near agent | 16 | 16 |
| Particles per track / agent | 64 / 256 | 64 / 256 |
| Perception inbox per near agent | 16 | 16 |
| Stimulus events/tick after coalescing | 256 | 512 |
| HTN steps/plan; plans/tick | 256; 4 | 256; 8 |
| Promotions/frame | 1 squad (≤ 8) | 2 squads |
| Simulated swarm boids total | 1,500 (rest density) | 3,000 |
| Smell puffs | 512 | 1,024 |
| Fire cells | 2,048 | 4,096 |
| Hazard instances | 256 | 512 |
| Mod scripts | 0.3 ms/frame, 50 µs/call | 0.5 ms/frame |
| Near agents | 100 | 100 (client) |
| Far agents | 500 | 800 |

Hardware preset is selected automatically by detected cores and exposed as "AI quality". **Fairness floor holds on every preset**: engaged targets always get full visibility refresh.

### Priority model

Each work item carries a priority:

```
Priority = class weight × relevance
  class: Emergency (hazard escape) > Engaged combat > Near alert > Near idle > Far > Very far
  relevance: visible to player, distance to player, in combat with player, player's squad
```

### Degradation order

When a budget is exceeded:

1. Defer **very-far A-Life events** (time-stamped → exact catch-up, harmless).
2. Lower **far-tier rates** (5 → 2 → 1 Hz).
3. Defer **low-priority TQS queries and rays** (latency ↑ for non-engaged).
4. Lower **perception refresh of low-relevance near agents** (not engaged, not visible to player).
5. Lower **daily-life** re-evaluation rate.
6. **Demote** least-relevant near squads to far (over near cap).

**Never degraded**: emergency hazard reactions, engaged agents' perception and aim, command emission, snapshot ingest.

Recovery happens in reverse order with hysteresis (stay degraded ≥ 2 s before stepping back).

## Data

```cpp
// Sketch
struct FAIBudgetState {
    float   ThreadMsBudget, ThreadMsUsed;
    int32   RaysCap, RaysUsed;
    int32   TqsCap,  TqsStarted;
    uint8   DegradeStep;          // 0..6
    uint32  OverloadFramesInRow;
};
```

## Runtime

- Each system asks the scheduler for budget slices; work queues are priority queues.
- Rays: global ray scheduler fills the frame budget by pair priority; deferred pairs keep last values with decay.
- TQS: emergency queue processed first always; normal queue by priority until cap.
- Very far: event queue processed until slice exhausted.

## Interfaces

- `IAIScheduler::RequestSlice(System, Priority)`.
- Telemetry event `AI.Overload{step, durationMs, cause}`.

## Parameters

| Parameter | Default |
|---|---|
| Overload trigger | 3 consecutive ticks over budget |
| Recovery hysteresis | 2 s |
| Max degrade step without designer alert | 4 |

## Budgets

See [budgets.md](budgets.md).

## Failure modes & fallbacks

| Situation | Behaviour |
|---|---|
| Emergency queue alone exceeds budget | Allowed to overrun (rare by design); logs anomaly |
| Pool exhaustion (tickets, particles) | Refuse new low-priority requests; never free in-use |
| Mod requests 10,000 swarm members | Clamped to cap; extras as density; validation warning |

## Debugging

Overlay shows current degrade step and top deferred work classes; trace records `Deferred(system, item, priority)`.

## Tests & KPIs

Forced-overload tests ([../15-testing-quality/performance-and-scale.md](../15-testing-quality/performance-and-scale.md)): order respected, never-degraded set untouched, frame p99 within budget. KPI `perf.overload_steps`.

## Modding

Caps are engine-owned; mods cannot raise them (only the user via AI quality preset).

## Open questions

- Whether to expose separate "AI density" slider vs single quality preset.

## See also

- [budgets.md](budgets.md), [dedicated-server.md](dedicated-server.md)
