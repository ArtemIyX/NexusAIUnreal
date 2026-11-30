---
title: Tier transitions (promotion and demotion)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [lod-tiers-and-relevance.md, records-and-persistence.md, ../06-spatial-reasoning/tqs/tqs-overview.md]
related-adrs: [adr-0008-discrete-event-alife]
---

# Tier transitions

## Purpose

Moving squads between Near, Far and Very far **without pop-in, teleporting, inventory changes or broken
fights**. Promotion is the most delicate step.

## Responsibilities / Non-goals

**Responsibilities**
- Demotion: compress state, snap to graph.
- Promotion: catch up, invisible placement, materialize body/inventory/mind, join fights in progress.
- Batching: max N transitions per frame; ECS add/remove components in deferred mode.

**Non-goals**
- Deciding *when* to transition (`lod-tiers-and-relevance.md`).

## Concepts

The squad is the unit. Intent is the bridge. Placement must be **invisible to every player**.

## Runtime

### Demotion

**Near → Far**
- Drop VisPairs, collapse particles → Gaussians, drop aim state.
- Map current HFSM state → intent (`Combat.TakeCover` → `HoldPosition` + threat track).
- Path → corridor. Never while engaged with a player (pinned).

**Far → Very far**
- Snap to world graph: nearest node/edge + progress consistent with intent (**do not move them**).
- Compress memory; remove ECS entity; record persists.
- Ongoing far fight → statistical fight carrying casualties/ammo/morale.
- Unremarkable creatures merge into population records.

### Promotion

```
PromoteSquad(S, Now):
  1. Catch up       graph position + activity at Now (function of time; no ticking)
  2. Target area    world position from graph position (edge progress → point; slot → refined slot pos)
  3. Placement      per member TQS "MaterializePoint":
                      near target area, on navmesh, plausible for activity (in slot / along road),
                      formation spacing, NOT visible to any player, not in geometry/anomalies
                    no valid point → delay (retry next tick) or point further back on route behind occluder
  4. Body           create/extend ECS entity (add components, deferred, batched);
                    concrete inventory (generate from seed once, store); wounds from health;
                    equipment state from activity (weapon slung at campfire)
  5. Mind           HFSM enters state mapped from intent (Travel → MoveAlong; slot → activity subtree)
                    tracks re-inflated with large σ; recent region events → episodes
  6. Presentation   fade only if outside view (never visible pop); animation starts mid-loop
```

### Join a fight in progress

- Apply current casualties/ammo/morale.
- Survivors placed **in cover facing each other** (TQS cover vs each other's positions).
- Mutual tracks initialized (no re-detection from zero).
- Corpses placed for fight so far.

### Pop-in guards

- Promotion radius > player perception range for context (fog, night, terrain, indoors).
- Extended along view direction with optics.
- Placement invisible to players or promotion waits.
- Far-tier sound emission → players usually hear squads before seeing them.

## Data

```cpp
// Sketch
struct FTransitionRequest {
    uint32   Squad;
    ESimTier From, To;
    float    Priority;          // relevance; pinned/engaged first
    uint16   RetryCount;
    uint64   RequestedAt;
};

struct FMaterializeResult {
    bool bSuccess;
    TArray<FVector3f, TFixedAllocator<8>> Positions;
    TArray<FQuat4f,   TFixedAllocator<8>> Rotations;
    uint8 FailReason;           // VisibleToPlayer, NoNav, SlotTaken, InHazard
};
```

## Interfaces

| Direction | Interface |
|---|---|
| In | Transition requests, records, TQS, snapshot (player eyes) |
| Out | ECS component add/remove (deferred), AI pool allocations, record write-back |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `PromotionsPerFrame` | 1 squad (≤ 8 agents) | 1–4 | squads |
| `PlacementRetryTicks` | 10 | 1–60 | ticks |
| `MaxPromotionDelay` | 5 | 1–30 | s |

## Budgets

- Promotion of one squad ≤ 0.3 ms AI thread + placement queries on workers; ECS archetype moves batched.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No invisible placement | Delay; after `MaxPromotionDelay`, place further back along route; log |
| Slot occupied by another squad | Choose alternate slot / adjacent area |
| ECS add fails (pool full) | Stay Far; overload counter |

## Debugging

- Transition log: reason, placement query results, visibility checks, delay count.
- Anomaly: placement visible to player (must be 0), inventory mismatch (must be 0).

## Tests & KPIs

- Promotion never inside any player's view (VisPair check from player eyes) — property test.
- Inventory unchanged across 100 transitions.
- Join-in-progress: casualties equal before/after.
- KPI: promotion delay distribution, placement failures.

## Modding

Placement query weights are data; rules are fixed.

## Open questions

- Fade vs no-fade for presentation in multiplayer (different players' views).

## See also

- `lod-tiers-and-relevance.md`, `far-tier.md`, `records-and-persistence.md`, `01-core-runtime/ecs-contract.md`
