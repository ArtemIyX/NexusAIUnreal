---
title: Records and persistence
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [world-graph.md, ../03-memory-beliefs/memory-overview.md]
related-adrs: [adr-0008-discrete-event-alife]
---

# Records and persistence

## Purpose

Defines the **persistent records** that are the single source of truth for agents, squads, populations,
legends, prisoners and corpses across all LOD tiers, and how they are saved and loaded.

## Responsibilities / Non-goals

**Responsibilities**
- One record per persistent entity; tier-specific state is cache only.
- Intent as the bridge between tiers.
- Concrete-once inventory.
- Population records for common creatures; full records for remarkable individuals.
- Deterministic save/load.

**Non-goals**
- Replication of records (records never replicate; clients see ECS body components only).

## Concepts

| Record | Used for |
|---|---|
| **Agent record** | Every human; remarkable creatures (alphas, legends, tamed, grudge-holders) |
| **Squad record** | Humans squads, packs |
| **Population record** | Common creatures per region × species (count, averages) |
| **Legend record** | Procedurally seeded or emergent unique creatures/humans |
| **Prisoner record** | Captives held at jail POIs |
| **Corpse record** | Bodies with real inventory, decay timer, scent source |

Rules:
1. **Intent is the bridge**: "Travel to POI 17 for Sleep slot, on edge 42 at 63%, ETA 14:32" means the same at
   every tier.
2. **Inventory becomes concrete the first time it matters** (first Near promotion, looted, traded) and stays
   concrete forever.
3. Tier-specific state (VisPairs, particles, HFSM internals, aim) is a **cache**, rebuilt on promotion.

## Data

```cpp
// Sketch
struct FAgentRecord {
    uint32 Id; uint32 Seed;
    uint16 Faction; uint16 Archetype;       // skill profile, appearance set
    uint32 SquadId;
    float  Health; uint16 WoundFlags; float Stamina;
    bool   bConcreteInventory;
    FAbstractLoadout Abstract;              // weapon class, ammo, meds, armor class, valuables
    uint32 ConcreteInventoryHandle;
    FNeeds Needs;                           // physical, psychological, economic
    FAgenda Agenda;                         // long-term goals (13-daily-life/needs-and-agendas)
    FPsycheSummary Psyche;                  // hardening, trauma, grudges, bravado
    FMemorySummary Memory;                  // compressed tracks, episodes, relations
    FPlayerProfileRef Learning;             // individual learning profile
    ESimTier Tier; FEntityHandle Ecs;       // valid in Near/Far
};

struct FSquadRecord {
    uint32 Id; uint32 Seed; uint16 Faction;
    TArray<uint32, TFixedAllocator<8>> Members;
    FSquadIntent Intent;                    // goal, plan step, target POI/slot, route
    FGraphPosition Pos;                     // node or edge+progress + timestamp
    float Morale, Cohesion;
    uint64 NextEventTime;
    FSquadKnowledge Knowledge;              // known threats per region, rumours
};

struct FPopulationRecord {
    uint32 Region; uint16 Species;
    uint16 Count; float AvgHealth, Hunger, Fear, Boldness;
    uint32 LairPoi; uint32 Seed;
};

struct FLegendRecord : FAgentRecord {
    uint16 BaseSpecies; TArray<uint16> Traits; FName GeneratedName;
    uint32 HomeRegion; FRoamPattern Roam; uint16 RumourTemplate;
    bool   bEmergent;                       // promoted from survivor
};
```

## Runtime

### Population ↔ individual

- Promotion of a population: **materialize** N individuals deterministically from `(Seed, Region, Species, time)`.
- Demotion: unremarkable individuals **merge back** (count, health averaged); remarkable ones (wounded by
  player with grudge/fear, tamed, alpha) keep their records forever.

### Legends

- World config defines counts per species (e.g. 100 unique bears, 50 unique dogs) → seeded at world gen with
  traits from a mod-extendable trait pool, generated name, appearance variant, home region, roam pattern.
- **Death is permanent** (corpse record, rumour, trophy).
- **Emergent legends**: an individual with a record that passes thresholds (fights survived, kills incl. humans/
  player, age, escapes) is promoted; per-species world cap keeps them rare.

### Save / load

| Saved | Dropped / summarized |
|---|---|
| Agent/squad/population/legend/prisoner/corpse records | VisPairs, particles, HFSM internals, aim state |
| Concrete inventories | Pending tickets (re-requested) |
| Event queue (`discrete-event-simulation`) | Tier assignment (recomputed from player position) |
| World graph dynamic state, faction intel, relations, episodes | Transient perception |

Load rebuilds the queue; tiers are recomputed; promotion runs normally.

## Interfaces

| Direction | Interface |
|---|---|
| In | Tier transitions (write-back of state), A-Life events, inventory system |
| Out | Read API for all tiers; save serializer; debug inspector |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `LegendPromoteFights` | 5 | 2–20 | fights survived |
| `LegendCapPerSpecies` | config | 0–500 | count |
| `CorpseDecayTime` | 48 | 6–240 | game hours |
| `PrisonerMaxHold` | 72 | 6–720 | game hours |

## Budgets

| Item | Per unit | Count | Total |
|---|---|---|---|
| Agent record | ~0.5 KB | ~5,000 | ~2.5 MB |
| Population record | 64 B | ~2,000 | ~0.1 MB |
| Concrete inventory | ~1 KB | materialized only | variable |

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Inventory mismatch on promotion | Must not happen: concrete inventory is authoritative; detector logs anomaly |
| Record references dead entity handle | Generation-safe handles; binding cleared, record intact |
| Corrupted save section | Drop that record set, keep world playable, log |

## Debugging

- Record inspector: all fields, history of tier changes, inventory provenance (abstract → concrete).
- Legend list with traits, location, kills, rumours.

## Tests & KPIs

- Determinism: materialize population twice with same inputs → identical individuals.
- Concrete inventory: promote/demote 100× → zero item changes.
- Save/load round-trip hash equality for all records.
- KPI: inventory mismatch count (target 0), emergent legends per 100 game hours.

## Modding

Trait pools, legend counts, archetypes and loadout tables are data; records schema is versioned
(mods cannot add native fields, but can attach script-owned key/value blobs with size cap).

## Open questions

- Maximum age for corpse records in unloaded regions before cleanup.

## See also

- `tier-transitions.md`, `economy-population-events.md`, `11-creatures/legends.md`
