---
title: Legends (unique creatures)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [ecology-and-populations.md, ../09-alife-lod/lod-tiers-and-relevance.md, ../03-memory-beliefs/learning-and-adaptation.md]
related-adrs: []
---

# Legends (unique creatures)

## Purpose

Unique named creatures that make the world tell stories. Legends are **seeded** at world generation (e.g. "100 unique bears, 50 unique dogs") and **emergent** (creatures that survive enough become legends). Legends die permanently; new ones keep emerging within caps.

## Responsibilities / Non-goals

**Responsibilities**: generation from seed; trait pool; promotion rules; persistence; roaming; rumours; tasks and rewards; learning boosts; alpha relationship.
**Non-goals**: art/appearance pipeline (only variant ids).

## Concepts

### Seeded legends

World config sets a count per species. Generation is deterministic from the world seed:
- base species and archetype;
- traits rolled from the **trait pool**;
- generated name and appearance variant;
- home region and roaming pattern on the world graph;
- rumour templates.

### Emergent legends

Any individual with a record that passes thresholds is promoted:
- fights survived;
- kills, especially of humans and the player;
- age;
- escapes from hunters or bait traps.

On promotion it rolls traits, gets a name, and rumours start spreading.

### Death

- Permanent: corpse record, rumour ("the One-Eyed Bear is dead"), trophy item.
- Freed cap slot allows a new emergent legend later.

### Caps

A world cap per species keeps legends rare; promotions queue when the cap is full.

### Alphas

Pack alphas matter to pack behaviour; an alpha that survives its pack's destruction and holds a grudge is the most likely legend candidate.

### Trait pool (examples)

| Trait | Effect | Tell |
|---|---|---|
| Scarred | Health ↑, fear ↓ | Visible scars |
| Giant | Size class ↑, damage ↑, speed ↓ | Size |
| Swift | Speed ↑, lunge range ↑ | Movement |
| Cunning | Learning rate ×2, adaptation caps ↑, never takes bait twice | Avoids traps visibly |
| Pack lord | Larger packs, rally pack after losses | Distinct howl |
| Man-eater | Prefers humans as prey | Approaches camps |
| Ghost | Stealth ↑ (ambushers) | Rare sightings |

## Data

```cpp
// Sketch
struct FLegendTrait { FName Id; TArray<FModifier> Mods; FName Tell; };
struct FLegendRecord : FAgentRecord {
    FText Name; TArray<FName> Traits; uint32 HomeRegion; FRoamPattern Roam;
    bool bSeeded; uint32 Kills, HumanKills, FightsSurvived, Escapes; uint32 AgeDays;
    TArray<FRumourRef> Rumours; FPlayerProfileRef Profile;   // individual learning
};
struct FLegendConfig {
    TMap<FName, int32> SeededCount; TMap<FName, int32> Cap;
    FPromotionThresholds Promote; TArray<FLegendTraitRef> TraitPool;
    FNameGeneratorRef Names;
};
```

## Runtime

```cpp
// Sketch
void SeedLegends(const FLegendConfig& Cfg, uint32 WorldSeed, FALife& A) {
    for (auto& [Species, N] : Cfg.SeededCount)
        for (int i = 0; i < N; ++i) {
            FRng R(Hash(WorldSeed, Species, i));
            A.AddLegend(MakeLegend(Species, RollTraits(Cfg.TraitPool, R), Cfg.Names->Generate(R),
                                   PickHomeRegion(R, Species), /*seeded*/true));
        }
}

void OnEpisodeForIndividual(FAgentRecord& Rec, const FLegendConfig& Cfg, FALife& A) {
    if (Rec.bLegend) return;
    const auto& T = Cfg.Promote;
    if ((Rec.FightsSurvived >= T.Fights || Rec.HumanKills >= T.Kills || Rec.Escapes >= T.Escapes)
        && A.LegendCount(Rec.Species) < Cfg.Cap[Rec.Species])
        A.PromoteToLegend(Rec);   // rolls traits from seed(Rec.Id), name, rumours
}
```

- Legends are full individual records from creation: memory, grudges, fear and an individual player profile.
- **Cunning** legends learn faster and have higher adaptation caps (bounded, per learning docs).
- Roam patterns on the world graph; sightings → rumours; hunting a legend is a systemic task with unique rewards (trophy parts).
- Near tier: legend uses its archetype with trait modifiers; far/very far: individual record moving on its roam pattern, encounters resolved statistically with legend modifiers.

## Interfaces

Reads: world seed, episodes, kills, escapes. Writes: legend records, rumours, systemic tasks, trophies, faction intel ("giant boar near the old farm").

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Promotion fights survived | count | 5 | 2–20 |
| Promotion human kills | count | 3 | 1–10 |
| Promotion escapes | count | 3 | 1–10 |
| Cap per species | count | config | — |
| Cunning learning multiplier | × | 2 | 1–4 |
| Traits per legend | count | 2 | 1–4 |

## Budgets

Legend records ~1 KB; promotion checks on episodes only; negligible CPU.

## Failure modes & fallbacks

- Cap reached → promotion queued.
- Missing name generator → species name + number.
- Home region destroyed/invalid → nearest valid region.

## Debugging

Legend list on A-Life map: traits, roam path, kills, grudges, rumours, promotion history.

## Tests & KPIs

- Same world seed → identical seeded legends (names, traits, regions).
- Dead legend never respawns.
- Emergent promotion happens when thresholds met and cap allows.
- KPIs: legends alive over time, emergent promotions per day, player legend kills.

## Modding

Trait pool, name generators, caps, thresholds and rewards in data; trait effects via data or sandboxed scripts.

## Open questions

- Human legends (famous stalkers) using the same system?
- Legend lineage (offspring inherit a trait)?

## See also

[ecology-and-populations.md](ecology-and-populations.md), [pack-behaviour.md](pack-behaviour.md), [archetypes.md](archetypes.md)
