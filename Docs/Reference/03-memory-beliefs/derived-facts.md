---
title: Derived facts catalogue
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [memory-overview.md, ../01-core-runtime/blackboard-layout.md, ../01-core-runtime/condition-vm.md]
related-adrs: [adr-0004-dual-utility-selection]
---

# Derived facts catalogue

## Purpose

Decision layers never walk tracks or particles. The belief system and squad sensors **derive facts** each tick (cached, dirty-only) and write them to the blackboard / squad world state through cooked offsets. This document is the catalogue of facts across all topics. The generated `reference/facts-and-blackboard-keys.md` is the authoritative list once code exists.

## Responsibilities / Non-goals

**Responsible:** fact definitions, sources, rates, units, ranges.

**Not responsible:** how facts are used (utility, HTN, HFSM conditions, TQS).

## Concepts

- **Agent facts** → agent blackboard. **Squad facts** → squad world state. **Faction facts** → faction intel.
- Each fact: name, type, unit, range, source, update rate, scope.
- Facts are **belief-derived** only; facts about self (own ammo, health) come from the snapshot of the agent's own body, which is allowed.
- Physical units, absolute ranges (no relative normalization).

## Data

```cpp
// Sketch — cooked descriptor
struct FFactDef {
    FName   Name;
    EFactType Type;        // Bool, Float, Int, Vec3, Handle, Enum
    EFactScope Scope;      // Agent, Squad, Faction
    float   Min, Max;      // for floats, physical units
    uint8   RateClass;     // PerTick, Perception30, Low5, Event
    uint16  Offset;        // cooked blackboard offset
};
```

## Catalogue

### Threat and combat (agent)

| Fact | Type / unit | Source |
|---|---|---|
| `PrimaryThreat` | handle (track) | Highest-importance hostile track |
| `ThreatDistance` | m | Track mean / nearest mode |
| `ThreatDirection` | vec3 | Track |
| `ThreatVisibleNow` | bool | VisPair / track Visible |
| `TimeSinceSeen` | s | Track |
| `ThreatUncertainty` | m | σ or particle spread |
| `ExpectedReappearPoint` | vec3 | Particle filter |
| `RearThreatProbability` | 0–1 | Particle mass behind |
| `UnexplainedGunfireNear` | bool | Percepts not associated with friendlies |
| `EnemyVulnerableWindow` | 0–1 decaying | Reloading / Healing flags |
| `EnemyCountEstimate` | int | Distinct confident hostile tracks (can be wrong) |
| `KnownToEnemy` | 0–1 | They shot at me / I was in their probable view |
| `ExposureToThreats` | 0–1 | Cover mask vs hypotheses |
| `ThreatClosingSpeed` | m/s | Track velocity toward me |
| `HitProbabilityEstimate` | 0–1 | Aim model × VisPair V |
| `InWeaponRange` | 0–1 | Distance vs weapon band |
| `AttackTokenHeld` | bool | Squad tokens |
| `Suppression` | 0–1 | Near misses decaying |

### Self (agent, from own body snapshot)

`HealthPct`, `BleedingRate`, `PainLevel`, `MagFraction`, `SpareMags`, `HasSidearm`, `HandsState`, `Stance`, `StaminaPct`, `InCover`, `HasMeds`, `HasGrenades`, `HasSmoke`, `HasFlashbang`, `Encumbrance`.

### Spatial (agent / squad)

| Fact | Source |
|---|---|
| `DangerAtMyPosition`, `DangerAtObjective` | Danger map |
| `CoverAvailable` | TQS cached |
| `RoomCleared(room)` | Cleared map |
| `InBuilding`, `RoomId` | Nav area tags |
| `TerrainClass` | Tile tags (Open/Forest/Village/Swamp-Industrial) |

### Hazards and environment (agent)

| Fact | Unit |
|---|---|
| `InHazard(type)` / `HazardSeverity` | enum / 0–1 |
| `ImminentHazard` | bool |
| `TimeToEffect` / `TimeToEscape` | s |
| `EscapeAvailable` | bool |
| `HazardOnCurrentPath` | bool |
| `LightLevelHere` | lux-normalized 0–1 |
| `VisibilityRange` | m (fog, night) |
| `NoiseFloorEnv` | dB |
| `EmissionCountdown` | s |
| `ShelterReserved` | bool |
| `RadDose` | Sv-normalized |
| `GasProtected` | bool |

### Morale and psychology (agent)

| Fact | Notes |
|---|---|
| `Stress` | 0–1, physiological |
| `Fear` | 0–1 |
| `Morale` | 0–1 |
| `MoraleState` | Steady / Shaken / Pinned / Wavering / Broken |
| `Anger` | 0–1 |
| `CourageVsThreat` | ratio (creatures) |
| `Cornered` | bool (no escape route) |
| `CaptorWatchingMe` | bool (captive) |
| `HasGrudge(target)` | bool |
| `Loyalty` | 0–1 (companions) |
| `SubstanceState` | flags (drunk, stimmed, painkillers) |

### Squad world state

| Fact | Notes |
|---|---|
| `EnemyKnown`, `EnemyUnaware`, `EnemyInBuilding`, `EnemyLost` | Squad picture |
| `ContactState` | None / Suspected / Contact / Engaged / Disengaging |
| `RangeBand` | CQB / Short / Medium / Long |
| `FireSuperiority` | −1…+1 |
| `ForceRatio` / `Outnumber` | ratio |
| `SquadExposure` | 0–1 (in enemy viewshed) |
| `CoveredApproachExists`, `FlankRouteExists` | bool |
| `EnemyPosture` | Static / Moving / Flanking / Sniping |
| `Stalemate` | s |
| `SquadMorale`, `Cohesion`, `LeaderAlive`, `LowCompliance` | |
| `MemberDown`, `MemberWounded`, `Casualties` | |
| `DangerAtEntrances(building)` | Danger map |
| `FlankRisk(dir)` | Particle mass |
| `HaveGrenades`, `HaveSmoke`, `HaveFlashbang` | Inventory summaries |
| `RouteBlockedByHazard`, `PositionUntenable` | Hazard fields |
| `PlayerProfile.*` | Learning tendencies (capped) |

### Daily life (agent / POI)

`Hunger`, `Thirst`, `Fatigue`, `Warmth`, `Boredom`, `SocialNeed`, `MoneyNeed`, `AmmoNeed`, `GearNeed`, `AgendaActive(type)`, `OnDuty`, `ShiftTimeElapsed`, `Vigilance`, `SceneJoinable(nearby)`, `FriendsNearby`, `ScheduleWindow`, `ActivityInterrupted`.

### Learning (squad / faction, via hooks)

`PlayerPeekBiasLeft`, `PlayerRelocates`, `PlayerRangePreference`, `PlayerPrefersElevated`, `PlayerAggression`, `PlayerFlankSide`, `PlayerExplosivesUse`, `PlayerNightActive`, `PlayerLoadoutClass`, `PlayerTrickUse` — each a **capped modifier × confidence** (see [learning-and-adaptation.md](learning-and-adaptation.md)).

## Runtime

- Dirty flags per agent/squad; recompute only changed facts.
- Rate classes: PerTick (self), Perception30 (threat), Low5 (spatial, morale), Event (episodes, squad picture).

## Interfaces

Read via condition VM (`LOAD_BB_*`), utility considerations, HTN preconditions, TQS contexts, verb params (`FAIParam`).

## Parameters

Each fact's `Min/Max` defines normalization ranges for considerations. Changing ranges is a schema change (hash bump).

## Budgets

Facts update ≤ 0.2 ms/tick at 100 near (dirty-only).

## Failure modes & fallbacks

Missing source (no track) → fact default (documented per fact, e.g. `ThreatDistance = Max`).

## Debugging

Blackboard inspector shows each fact with value, source, age; "explain" links fact → tracks/particles/episodes.

## Tests & KPIs

- Golden tests: fixture beliefs → expected facts.
- Property: facts within declared ranges, finite.

## Modding

Mods can add **derived** facts as expressions over existing facts (cooked bytecode); raw facts need native sensors.

## Open questions

- Per-fact versioning vs whole-schema hash.

## See also

[memory-overview.md](memory-overview.md) · `01-core-runtime/blackboard-layout.md` · `reference/facts-and-blackboard-keys.md`
