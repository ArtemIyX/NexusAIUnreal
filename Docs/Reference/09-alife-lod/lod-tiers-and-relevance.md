---
title: LOD tiers and relevance
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../01-core-runtime/scheduler-and-budgets.md, records-and-persistence.md, tier-transitions.md]
related-adrs: [adr-0008-discrete-event-alife]
---

# LOD tiers and relevance

## Purpose

Defines the **simulation LOD tiers** (Near, Far, Very far), how each agent/squad is assigned to a tier from its
**relevance** to players, and how tier budgets are enforced. Simulation LOD is separate from **presentation LOD**
(rendering/animation), which is owned by the render/animation systems.

## Responsibilities / Non-goals

**Responsibilities**
- Compute relevance per squad (the unit of LOD) at 2–4 Hz.
- Assign tiers with hysteresis, minimum time-in-tier and per-tier capacity budgets.
- Pin squads that must not change tier (engaged with a player, mid-transition).
- Request transitions from `tier-transitions` (batched, spread over frames).

**Non-goals**
- Rendering / animation LOD (presentation axis).
- How promotion places agents (see `tier-transitions.md`).
- Streaming of world tiles (world streaming system); this doc only states constraints on it.

## Concepts

### Two LOD axes

| Axis | Controls | Driven by |
|---|---|---|
| **Simulation LOD** | Brain, perception, combat fidelity | Relevance to players (distance, engagement, audibility, LOS via optics) |
| **Presentation LOD** | Render, animation rate, IK, physics detail | Screen size / visibility |

A squad seen through a scope at 700 m needs presentation (render + simple animation) but may run a Far brain.
A squad 60 m behind a hill needs a Near brain (it may flank) but no rendering.

### Tiers

| Tier | Where | Brain | Body |
|---|---|---|---|
| **Near** | Close / engaged / perceivable in detail | Full stack (perception, beliefs, utility, HFSM, squad HTN) | Full ECS: movement, animation, weapons, physics |
| **Far** | Loaded world, not perceivable in detail | Squad HTN + utility at low rate, far HFSM program | Light ECS entity: position on nav, simple movement, sampled shots |
| **Very far** | Anywhere, incl. unloaded tiles | Squad goals on the world graph (discrete events) | No ECS entity — record only |

### Squad = unit of LOD

The whole squad changes tier together (centroid + extent). Stragglers farther than `SquadSplitDistance` from the
centroid are treated as a sub-group with their own relevance.

## Data

```cpp
// Sketch
enum class ESimTier : uint8 { Near, Far, VeryFar };

struct FRelevanceInput {
    float DistToNearestPlayer;      // centroid → closest player (m)
    bool  InPlayerViewCoarse;       // frustum × coarse occlusion (horizon/buildings)
    float OpticsZoomFactor;         // max zoom of any player looking toward squad (1 = none)
    bool  AudibleToPlayer;          // squad emitted sound events above player hearing threshold recently
    bool  EngagedWithPlayer;        // tracks/fire involving a player
    bool  IntentTargetsPlayerArea;  // e.g. hunting the player, bounty
    bool  Indoors;                  // uses indoor radii
};

struct FSquadLodState {
    ESimTier Tier;
    float    Relevance;
    uint32   TierEnterTick;
    bool     bPinned;               // engaged / mid-transition
    bool     bTransitionPending;
};
```

## Runtime

### Relevance score

```
Relevance = max over players p of
    DistanceTerm(dist_p, indoor)                     // 1 at 0 m → 0 at FarRadius
  × (InView ? 1 + OpticsBoost(zoom) : 1)
  + (Audible ? AudibleBonus : 0)
  + (EngagedWithPlayer ? +∞ (pin) : 0)
  + (IntentTargetsPlayerArea ? IntentBonus : 0)
```

Relevance is taken over **all players** (union) — co-op and dedicated servers use the same rule.

### Tier assignment with hysteresis

| Transition | Condition |
|---|---|
| VeryFar → Far | Relevance ≥ `FarPromote` **and** squad inside loaded area |
| Far → Near | Relevance ≥ `NearPromote` |
| Near → Far | Relevance < `NearDemote` (< `NearPromote`) for ≥ `MinTimeInTier` and not pinned |
| Far → VeryFar | Relevance < `FarDemote` for ≥ `MinTimeInTier` or squad leaves loaded area |

Example distances (outdoors): promote to Near at 200 m, demote at 280 m. Indoors radii are smaller.
Optics extend the promotion distance **along the view direction**.

### Capacity budgets

1. Sort candidates by relevance.
2. Fill Near up to `NearCap` (pinned first), then Far up to `FarCap`.
3. Over capacity → demote least relevant non-pinned squads.
4. Transitions are queued; at most `PromotionsPerFrame` executed (see `tier-transitions.md`).

### Streaming constraint

The Far tier must lie inside the loaded area (at least coarse collision + coarse nav). World streaming radius
must be planned together with `FarRadius`. If memory forces a smaller loaded radius, Far uses coarse nav +
heightfield and sampled shots use heightfield + foliage occlusion only.

## Interfaces

| Direction | Interface |
|---|---|
| In | Snapshot (player positions, view dirs, optics), squad records, sound-event log (audibility), track/engagement flags |
| Out | Transition requests → `tier-transitions`; tier field on records; scheduler rate tables per tier |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `NearPromote` / `NearDemote` (outdoor) | 200 / 280 | 100–400 | m |
| `NearPromote` / `NearDemote` (indoor) | 60 / 90 | 30–150 | m |
| `FarPromote` / `FarDemote` | 800 / 1000 | 400–1500 | m |
| `MinTimeInTier` | 10 | 3–30 | s |
| `NearCap` (client min spec) | 100 | 30–150 | agents |
| `FarCap` | 500 | 100–1500 | agents |
| `OpticsBoost` | 0.5 × (zoom − 1) | 0–4 | factor |
| `SquadSplitDistance` | 120 | 50–300 | m |
| `RelevanceRate` | 3 | 2–4 | Hz |

## Budgets

- Relevance manager: ≤ 0.2 ms avg / 0.4 ms peak on AI thread (includes transition bookkeeping).
- Per-squad relevance: ≤ 2 µs.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Near over capacity with all squads pinned | Allow temporary overshoot up to +20%, log anomaly, lower Near perception rate for least-relevant |
| Squad would promote but placement fails | Stay in current tier, retry next relevance tick (see transitions) |
| Oscillation at tier boundary | Hysteresis + `MinTimeInTier`; anomaly detector counts flips/min |
| Player teleports (respawn, fast travel) | Mass re-evaluation; transitions spread over frames, nearest first |

## Debugging

- Overlay: squads coloured by tier, relevance value, pinned flag, promotion/demotion rings per player.
- Transition log with reason (distance, view, audible, engaged, capacity).
- Counters: agents per tier, transitions per second, capacity overshoot.

## Tests & KPIs

- Property: a pinned (engaged) squad never demotes.
- Scenario: player walks in a line; each squad promotes before entering player perception range and demotes
  after leaving; flips per squad ≤ 1 per pass.
- Scenario: scope zoom toward a distant squad promotes it (presentation + Far/Near as configured).
- Capacity: 200 squads around player → Near never exceeds cap except allowed overshoot.
- KPIs: tier flips/min, average promotion lead distance vs player perception range, overshoot frequency.

## Modding

Mods may override tier radii/caps per game mode via config, but not the pinning rules.

## Open questions

- Should presentation LOD feed relevance (on-screen squads get a bonus), or stay fully independent?

## See also

- `tier-transitions.md`, `far-tier.md`, `discrete-event-simulation.md`
- `01-core-runtime/scheduler-and-budgets.md`, `16-performance/budgets.md`
