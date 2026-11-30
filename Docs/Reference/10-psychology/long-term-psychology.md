---
title: Long-term psychology
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [morale-model.md, ../03-memory-beliefs/episodic-spatial-social.md, ../09-alife-lod/lod-tiers-and-relevance.md]
related-adrs: []
---

# Long-term psychology

## Purpose

Make fights leave traces: **hardening** (rookies become veterans), **trauma** (bad events leave fear and jumpiness), **grudges** (hatred toward specific entities/factions) and **bravado** (overconfidence after wins). These persist across LOD tiers and saves.

## Responsibilities / Non-goals

**Responsibilities**: long-term state storage, update rules from episodes, decay, effects on traits/baselines and on daily-life behaviour.
**Non-goals**: short-term morale; player trauma (player systems).

## Concepts

| Trace | Source | Effects | Decay |
|---|---|---|---|
| **Hardening** | Fights survived, kills, time in zone | Traits drift: Bravery ↑, stress sensitivity ↓, Discipline ↑; archetype progression rookie → veteran | Permanent, slow |
| **Trauma** (per type) | Squad wiped, captivity, psi control, near death | Lower morale baseline, startle ↑, avoidance of similar places/enemies, camp coping (drinking, nightmares, isolation) | Days |
| **Grudge** (per entity/faction) | Friend killed, robbed, betrayed | Fear → Anger, aggression ↑, refuses to surrender to them, revenge agendas | Slow |
| **Bravado** | Wins, easy victories | Risk-taking ↑, caution ↓, boasting barks | Hours |

## Data

```cpp
// Sketch
struct FLongTermPsyche {
    float Hardening;                                  // 0..1, drives trait drift
    TStaticArray<float, (int)ETraumaType::Count> Trauma;
    TSmallMap<uint32 /*entity or faction*/, float> Grudges;  // capped size, evict weakest
    float Bravado;
    uint32 LastUpdateTime;                            // game time, for lazy decay
};
```

Stored in agent records (survive demotion to very far and saves). Updated **lazily**: decay applied on read using `Now − LastUpdateTime`, so very-far agents cost nothing.

## Runtime

### Update rules (from episodes)

```cpp
// Sketch
void OnEpisode(FLongTermPsyche& P, const FEpisode& E, const FPsycheTraits& T) {
    switch (E.Type) {
    case EEpisode::FightSurvived:   P.Hardening = Approach(P.Hardening, 1.f, 0.02f * E.Magnitude); break;
    case EEpisode::SquadWiped:      P.Trauma[(int)ETraumaType::Loss]   += 0.5f * (1 - T.Experience); break;
    case EEpisode::PsiControlled:   P.Trauma[(int)ETraumaType::Psi]    += 0.6f; break;
    case EEpisode::Captivity:       P.Trauma[(int)ETraumaType::Captive]+= 0.4f; break;
    case EEpisode::TeammateKilled:  AddGrudge(P, E.Actor, 0.4f * Bond(E)); break;
    case EEpisode::Robbed:          AddGrudge(P, E.Actor, 0.3f); break;
    case EEpisode::EnemyKilled:     P.Bravado = FMath::Min(1.f, P.Bravado + 0.1f); break;
    }
}
```

### Effects

- **Trait drift** from Hardening: `Bravery += k·Hardening`, capped by archetype max; aim skill unaffected unless designers opt in per archetype.
- **Trauma**: baseline morale −, attention startle threshold −, avoidance cost added to TQS/path for places matching trauma type (psi zones for psi trauma), daily-life coping activities weighted up.
- **Grudges**: when the grudge target is recognised, Fear converts to Anger; surrender weight to that target → 0; A-Life revenge goal if grudge > threshold.
- **Bravado**: caution considerations scaled down; push options up; boasting barks.

## Interfaces

Reads: episodes, social memory, recognition. Writes: morale baselines, trait drift, attention parameters, A-Life agendas, daily-life utility inputs.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Hardening gain per fight | — | 0.02 | 0–0.1 |
| Trauma half-life | days | 3 | 0.5–14 |
| Grudge half-life | days | 10 | 1–60 |
| Bravado half-life | h | 4 | 1–24 |
| Max grudges per agent | count | 8 | 4–16 |
| Revenge agenda threshold | grudge | 0.7 | 0.4–1 |

## Budgets

Event-driven, lazy decay; ≤ 1 µs per update; ~150 B per agent.

## Failure modes & fallbacks

- Grudge target unknown/dead → grudge transfers to faction at 50%.
- Overflow → evict weakest grudge.

## Debugging

Record inspector: hardening, trauma bars by type, grudge list with sources (episodes), bravado.

## Tests & KPIs

- Survivor of squad wipe shows higher startle and lower baseline for ~trauma half-life.
- Grudge target recognised → no surrender to it.
- KPIs: archetype progression rate, trauma coping activity share, revenge agenda frequency.

## Modding

Trauma types, decay, effect mappings in data; new episode types mapped to traces.

## Open questions

- Can hardening ever reverse (burnout) after excessive trauma?

## See also

[morale-model.md](morale-model.md), [substances-and-gear.md](substances-and-gear.md)
