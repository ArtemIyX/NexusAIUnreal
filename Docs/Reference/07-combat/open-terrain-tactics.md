---
title: Open-terrain tactics
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../04-decision/htn/squad-htn.md
  - ../06-spatial-reasoning/tactical-data-generation.md
  - ../06-spatial-reasoning/tqs/tqs-overview.md
  - ../05-squads-factions/platoon-coordination.md
related-adrs:
  - ../00-overview/decisions/adr-0003-htn-for-squads.md
---

# Open-terrain tactics

## Purpose

Solve the FEAR problem: planner AI that works in arenas but collapses in open terrain. Most of the
world is open (fields, hills, forests, villages, swamps, industrial). Target feel (decided):
**Tarkov/GAMMA brutal, patient and methodical, lethal fights at ~30–150 m, long range avoided**,
won by terrain and manoeuvre rather than trading shots across fields.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Tactical picture (squad sensors) | CQB room clearing (see `clear-building` domain) |
| Terrain features for tactics | Navigation algorithms (Recast provides paths) |
| Tactic library (HTN domains, summarized) | Platoon mechanics (platoon doc) |
| Terrain-specific adaptations, tempo, anti-exploit | |

## Concepts

### Decisions (from design interview)

| Topic | Decision |
|---|---|
| Group sizes | Squads 2–8 + multi-squad (platoon ~20–30) |
| Support assets | Snipers/DMR, machine guns, smoke & grenade launchers (no vehicles/mortars) |
| Long range | Avoid: close via dead ground or break contact; rare long-range shooting |
| Vs player sniping 300 m+ | Break LOS, close via dead ground, break contact, counter-snipe (by situation) |
| Patience | Patient & methodical |
| Terrain | Open/hills, forest, villages/ruins, swamp/water/industrial |

### Tactical picture (squad sensors, 1–2 Hz, beliefs only)

| Fact | Meaning |
|---|---|
| `ContactState` | None / Suspected / Contact / Engaged / Disengaging |
| `RangeBand` | CQB < 25, Short 25–75, Medium 75–200, Long > 200 m |
| `ThreatBearing` | Front/flank/rear + height advantage |
| **`FireSuperiority`** | −1…+1: our effective fire on them vs theirs on us |
| `ForceRatio` | Strength incl. MG/DMR vs estimated enemy |
| `SquadExposure` | Fraction of squad inside estimated enemy viewshed |
| `CoveredApproachExists` | Dead-ground/concealed corridor to enemy flank |
| `TerrainClass` | Open / Forest / Village / Swamp-Industrial |
| `EnemyPosture` | Static / moving / flanking / sniping |
| `Stalemate` | Time since meaningful change |

**Key rule:** manoeuvre only with fire superiority or outside enemy sight.

### Terrain features

Precomputed per tile: horizon data, crests & **military crests**, reverse slopes, **tree lines**,
**covered lines** (ditches, walls, hedges), **danger areas** (fields, roads, clearings, bridges),
key terrain, concealment density, movement cost classes.

Runtime: **estimated enemy viewshed** (coarse grid from enemy hypothesis modes, horizon,
buildings, foliage) → dead ground cells → **flank corridors** (exposure-aware paths using the
viewshed as cost layer).

New TQS items: `DeadGroundCorridor`, `TreeLineEdge`, `MilitaryCrest`, `CoveredLine`,
`SupportByFirePosition`, `FlankAngle`, `InEnemyViewshed`, `RangeToDesiredBand`,
`SmokeScreenPlacement` (wind-aware).

## Data

```cpp
// Sketch
struct FTacticalPicture {
    EContactState Contact; ERangeBand Range; float FireSuperiority, ForceRatio, SquadExposure;
    bool  bCoveredApproach; ETerrainClass Terrain; EEnemyPosture EnemyPosture; float StalemateSec;
};
```

## Runtime

### Tactic library (summary; details in HTN domain docs)

| Domain | Core idea | Doc |
|---|---|---|
| Movement to contact | Travelling / travelling overwatch / bounding overwatch by contact likelihood; route along covered lines; no skylining | [bounding-overwatch](../04-decision/htn/domains/bounding-overwatch.md) |
| Cross danger area | Bypass / observe-then-cross by pairs / smoke cross / wait for night or fog | [bounding-overwatch](../04-decision/htn/domains/bounding-overwatch.md) |
| React to contact | Reflexes → callouts → leader assesses picture → method | [combat-root](../04-decision/htn/domains/combat-root.md) |
| Gain fire superiority | Base of fire (MG sustained, UGL into cover), riflemen engage visible targets | [flank-assault](../04-decision/htn/domains/fix-and-flank.md) |
| **Fix and flank** | BOF fixes; manoeuvre via dead-ground corridor (flank angle 60–120°); shift/lift fire; assault; consolidate | [flank-assault](../04-decision/htn/domains/fix-and-flank.md) |
| Bounding advance | 3–5 s rushes, drop-and-roll, only with superiority or in dead ground | [bounding-overwatch](../04-decision/htn/domains/bounding-overwatch.md) |
| Defend / hold | Mutual support, sectors, MG enfilade, **reverse-slope defence**, alternate positions, early warning | [combat-root](../04-decision/htn/domains/combat-root.md) |
| **Counter-sniper** | Break LOS → triangulate (crack-thump, glint) → counter-snipe / close via dead ground / smoke & withdraw / break contact & report | [break-contact](../04-decision/htn/domains/break-contact.md) |
| Break contact | Smoke, peel back, rally point, consolidate, report | [break-contact](../04-decision/htn/domains/break-contact.md) |
| Ambush | Linear/L-shaped on likely routes (player profile, intel); patience; all fire at once | [ambush](../04-decision/htn/domains/ambush.md) |
| Search | Hypothesis search with overwatch after contact lost | [search](../04-decision/htn/domains/search.md) |
| Observe | Explicit operator: halt concealed, scan, listen (negative evidence) | [squad-htn](../04-decision/htn/squad-htn.md) |
| Feint (military) | Small element noise/fire on one side, main manoeuvre on the other | [flank-assault](../04-decision/htn/domains/fix-and-flank.md) |

### Hard rule: crossing open ground in contact

No element crosses open ground inside the enemy viewshed while in contact **without smoke or
fire superiority**. Enforced by the `MoveElement` operator (constraint, not weight).

### Terrain-specific adaptations

| Terrain | Adaptation |
|---|---|
| Open fields & hills | Dead-ground corridors, crest discipline, reverse slopes, no long bounds in open, wind-aware smoke |
| Forests & bushes | Sightlines 10–40 m → immediate assault or break; trunks = cover, foliage = concealment; tight file/wedge; listening halts; recon by fire |
| Villages & ruins | Move along walls/fences; buildings as overwatch/strongpoints; streets = danger areas; hand-off to `ClearBuilding` |
| Swamp/water/industrial | Water slow & loud (never caught in water under fire); reeds conceal; catwalks/pipes = overwatch; containers = cover clusters |

### Fire control

Sectors per member, target allocation; MG sustained by default, rapid only while manoeuvre moves;
UGL/grenades on enemies in cover; smoke placed from wind field with build-up timing; ammo
discipline; **shift/lift fire** and lane reservations so BOF never fires into manoeuvre lanes.

### Tempo & patience

```
OBSERVE → PREPARE → EXECUTE → CONSOLIDATE → (OBSERVE)
```

- Push only with advantage: fire superiority + force ratio + covered approach (or overwhelming surprise).
- Time is a resource: negative evidence and enemy movement reveal positions.
- **Anti-stall:** `Stalemate` timer escalates: flank attempt → smoke & reposition → call support → break contact (doctrine timers; military: minutes; bandits shorter but same hard rules).

### Anti-exploit

| Player exploit | AI response |
|---|---|
| Sniping from long range | Counter-sniper drill: vanish, flank, counter-snipe, or report & avoid |
| Kiting at long range | No chase into open; flank via dead ground or break contact |
| Camping a hilltop | Flank via dead ground, siege, call support, or avoid area (intel) |
| Shooting from deep foliage | Recon by fire, grenades, flank for better angle (foliage-aware TQS) |
| Waiting forever | Anti-stall escalation |
| Pre-aiming known bounds | Drop-and-roll to new spot, varied timing, smoke |

## Interfaces

| Direction | Data |
|---|---|
| In | Squad picture, influence maps, terrain features, enemy viewshed, ammo/morale |
| Out | HTN facts, jobs (`SupportByFire`, `Bound`, `SmokeScreen`, `CounterSnipe`, `Spot`, `Observe`, `Security`), lane reservations |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Desired engagement band | 30–150 m | doctrine |
| Fire superiority to manoeuvre | 0.3 | 0.1–0.6 |
| Flank angle | 60–120° | 45–135° |
| Bound duration | 3–5 s | 2–6 |
| Observe halt before danger area | 20–60 s | doctrine |
| Stalemate timer (military) | 180 s | 60–600 |
| Viewshed grid cell | 3 m | 2–4 |

## Budgets

Enemy viewshed and influence maps ≤ 0.4 ms avg worker time for engaged squads; squad sensors
included in squad budget.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No covered approach | Hold / gain superiority / break contact |
| Manoeuvre compromised | Go to ground, replan (switch roles, new corridor, break) |
| Smoke unavailable | Wait for superiority, bypass, or wait for conditions |

## Debugging

Tactical picture panel (superiority meter, range band, force ratio, stalemate timer); overlays:
enemy viewshed & dead-ground corridors, support-by-fire positions with angles, fire sectors &
lanes; platoon control measures.

## Tests & KPIs

- Invariant: no open-ground crossing in enemy viewshed under contact without smoke/superiority.
- Fix & flank angle 60–120°; manoeuvre exposure below threshold.
- BOF never fires into active manoeuvre lane.
- Stationary observers never skylined.
- Vs player sniper at 350 m: LOS broken ≤ 3 s; no rifleman fires beyond doctrine range.
- Stalemates escalate within doctrine timers; forest contacts don't stall at 15 m.
- KPIs: engagement range distribution, exposed time under fire, flank vs frontal outcomes, smoke correctness, counter-sniper outcomes.

## Modding

Doctrines, terrain class weights, TQS profiles and domains are data; new operators/sensors need C++.

## Open questions

- Night-specific doctrine variants (NVG-equipped squads) — covered partly by environment awareness.

## See also

- [Platoon coordination](../05-squads-factions/platoon-coordination.md)
- [Tactical data generation](../06-spatial-reasoning/tactical-data-generation.md)
- [Influence maps](../06-spatial-reasoning/influence-maps-and-viewsheds.md)
- [Engagement decision](engagement-decision.md)
