---
title: Creature locomotion and navigation needs
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../06-spatial-reasoning/path-cost-profiles.md, ../08-movement-animation/intents-and-body-channels.md, archetypes.md]
related-adrs: []
---

# Creature locomotion and navigation needs

## Purpose

State what creature locomotion types require from navigation and movement: quadrupeds with jumps, climbers, fliers, burrowers and phasing. Navigation is a Recast-based service behind the nav port — the AI consumes **paths and corridors**, not algorithms. This doc defines requirements, request variants, verbs and fallbacks.

## Responsibilities / Non-goals

**Responsibilities**: locomotion requirements per type; path request variants; movement intents; traversal links for creatures; interior size gating and door breaking; LOD behaviour.
**Non-goals**: navmesh/SVO generation internals.

## Concepts

### Quadrupeds

- Separate navmesh per **agent size**: `quad_small` (dogs, rats), `quad_medium` (wolves, boars), `quad_large` (bears, big mutants).
- **Jump links** per species capability (gap length, height up/down), generated like human vault links and reserved one user at a time.
- Gaits: stalk crawl, walk, trot, gallop; turn radius grows with speed.
- Lunges/charges are root-motion actions with motion warping (targets from prediction).

### Climbers

- **Surface graph**: wall and ceiling patches generated from geometry in interiors, cliffs and trees, linked to the ground navmesh via transition links.
- Paths can mix floor → wall → ceiling; movement is surface-aligned (gravity relative to surface normal).
- Drop attacks use ceiling points above predicted target position.

### Fliers

- Outdoors: **altitude layers** (e.g. 5 / 15 / 40 m above heightfield) + local obstacle avoidance — cheap 2.5D.
- Interiors/caves: **sparse voxel octree** built only for tiles where fliers exist.
- Dives are committed attacks with recovery windows.

### Burrowers

- Move on ground navmesh **projected underground**, ignoring surface obstacles, restricted to **soft-ground materials** (material map).
- Emerge only at valid surface points; underground = invisible + tremor emission.

### Phasing / teleport (anomalous)

- Rule-based destination: navmesh point within range, physics-validated (not inside geometry).
- **Tell before reappearance**: shimmer and sound at destination.

### Interiors

- Size gates portal/door access. Large creatures cannot enter; some **break doors** (destructible door entities); others wait outside (`SiegeExit` pack method).
- Indoor species (rats, climbers, ambushers) use rooms, vents and ceilings.

## Data

```cpp
// Sketch
enum class ELocomotion : uint8 { Quadruped, Biped, Climber, Flier, Burrower, Phaser };

struct FLocomotionCaps {
    ELocomotion Mode; FName NavAgent;          // "quad_small", "quad_large", "climber", "flier"
    float MaxSpeed, TurnRadiusAtMax;
    float JumpGap, JumpUp, JumpDown;
    bool  CanBreakDoors; ESizeClass Size;
    float BurrowSpeed; float PhaseRange;
    TArray<float> FlightLayers;
};

struct FPathRequest {                          // via INavQuery port, ticketed
    FName NavAgent; FVector3f From, To;
    ECostProfile Cost;                         // MinExposure, Sneak, Downwind, Territory, SoftGroundOnly
    ELocomotion Mode;
};
```

## Runtime

```cpp
// Sketch
FTicket RequestCreaturePath(const FLocomotionCaps& L, FVector3f From, FVector3f To, ECostProfile Cost, FAIPorts& P) {
    switch (L.Mode) {
    case ELocomotion::Burrower: return P.Nav->FindPath({L.NavAgent, From, To, ECostProfile::SoftGroundOnly, L.Mode});
    case ELocomotion::Flier:    return P.Nav->FindFlightPath(From, To, L.FlightLayers);
    case ELocomotion::Phaser:   return P.Nav->FindPhaseDestination(From, To, L.PhaseRange);
    default:                    return P.Nav->FindPath({L.NavAgent, From, To, Cost, L.Mode});
    }
}
```

- **Downwind cost profile** for stalking uses the wind field (approach with the wind blowing from target to stalker).
- Path following in ECS with locomotion-specific controllers; corridors updated locally.
- Jump/transition links handed to the traversal system with motion warping; `InTraversal` flag in snapshot.
- Failed link (blocked) → `PathBlocked` → verb fallback (alternate route, break door, wait).

### Verbs

| Verb | Use |
|---|---|
| `MoveCreature(path, gait)` | General movement |
| `Stalk(target)` | Downwind, low exposure, crawl gait |
| `Lunge/Charge(target)` | Root-motion attack moves |
| `ClimbTo(surfacePoint)` | Climber transitions |
| `DiveAt(target)` | Flier attack |
| `BurrowTo(point)` / `Emerge` | Burrower |
| `PhaseTo(point)` | Teleport with tell |
| `BreakDoor(door)` | Heavies |

## Interfaces

Reads: nav port paths/corridors, wind field, material map, door states. Writes: movement intents, traversal reservations, tremor/footstep stimuli, door damage.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Wolf jump gap | m | 3 | 1–6 |
| Boar charge turn radius | m | 6 | 3–12 |
| Flier altitude layers | m | 5/15/40 | — |
| Burrow speed | m/s | 3 | 1–8 |
| Phase max range | m | 15 | 5–40 |
| Door break time (bear) | s | 3 | 1–10 |

## Budgets

Path requests within nav port budget; SVO built only in tiles with fliers; surface graph only in tiles with climbers.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No path for size class | Wait/patrol perimeter, `SiegeExit` |
| SVO missing | Flier stays outdoors |
| No soft ground route | Burrower surfaces and walks (if able) or stays |
| Phase destination invalid | Retry shorter range, else walk |

## LOD notes

Far tier: kinematic corridor following, links as time cost; very far: travel on world graph with species speed and terrain restrictions.

## Debugging

Locomotion mode overlay, surface graph view, altitude layer, burrow path ghost, link reservations.

## Tests & KPIs

- Large creatures never path through doors smaller than size class.
- Burrowers only travel under soft ground.
- Phase always preceded by destination tell.
- KPIs: path failure rate by locomotion, door-break frequency.

## Modding

Species declare locomotion caps + nav agent type; new agent types require nav configuration.

## Open questions

- Swimming creatures in swamps?

## See also

[archetypes.md](archetypes.md), [melee-and-grabs.md](melee-and-grabs.md), [pack-behaviour.md](pack-behaviour.md)
