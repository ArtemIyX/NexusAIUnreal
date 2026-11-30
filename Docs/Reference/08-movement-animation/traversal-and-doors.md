---
title: Traversal and doors
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../06-spatial-reasoning/nav-links.md, ../06-spatial-reasoning/cqb-room-portal-graph.md]
related-adrs: []
---

# Traversal and doors

## Purpose

Executes nav links (vault, climb, jump, drop, ladder, window, crawl, door, breach) as **root-motion actions with motion warping**, with real time cost and a **vulnerability window**, and defines door handling for travel, tactical entry and CQB breaching. The same traversal system serves the player and the AI, so capabilities and timings are identical.

## Responsibilities / Non-goals

**Responsibilities**
- Execute traversal actions from link metadata (`FTraversalDef`), including warping to exact link endpoints.
- Manage link reservations during traversal; release on completion or interrupt.
- Report traversal state and flags in the body snapshot.
- Door verbs and door state transitions; sound emission for door events.
- Creature traversal actions (species jumps, climb transitions, burrow/phase) with tells.
- Far-tier traversal as time cost.

**Non-goals**
- Link detection and metadata (see [../06-spatial-reasoning/nav-links.md](../06-spatial-reasoning/nav-links.md)).
- Room/portal graph and sound tables (see [../06-spatial-reasoning/cqb-room-portal-graph.md](../06-spatial-reasoning/cqb-room-portal-graph.md)).
- CQB tactics (squad HTN `ClearBuilding`).

## Concepts

| Term | Meaning |
|---|---|
| Traversal action | Root-motion animation that moves the capsule across a link |
| Motion warping | Adjusts animation root motion so start/end match link endpoints |
| Vulnerability window | Period with `CanFire=false`, reduced perception |
| Door modes | Normal, Crack (slow partial open + peek), Kick, Breach (tool/explosive) |

## Data

Sketch:

```cpp
struct FTraversalDef {                 // data per link type × body type
    ELinkType Type; FAnimSetRef Anims;
    float BaseTime; float Vulnerability;      // 0..1
    uint8 CollisionMode;                       // Full, CapsuleShrunk, Disabled (short)
    uint16 RequirementFlags;                   // checked again at start (state may have changed)
    TArray<FSignatureRef> Tells;               // sounds/visuals (creatures: scrape, dust, shimmer)
};

struct FTraversalState {               // ECS component
    uint32 LinkId; float T01; uint8 Phase;     // Enter, Main, Exit
    FVector3f WarpStart, WarpEnd; uint32 ReservationId; uint32 IntentId;
};

enum class EDoorState : uint8 { Closed, Open, Locked, Broken };
struct FDoor { EDoorState State; float OpenAngle; uint16 PortalId; uint32 NavLinkId; uint8 Material; };
```

## Runtime

### Traversal execution

1. Path follower reaches link start → **reserves link** (lease = BaseTime + margin) → hands to traversal system (ECS).
2. Requirements re-checked (wounds, encumbrance, stance may have changed) → fail → `PathBlocked` with reason.
3. Root-motion action with **motion warping** to `WarpStart` / `WarpEnd`; capsule follows animation; collision mode per link type.
4. During traversal: `InTraversal=true`, `CanFire=false`, perception reduced (head moves with animation) → vulnerability window; path costs already include it (exposure-weighted link cost).
5. Exit phase: completion flag with echoed IntentId → path following resumes; reservation released.
6. On interrupt (damage stagger, death, hazard): `Exit` **always** restores state, releases reservation, places capsule at nearest valid nav position.

### Doors

Doors are physical ECS objects with state (Closed, Open, Locked, Broken), emitting sound events (open, close, creak, kick, breach). State changes update the nav link cost/enabled flag and the portal sound tables within one frame.

| Situation | AI handling | Verb |
|---|---|---|
| Travel | Open, pass, close or leave open (personality, doctrine) | `OpenDoor(Normal)`, `CloseDoor` |
| Tactical | Open slowly, peek through gap, slice the pie | `OpenDoor(Crack)` + look/aim intents |
| CQB breach | Stack up, kick/open, grenade/flashbang, enter | `OpenDoor(Kick)` / `BreachDoor(tool)` |
| Locked | Alternate route, breach if tools and doctrine allow, or give up | `BreachDoor` or re-path |
| Player holds door | `PathBlocked` → shoot through if penetrable, grenade, reroute | verb fallback |
| Creatures | Most can't open doors; heavies may break them; others wait outside | species traversal |

Door verbs are **interactions**: they need hands free or weapon in one-hand mode (hands channel), take animation time and emit sounds that propagate through the portal graph (the player hears doors opening).

### Creature locomotion links

Species jump links, climb-surface transitions (floor ↔ wall ↔ ceiling), burrow entry/exit and phasing destinations are traversal actions too, each with **tells** (scraping above, dust falling, ground bulge, shimmer at destination) defined in `FTraversalDef.Tells` for readability.

### Far tier

Links cost time only: agent moved across after `BaseTime`. Agents visible through optics (presentation LOD) use simplified traversal animation.

## Interfaces

| Direction | Interface |
|---|---|
| In | Move intents (path corridors include link ids), door verbs (action intents) |
| In | Link metadata and reservations; door ECS state |
| Out | Snapshot flags: `InTraversal`, `CanFire`, completion with IntentId, `PathBlocked(reason)` |
| Out | Sound events (doors, traversal noise), door state events → nav + sound tables |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Vault time | 0.75 s | 0.6–0.9 |
| ClimbHigh time | 1.4 s | 1.0–2.0 |
| Window climb | 1.5 s | 1.2–1.8 |
| Door normal open | 0.6 s | 0.4–0.8 |
| Door crack open | 0.8 s | 0.6–1.2 |
| Kick | 0.7 s | 0.5–1.0 |
| Reservation margin | 0.5 s | 0.2–1.0 |

## Budgets

- Traversal bookkeeping ≤ 1 µs per agent per frame (ECS).
- Animation cost is game-side.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Landing blocked mid-traversal | Abort to start; link temporarily disabled for this agent (cooldown) |
| Interrupted (damage, stumble) | Exit restores state, releases link |
| Door jammed by physics prop | Door state Blocked → `PathBlocked(Door)`; verb tries Kick or reroute |
| Requirements changed (new leg wound) | Fail before start, re-path without link |

## Debugging

Link phase, warp targets, reservation holder, door state and angle, sounds emitted, vulnerability window timeline per agent.

## Tests & KPIs

- Each link type traversable in fixtures; reservation always released (property, including random interrupts).
- Door state change updates sound attenuation within one frame.
- Leg-wounded agents never start vault/jump (scenario).
- KPI: traversal failures, time spent in vulnerability windows during combat, door-related path blocks.

## Modding

New traversal types: `FTraversalDef` + animation set (data); new door materials and sounds as data.

## Open questions

- Should AI ever close doors behind them tactically (to slow pursuers) — doctrine flag?

## See also

[../06-spatial-reasoning/nav-links.md](../06-spatial-reasoning/nav-links.md), [../06-spatial-reasoning/cqb-room-portal-graph.md](../06-spatial-reasoning/cqb-room-portal-graph.md)
