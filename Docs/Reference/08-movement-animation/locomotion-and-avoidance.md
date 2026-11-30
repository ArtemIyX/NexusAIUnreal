---
title: Locomotion, path following and local avoidance
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [intents-and-body-channels.md, ../06-spatial-reasoning/path-cost-profiles.md]
related-adrs: []
---

# Locomotion and avoidance

## Purpose

Turns a move intent (path corridor + gait + stance) into human-like motion on the ECS side: corridor following, kinematic limits, arrivals with pose, and local avoidance. Lives in **Flecs systems**, not on the AI thread, to avoid per-step cross-thread round trips.

## Responsibilities / Non-goals

**Responsibilities:** corridor following (via `INavQuery` corridor utilities), steering, kinematics, arrivals, avoidance, narrow-passage queuing, formation offsets, `PathBlocked` reporting.
**Non-goals:** path search (Recast), choosing destinations (AI/TQS).

## Path following

- Corridor from the nav provider (poly sequence + link ids). Look-ahead target via string pulling (provider utility).
- Local corridor optimisation and **local re-path** within a small radius when blocked (provider utilities). If that fails → snapshot flag `PathBlocked`; the verb decides.

## Human kinematics (shared with player)

| Limit | Depends on |
|---|---|
| Max speed | Gait, stance, encumbrance, leg wounds, stamina, surface (mud, water depth), slope |
| Accel / decel | Gait, weight, surface |
| Turn rate / min radius | Gait (sprint can't turn sharply) |
| Strafe / backpedal | Speed multipliers (backpedal ~0.6) |
| Stamina | Sprint drains; exhausted → forced jog, breathing sound, aim penalty |

## Arrival

Precise stops for cover and slots: decelerate over a distance, arrive at a point with facing and pose; motion warping on the stop animation absorbs error. Cover arrival blends into a cover-entry action (root motion, warped to cover point position/normal).

## Local avoidance

- **ORCA/RVO** among near-tier agents. The player is a **non-reciprocal** obstacle (never pushed).
- Priority by urgency: sprinting to cover beats walking to patrol.
- **Narrow passages:** door/corridor nav-link reservations, one at a time; others queue or stack up.

### Decision A: movement-only grid in Flecs

Avoidance, swarm boids and swarm contact damage run in Flecs systems and need neighbour queries **without** touching the AI thread. Flecs keeps a **small movement-only grid** (positions, radii, velocity, flags) rebuilt each frame. The AI keeps its own rich spatial index (factions, tracks, listeners, cover). Duplication is accepted for zero cross-thread coupling.

Sketch:

```cpp
struct FMovementGridEntry { FVector3f Pos; FVector3f Vel; float Radius; uint32 Entity; uint8 Flags; };
// Flecs system: BuildMovementGrid (PreUpdate) → ORCA system → Swarm boids system (Update)
```

## Far tier

Kinematic corridor follow, simple separation, no ORCA, no animation, traversal links as time cost only.

## Data

Sketch:

```cpp
struct FLocomotionState {          // ECS component
    FPathCorridorHandle Corridor; EGait Gait; EStance Stance;
    FVector3f DesiredVel; float Stamina; uint32 MoveIntentId;
    uint8 Phase;                   // Following, Arriving, Traversal, Stopped, Blocked
};
```

## Parameters

| Parameter | Default |
|---|---|
| ORCA neighbours | 8 |
| ORCA time horizon | 1.5 s |
| Local re-path radius | 10 m |
| Arrival decel distance | gait-based 0.5–3 m |

## Budgets

Movement + avoidance for 100 near: ~0.5–1 ms on Flecs threads (game budget, not AI budget). Movement grid build ≤ 0.1 ms.

## Failure modes

| Failure | Fallback |
|---|---|
| Stuck (speed ≈ 0 with intent) | After 2 s → `PathBlocked`; anomaly detector logs |
| Agents deadlocked in a doorway | Link reservation + priority yields; timeout → one re-paths |

## Debugging

Corridor, look-ahead point, desired vs actual velocity, ORCA velocity, reservations at narrow passages.

## Tests & KPIs

- Player never displaced by AI (property).
- Doorway throughput test: N agents through one door without deadlock.
- KPI: stuck rate, arrival precision.

## See also

[formations.md](formations.md), [traversal-and-doors.md](traversal-and-doors.md), [../06-spatial-reasoning/nav-links.md](../06-spatial-reasoning/nav-links.md)
