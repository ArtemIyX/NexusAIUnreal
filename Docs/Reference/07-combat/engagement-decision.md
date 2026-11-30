---
title: Engagement decision
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../02-perception/vision-detection-stages.md
  - ../03-memory-beliefs/tracks.md
  - ../05-squads-factions/attack-tokens-and-targeting.md
  - aim-model.md
related-adrs: []
---

# Engagement decision

## Purpose

Decide **whom** to shoot, **whether** to shoot, and **how** (aimed, suppressive, snap, recon by
fire, wallbang, warning, hold). Sits between beliefs/target allocation and the aim controller.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Target selection per agent (squad-aware) | Aim mechanics (aim model) |
| Fire mode selection | Trigger timing (trigger control) |
| ROE and friendly-fire lane checks (hard constraints) | Ballistics (ECS weapon system) |
| "Is it worth it" evaluation (reveal self vs hit chance) | |

## Concepts

### Target candidates

Hostile tracks at **Identified** or above, or tracks that attacked me. Never truth.

| Factor | Notes |
|---|---|
| Threat to me | Aiming at me, shot at me, close, strong weapon |
| Hit probability estimate | Visibility V, distance vs weapon effective range, target motion |
| Squad assignment | `AssignedTarget`, attack tokens |
| Commitment | Bonus for current target (switching costs re-acquisition) |
| Vulnerability | Reloading/healing window, wounded, exposed |
| Role | Overwatch keeps its sector, assault takes the closest |

### Fire modes

| Mode | When | Accuracy |
|---|---|---|
| **Aimed** | Identified target, ≥ 1 body point visible recently (VisPair) | Full aim model |
| **Snap / hip** | Point blank (< 5–8 m), surprise | Fast, large error, short bursts |
| **Suppressive** | Track known, no points visible, or squad `Suppress` job | Area at hypothesis mode, deliberate spread, ammo budget |
| **Recon by fire** | High suspicion in foliage, aggressive personality | Short bursts into likely spot |
| **Covering fire** | Squad job "cover me / cover the move" | Suppressive, time-boxed |
| **Blind fire** | Pinned, desperate | Over cover, huge error |
| **Wallbang** | Confident track (Visible/Recent, small σ) behind penetrable material, skilled | Aimed, penetration-aware |
| **Warning shot** | Wary state, doctrine allows | Deliberately off target |
| **Hold** | Hit probability too low or concealment more valuable | No fire |

## Data

```cpp
// Sketch
enum class EFireMode : uint8 { Hold, Aimed, Snap, Suppress, ReconByFire, Covering, Blind, Wallbang, Warning };

struct FEngagementChoice {
    uint32    TargetTrack;
    EFireMode Mode;
    uint8     PointIdx;       // for Aimed (from VisPair visible points only)
    FVector3f AreaCenter;     // for Suppress/Recon
    float     AreaRadius;
    uint16    AmmoBudget;
};
```

## Runtime

Evaluated by the engagement verbs (`Engage`, `Suppress`, `CoverFire`) at utility rate, with the
**hard rules first**:

```
1. ROE:        faction relation / stage (Recognized hostile or "attacked by") / wary rules
2. FF lane:    shot line vs believed ally + neutral positions (+ margin) → reject if blocked
3. Fairness:   Aimed requires a visible point tested within ~150 ms (VisPair)
4. Range:      doctrine engagement band; riflemen never trade shots beyond doctrine range
               (see open-terrain tactics — avoid long range)
5. Worth it:   P(hit) × value  vs  reveal cost (KnownToEnemy↑) + ammo cost
6. Mode pick:  utility within allowed modes
```

### Reveal cost

Firing raises `KnownToEnemy`. Skilled/cautious agents **shoot and move**; snipers relocate after
1–3 shots.

### Wallbang check

Physics port query: material stack along the line, total penetration loss for current ammo.
Rookies treat any cover as hard (no wallbang).

## Interfaces

| Direction | Data |
|---|---|
| In | Tracks, VisPairs, AssignedTarget, tokens, doctrine ROE, ammo, weapon class |
| Out | `FEngagementChoice` to aim controller + trigger control; `KnownToEnemy` updates |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Aimed point max age | 150 ms | 100–300 |
| Snap range | 6 m | 3–10 |
| Doctrine max rifle range (military) | 200 m | 100–300 |
| Suppression ammo budget per job | 1 mag / 1 belt burst | data |
| FF lane margin | 1.0 m | 0.5–2 |

## Budgets

Per evaluation ≤ 5 µs (cached facts); wallbang query ≤ 1 physics query.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No valid mode | Hold + reposition (TQS firing position) |
| FF lane blocked | Reposition or hold; never fire through ally |
| Target lost | Suppress last hypothesis if doctrine allows, else search |

## Debugging

Engagement record per shot decision: target scores, allowed modes, rejected reasons (ROE, FF,
fairness, range, worth), chosen mode.

## Tests & KPIs

- Property: aimed fire never without a recently visible point.
- Property: no fire through believed allies' lane.
- KPI: engagement range distribution (target 30–150 m), suppression ammo efficiency.

## Modding

Fire modes are fixed set; doctrine weights/ranges/ROE are data.

## Open questions

- Friendly-fire accident rate default (rare vs zero) per difficulty.

## See also

- [Aim model](aim-model.md) · [Trigger control](trigger-control.md) · [Difficulty and fairness](difficulty-and-fairness.md)
