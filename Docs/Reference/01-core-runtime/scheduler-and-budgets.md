---
title: Scheduler and budgets
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [threading-and-frame-timeline.md, ../16-performance/budgets.md, ../16-performance/caps-and-degradation.md]
related-adrs: []
---

# Scheduler and budgets

## Purpose

The AI scheduler decides **what runs this tick** within fixed time and resource budgets: which agents perceive, which re-evaluate utility, which squads plan, how many rays and TQS queries execute, how many A-Life events are processed, how many tier changes happen. It guarantees a hard frame budget and a defined, graceful degradation order under overload.

## Responsibilities / Non-goals

**Responsibilities**: rates and staggering, priority-based work selection, budget accounting, overload degradation, fairness floor.
**Non-goals**: deciding behaviour; the scheduler only decides *when* systems run.

## Concepts

| Term | Meaning |
|---|---|
| **Rate** | Target frequency of a system per agent (perception 30 Hz, utility 5–10 Hz...) |
| **Stagger** | Spreading per-agent work across ticks (agent ID hash → phase) |
| **Relevance** | Priority score per agent (distance to players, visible to player, engaged, squad of player) |
| **Budget** | Time (ms) or count (rays, queries, events) per tick per system |
| **Cap** | Hard limit; above it work is deferred |
| **Fairness floor** | Work that is never degraded (engaged perception, emergency reactions) |
| **Overload step** | One rung of the degradation ladder |

## Data

### Default rates

| System | Near | Far | Very far |
|---|---|---|---|
| Snapshot ingest, spatial index | 60 Hz | tier rate | — |
| Perception (cognitive) | 30 Hz, two halves | squad-level 1–2 Hz | region events |
| Vision ray refresh | per pair, by stage (engaged 20–30 Hz … candidates 2–5 Hz) | 1–2 Hz centroid | — |
| Beliefs: tracks | 30 Hz | 1–5 Hz | summaries |
| Particle filter predict | 2–5 Hz | Gaussian only | — |
| Utility | 5–10 Hz + interrupts | 1–5 Hz | goals at events |
| HFSM | 60 Hz | 1–5 Hz (far program) | — |
| Squad sensors + HTN | 1–2 Hz + triggers | 0.5–1 Hz | events |
| Aim controller | 60 Hz (engaged) | sampled per shot | — |
| Daily life utility | 0.2–1 Hz | state only | abstract |
| LOD / relevance | 2–4 Hz | 2–4 Hz | — |
| A-Life | — | — | discrete events, budgeted |

### Budget table (AI thread, min spec, per tick)

| Slice | Avg ms | Peak ms |
|---|---|---|
| Ingest + index | 0.6 | 0.8 |
| Perception cognitive | 0.6 | 1.0 |
| Beliefs | 0.5 | 0.9 |
| Utility | 0.4 | 0.8 |
| HFSM near | 1.2 | 1.8 |
| Aim | 0.2 | 0.5 |
| Squad/HTN | 0.3 | 0.8 |
| Far tier | 0.9 | 1.2 |
| A-Life events | 0.6 | 1.0 (cap) |
| Other (jobs, daily life, hazards, LOD, commands, TQS orchestration) | 1.0 | 2.2 |
| **Total** | **~6.3** | **~11** |

Hard caps (rays 1,500/frame, TQS 32 queries/tick + emergency queue, etc.) are in [caps-and-degradation](../16-performance/caps-and-degradation.md).

## Runtime

### Staggering

```cpp
// Sketch — does agent A run system S this tick?
FORCEINLINE bool ShouldRun(uint32 AgentId, uint32 Tick, uint32 PeriodTicks)
{
    return ((AgentId * 2654435761u) + Tick) % PeriodTicks == 0;   // stable phase per agent
}
```

Interrupt events (damage, grenade, job assigned, target lost) bypass staggering for the affected agent.

### Priority selection for countable work

Rays and TQS queries use priority queues:

```
Priority = StageWeight × Threat × AngularSize × FocusBonus × Relevance
Classes:  Emergency (never deferred) > Engaged > Normal > Background
```

Each tick, the scheduler fills the budget in priority order; leftovers wait (aging raises priority so nothing starves).

### Time accounting

Every slice measures its elapsed time (cheap TSC reads). If a slice exceeds its peak, the scheduler records it; if the **total** tick is projected to exceed the budget, the degradation ladder engages for the next tick.

### Degradation ladder (shed in this order)

1. Defer **very-far A-Life events** (exact time catch-up later — harmless).
2. Lower **far-tier rates** (5 → 2 → 1 Hz).
3. Defer **low-priority TQS queries and rays** (latency grows for non-engaged agents).
4. Lower **perception refresh of low-relevance near agents** (not engaged, not visible to players).
5. Lower **daily life** re-evaluation rate.
6. **Demote** least relevant near squads to far (if over near cap).

**Never degraded (fairness floor)**: emergency hazard reactions, engaged agents' perception and aim, command emission, snapshot ingest.

The ladder releases steps one at a time when budget headroom returns (hysteresis: 30 ticks under 85% budget).

### Hardware presets

Caps and some rates scale with a detected/selected **AI quality preset** (min spec vs recommended vs server). The fairness floor is identical in every preset.

## Interfaces

| Reads | Writes |
|---|---|
| Relevance scores, per-slice timings, queue depths | Run sets per system per tick, current degradation step, telemetry counters |

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| `Sched.TickBudgetMs` | ms | 8 (avg target) / 11 (hard) | 6–14 |
| `Sched.DegradeEnterPct` | % of hard budget | 95 | 80–100 |
| `Sched.DegradeExitPct` | % | 85 | 60–95 |
| `Sched.DegradeExitTicks` | ticks | 30 | 10–120 |
| `Sched.AgingPerTick` | priority | +2% | 0–10% |

## Budgets

The scheduler's own cost ≤ 0.1 ms per tick.

## Failure modes & fallbacks

| Failure | Behavior |
|---|---|
| Sustained overload | Ladder at maximum step; telemetry `OverloadSustained`; trace capture |
| Starvation of low-priority work | Aging guarantees eventual execution; anomaly if a request waits > 2 s |
| Burst of interrupts (grenade storm) | Interrupts always run; other slices shrink first |

## Debugging

- AI perf overlay: per-slice ms vs budget bars, current ladder step, queue depths, agents per tier.
- Trace channel per slice (Unreal Insights).
- "Why didn't agent X perceive this tick?" → shows stagger phase and degradation step.

## Tests & KPIs

- Scale ladders (10→100→400 near, 500→1500 far, 5k records): p50/p99 tick time per slice vs budget.
- Property: fairness floor work always executes under any synthetic overload.
- KPI: overload step frequency on min spec telemetry (target: step ≥ 3 in < 1% of ticks).

## Modding

Mods cannot change rates or caps beyond presets; mod scripts have their own per-frame budget (0.3 ms min spec) enforced by the sandbox.

## Open questions

- Adaptive rates per agent from decision margins (re-evaluate utility faster when near-ties are frequent)?

## See also

[Threading](threading-and-frame-timeline.md) · [Budgets](../16-performance/budgets.md) · [Caps and degradation](../16-performance/caps-and-degradation.md) · [LOD tiers](../09-alife-lod/lod-tiers-and-relevance.md)
