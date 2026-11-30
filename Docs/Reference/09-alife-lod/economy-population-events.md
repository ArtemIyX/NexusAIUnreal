---
title: Economy, population and world events
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [records-and-persistence.md, discrete-event-simulation.md]
related-adrs: [adr-0008-discrete-event-alife]
---

# Economy, population and world events

## Purpose

Defines how the world's population, economy and large events evolve: **continuous inflow**, everyone killing
each other, emergent equilibrium, traders and gear progression, emissions and other world events.

## Responsibilities / Non-goals

**Responsibilities**
- Flow population model: inflow (new stalkers, recruitment, breeding) vs outflow (deaths).
- Regional wipe-outs allowed. **Factions can be destroyed globally and may re-emerge through events**
  ([ADR-0013](../00-overview/decisions/adr-0013-faction-destruction-and-reemergence.md)); **creature species keep a
  global floor** via minimum inflow.
- Corpses, loot, scavengers; trader stock and prices; faction resources.
- World events: emissions, faction offensives, hazard movement, migrations.

**Non-goals**
- Near-tier trade UI, inventory system internals.

## Concepts

### Population flow (user decision)

- **Inflow** continuous: zone entry points (new stalkers), faction recruitment at bases, creature breeding at
  lairs, migrations from world edge / anomaly zones.
- **Outflow**: combat, hazards, emissions, starvation.
- **Equilibrium emerges from violence** — the world is never empty; hot zones stay dangerous.
- **Technical cap**: when near the entity budget, inflow throttles automatically (not a design target).
- **Regions** can be conquered or emptied by anyone.
- **Factions (updated decision):** a faction that loses all bases, POIs and members is **destroyed** — its inflow
  stops, its territory becomes unowned or contested, its records (episodes, grudges, relations, intel) are archived.
  It **may re-emerge** later through a **re-emergence event** (survivors regroup, a former member founds a new cell,
  an outside expedition arrives, a defector sub-group revives the banner). Faction lifecycle and the strategy layer
  are owned by the factions system (separate doc set `ClaudeNotes/factions`); A-Life executes the population side.
- **Creature species** keep a **global minimum inflow** (if all lairs are lost, small migration from the world edge
  or anomaly zones).

### Economy

- Traders' stock from deliveries, squads selling loot, faction supply.
- Price = base × scarcity × relation; mutant parts economy (hunting pressure lowers populations).
- Faction resources gate spawns, offensives and counter-loadouts (learning topic).
- Winning factions get better gear over time → visible emergent difficulty.

### Corpses & scavengers

Corpse records persist with real items; scavengers (dogs by scent, looting stalkers) visit battle sites; decay
timer cleans up.

### World events

| Event | Effects |
|---|---|
| **Emission** | Staged (pre-warning → warning → imminent → emission → aftermath); shelters with capacity; casualties outside; new anomalies/artifacts after |
| Faction offensive | Faction posts squad-level jobs (capture, reinforce) |
| Hazard movement | Wandering black hole etc. moves along world graph; kills squads it crosses |
| Migration | Packs/herds move from starving/overpopulated regions; hordes after emissions |
| Player actions | Leader killed, camp destroyed → episodes, revenge goals |

## Data

```cpp
// Sketch
struct FInflowRule {
    uint16 FactionOrSpecies; uint32 SourcePoi;     // entry point / base / lair / edge
    float  RatePerGameHour; uint16 MinGlobalPopulation;
    FName  SquadTemplate;                          // composition, loadout table
};
enum class EFactionLifecycle : uint8 { Active, Collapsing, Destroyed, Reemerging };
struct FReemergenceRule {                          // per faction, data (moddable)
    uint16 Faction;
    float  MinDormantGameHours;                    // earliest re-emergence after destruction
    float  ChancePerReview;                        // rolled at each strategic review (seeded)
    TArray<FReemergenceTrigger> Triggers;          // survivors alive, ex-member leader, sponsor faction, region unowned...
    FName  SeedSquadTemplate;                      // first squad(s) of the revived faction
    uint32 SeedPoiQuery;                           // where it may plant its first base (unowned/contested POI)
};
struct FTraderState { uint32 Poi; TArray<FStockItem> Stock; float Money; uint64 NextRestock; };
struct FFactionResources { float Money, Ammo, Meds, GearTier; };
```

## Runtime

- **Inflow tick** (per rule, scheduled event): if global count < budget → spawn squad record at source
  (never inside any player's perception range — see transitions placement rules).
- **Species minimum guarantee**: if a species' global count < `MinGlobalPopulation`, inflow rate ×
  `RecoveryMultiplier` from remaining lairs or edge migration.
- **Faction collapse**: when a faction holds no POI and its member count falls below `CollapseThreshold`, its state
  becomes `Collapsing` (survivors scatter, may defect or go loner); at zero members and zero POIs → `Destroyed`:
  inflow rules disabled, territory released, a world event + rumours are emitted.
- **Re-emergence**: at each strategic review a destroyed faction rolls its `FReemergenceRule` (after
  `MinDormantGameHours`, if a trigger holds) → `Reemerging`: seed squad(s) spawned out of player perception at an
  allowed POI, minimal resources, relations restored from the archive with modifiers (old grudges remembered) →
  `Active` when it holds a POI.
- **Economy events**: squad sells loot → trader stock +, squad money +; trader restock from faction supply.
- **Emission**: global event drives `SeekShelter` goals; shelter slots reserved (capacity) → competition and
  fights at shelters; doctrine may declare truce.

## Interfaces

| Direction | Interface |
|---|---|
| In | Records, world graph, combat results, config rules |
| Out | New squad records, trader states, world events, rumours |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `GlobalEntityBudget` | 5000 | 1000–20000 | agents (records) |
| `RecoveryMultiplier` (species) | 3 | 1–10 | factor |
| `CollapseThreshold` (faction) | 4 | 0–50 | members |
| `MinDormantGameHours` (faction) | 72 | 0–1000 | game h |
| `ReemergenceChancePerReview` | 0.05 | 0–1 | probability |
| `CorpseDecay` | 48 | 6–240 | game h |
| `EmissionInterval` | 24–72 | — | game h |

## Budgets

- Economy/population events are rare; ≤ 0.1 ms/tick average.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Species near zero globally | Recovery inflow multiplier |
| Faction loses everything | Destroyed (allowed); re-emergence rule may revive it later |
| All factions but one destroyed (world monoculture) | Re-emergence triggers favour unowned regions; designers tune chances; KPI alarm |
| Snowball in one region | Allowed (design) |
| Budget saturated | Inflow throttled; telemetry |

## Debugging

- Population and economy graphs over time (per faction/species, deaths by cause, gear tier, money in circulation).
- Emission timeline with shelter occupancy.

## Tests & KPIs

- 100 accelerated hours: **no species extinction**; total entities within budget; no runaway growth.
- Faction destruction: a faction stripped of all POIs and members becomes `Destroyed`, its inflow stops, its
  territory is released; re-emergence never happens before `MinDormantGameHours` and never inside player perception.
- 500 accelerated hours: number of active factions stays within the design band (no permanent monoculture).
- Emission: shelter capacity never exceeded; casualties within designed band.
- KPI: inflow vs outflow per faction, regional control churn, gear tier trend.

## Modding

Inflow rules, faction resources, trader rules, loot tables and world events are data (+ script handlers).

## Open questions

- Should factions be able to permanently lose their home base, relocating elsewhere?

## See also

- `encounters-and-statistical-combat.md`, `12-environment/emission-and-regional-events.md`, `10-psychology/surrender-and-prisoners.md`
