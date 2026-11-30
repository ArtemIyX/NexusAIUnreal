---
title: Platoon (multi-squad) coordination
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - squads-and-elements.md
  - communication-and-leadership.md
  - ../07-combat/open-terrain-tactics.md
related-adrs:
  - ../00-overview/decisions/adr-0003-htn-for-squads.md
---

# Platoon (multi-squad) coordination

## Purpose

Coordinate **2–4 squads (~20–30 agents)** for faction offensives, raids, base defence, cordon
and search, and big hunts. A platoon HTN above squads posts **squad-level jobs**; squads claim
them like soldiers claim jobs. This is how open-terrain fights get real fix/flank/reserve
structure at larger scale.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Platoon HTN domains (attack, defend, cordon, pursuit, relief, raid) | Individual behaviour |
| Platoon picture (fused squad reports via radio) | Squad-internal tactics |
| Control measures: phase lines, rally points, boundaries, objectives | Strategic faction planning (A-Life goals) |
| Route and fire-lane deconfliction across squads | |
| Reserve commitment | |

## Concepts

| Term | Meaning |
|---|---|
| Platoon | Temporary grouping of squads for an operation |
| Squad-level job | `SupportByFire(obj)`, `Flank(obj, corridor)`, `Reserve(point)`, `Cordon(exit)`, `Search(area)` |
| Phase line | Sync point ("Squad B at phase line Green") |
| Boundary | Area split between squads; prevents crossing fire |
| Reserve | Squad held back, committed on stall or opportunity |

## Data

```cpp
// Sketch
struct FPlatoonRecord {
    uint32 Id; uint16 Faction;
    TArray<uint32, TFixedAllocator<4>> Squads;
    FPlatoonPlan Plan;                  // HTN plan + method trace
    TArray<FControlMeasure> Measures;   // phase lines, rally points, boundaries, objective sectors
    FPlatoonPicture Picture;            // fused, delayed by radio latency
    bool  bRadioNet;                    // false → squads independent
};
```

## Runtime

### Domains

```
PlatoonAttack(objective)
  → AssignSquads(Fix=A, Flank=B, Reserve=C)
  → A: SupportByFire(objective)
  → B: Flank via wide corridor (300–500 m around)
  → C: Hold at rally point
  → Sync: PhaseLine(B, Green)
  → B assault → A ShiftFire/LiftFire → C commit if B stalls or success exploitable
PlatoonDefend(area)
  → Sectors per squad, mutual support between squad positions, outposts, reserve
CordonAndSearch(area)
  → Cordon squads on exits (overwatch), search squad sweeps with hypothesis search
Pursuit / Relief / Raid
```

### Coordination mechanisms

- **Radio required.** No radio net → squads revert to independent behaviour.
- **Platoon picture** built from squad reports with radio latency.
- **Fire lanes and routes** reserved at platoon scope (shared reservation table), so squad A
  cannot fire into squad B's manoeuvre lane.
- **Reserve commitment rules:** attacking squad stalled (stalemate timer), casualties > X,
  opportunity (enemy retreating).

### LOD

Away from the player, platoon operations run at far / very far tier (statistical combat with
terrain modifiers). Near the player, full. Promotion mid-operation uses "join fight in progress"
rules (A-Life).

## Interfaces

| Direction | Data |
|---|---|
| In | Faction A-Life goals (offensive, defend base, hunt player), squad reports |
| Out | Squad-level jobs, control measures, lane reservations |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Platoon tick | 0.5 Hz | 0.2–2 Hz |
| Max squads | 4 | 2–6 |
| Reserve commit stall timer | 90 s | 30–300 s |
| Phase line wait timeout | 120 s | 30–600 s |

## Budgets

≤ 0.1 ms per platoon tick; few platoons active near the player at once (≤ 2).

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Phase line never reached | Timeout → replan (reserve commit or abort) |
| Squad destroyed | Re-task remaining, possibly downgrade to squad-level tactics |
| Radio lost | Squads independent; platoon record dissolves after timeout |

## Debugging

Platoon map overlay: control measures, squad tasks, lanes, picture vs truth.

## Tests & KPIs

- Invariant: no squad fires into another squad's active manoeuvre lane.
- Scenario: reserve commits when the flank stalls beyond timer.
- KPI: platoon sync success rate, operation outcomes vs statistical calibration.

## Modding

Platoon domains and doctrine weights are data; new operators need C++.

## Open questions

- Platoons that include the player's squad (allied offensives) — intent inference at platoon level.

## See also

- [Open-terrain tactics](../07-combat/open-terrain-tactics.md)
- [Squads and elements](squads-and-elements.md)
- [Tier transitions](../09-alife-lod/tier-transitions.md)
