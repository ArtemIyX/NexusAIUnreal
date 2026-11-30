---
title: Ecology and populations
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../09-alife-lod/lod-tiers-and-relevance.md, drives-and-courage.md]
related-adrs: [adr-0008-discrete-event-alife]
---

# Ecology and populations

## Purpose

Simulate creature life in A-Life: population records instead of individuals, lairs and territories, day/night schedules, food chain, scavenging, migration and events, hunting pressure and the mutant parts economy, and population **flow** (inflow always, everyone kills each other).

## Responsibilities / Non-goals

**Responsibilities**: population records, materialisation, ecology rules, regional species memory, inflow/outflow.
**Non-goals**: individual behaviour near (drives/pack docs).

## Concepts

- **Population records** per region × species: count, avg health, hunger, fear, boldness, lair links.
- **Individuals materialised** deterministically (seeded) on promotion; full individual records only for alphas, legends, tamed, and creatures with individual memory (wounded by you, grudges).
- **Lairs**: POIs with species slots; rest, young, respawn limited by food and pressure.
- **Territories**: species influence maps; intrusion raises aggression; heavies don't pursue beyond.
- **Schedules**: activity windows per species (nocturnal hunters, dawn grazers).
- **Food chain**: diet tables (prey species, scavenging, bait preference); hunger drives hunting; scavengers follow scent to corpses (incl. human battle sites).
- **Mutant economy**: humans hunt for parts (inventory items); traders buy; prices follow supply; hunting pressure lowers populations and raises fear → migration.
- **Flow model**: inflow (breeding, migration from world edge/anomaly zones) and outflow (deaths); equilibrium emerges; regions can be emptied but every species keeps a **minimum global inflow** (can return).

## Data

```cpp
// Sketch
struct FPopulationRecord {
    uint16 Species; uint32 Region;
    uint16 Count; float AvgHealth, Hunger, Fear, Boldness;
    TArray<uint32, TFixedAllocator<4>> Lairs;
    uint32 NextEventTime;
};
struct FEcologyDef {
    TArray<FName> Prey, Predators, Rivals; bool Scavenger; FName BaitPreference;
    FName LairType; float TerritoryRadius; FActivitySchedule Schedule;
    FFloatRange PopulationCap; float BreedRate, MinGlobalInflow;
    FMigrationRules Migration; TArray<FPartDrop> Parts;
};
```

## Runtime

- Discrete-event A-Life: hunger thresholds, schedule changes, migrations, encounters (predator/prey, creature vs human, rivals) resolved **statistically** (calibrated against near arenas).
- Kills create **corpse records** (scent source, scavenger food, loot).
- On demotion, unremarkable individuals merge back into population counts; remarkable ones persist.

```cpp
// Sketch
FAgentRecord MaterializeIndividual(const FPopulationRecord& P, uint32 Index, uint32 WorldSeed) {
    FRng Rng(Hash(WorldSeed, P.Species, P.Region, Index));
    FAgentRecord R; R.Species = P.Species;
    R.Health = Clamp(P.AvgHealth + Rng.Gauss() * 0.1f, 0.2f, 1.f);
    R.Personality = RollPersonality(SpeciesDef(P.Species), Rng);
    return R;
}
```

- **Regional species memory**: danger (deaths → fear, migration), boldness vs humans (wins), food knowledge (battlefields attract scavengers).

## Interfaces

Reads: world graph, events (emission), hunting episodes. Writes: population records, corpse records, region danger, rumours, trader supply.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Breed rate (wolves) | /day per lair | 0.3 | 0–2 |
| Min global inflow | /day | 2 | > 0 |
| Scavenger arrival | h | 1–6 | — |
| Migration fear threshold | — | 0.7 | 0.4–1 |

## Budgets

Very-far events ≤ 20 µs each, within A-Life budget; population records ~64 B.

## Failure modes & fallbacks

Region extinct → inflow restores; overpopulation → migration and starvation events.

## Debugging

A-Life map species layer: counts, lairs, territories, migrations; population graphs over time; time acceleration.

## Tests & KPIs

- 100 accelerated hours: no global extinction, no explosion.
- Hunting pressure lowers region count and raises fear.
- KPIs: populations over time, scavenger arrival time, parts price vs supply.

## Modding

Species ecology fully data; regions and lairs via POI templates.

## Open questions

- Seasons?

## See also

[legends.md](legends.md), [swarms.md](swarms.md), [taming-bait-intimidation.md](taming-bait-intimidation.md)
