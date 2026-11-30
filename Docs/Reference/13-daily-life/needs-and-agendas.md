---
title: Needs and agendas
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../04-decision/utility/utility-ai.md, ../09-alife-lod/goals-and-routing.md]
related-adrs: [adr-0004-dual-utility-selection]
---

# Needs and agendas

## Purpose

Needs drive free-time activity choice near the player and goal choice in A-Life far away — **one model for
all tiers**. Agendas are long-term personal goals that produce expeditions and covert activities.

## Responsibilities / Non-goals

**Responsibilities**: needs model (physical, psychological, economic), agenda model, free-time utility
selection, expedition hand-off to A-Life.

**Non-goals**: covert planning details (`covert-agendas.md`), morale (`12-morale-psychology`).

## Concepts

| Group | Needs | Satisfied by |
|---|---|---|
| **Physical** | Hunger, thirst, fatigue/sleep, health, warmth | Eat, drink, sleep, heal, campfire |
| **Psychological** | Fun/boredom, social, stress relief, trauma coping | Music, cards, stories, chatting, smoking, drinking |
| **Economic** | Money, ammo, gear quality vs desired | Expeditions, hunting, trading, tasks |
| **Agenda** | Get rich, revenge, rise in faction, desert, betray | Long-term goals, covert activities |

## Data

```cpp
// Sketch
struct FNeeds {
    float Hunger, Thirst, Fatigue, Warmth;          // physical
    float Fun, Social, Stress;                      // psychological (Stress shared with Psyche)
    float Money, AmmoStock, GearGap;                // economic
};
struct FNeedRates { FNeeds DecayPerHour; FNeeds Baseline; };   // per archetype + culture
struct FAgenda { EAgendaType Type; uint32 Target; float Strength; uint64 Since; };
```

## Runtime

### Free-time utility (Needs and Leisure buckets)

| Consideration | Examples |
|---|---|
| Needs | Hunger → eat, fatigue → sleep, boredom → fun, social → group, cold → campfire |
| Personality/traits | Smoker, musician, drinker, loner, gambler, storyteller |
| Time & schedule | Mealtime boosts eating together; late night boosts sleep / drinking (bandit culture) |
| Slot availability & distance | Free slot nearby |
| Friends present | Join activities where friends are |
| Mood | Stressed/traumatized → drinking, smoking, isolation |
| Weather | Rain → indoor |
| Novelty | Penalty for repeating same activity (variety) |

Rates: re-evaluate 0.2–1 Hz; interrupts trigger immediate re-evaluation.

### Expeditions

Economic needs / agendas / tasks → choose off-site activity (hunt mutant parts, artifact search, investigate
rumour, scavenge battle site, systemic task) → **A-Life goal** (travel, act, return). AI-side behaviour for
mutant parts: `Hunt`, `Harvest(corpse)` (inventory transfer with duration), `SellLoot`. Far/very far: abstract
inventory deltas.

### Agendas

- Created by events: grudge (episode) → revenge; greed + opportunity → theft; low loyalty + low morale →
  desertion; rival faction bribe (A-Life event) → spy/betray; ambition → rise in faction (volunteer for duties).
- Strength grows/decays; when above threshold and **rate limit** allows → covert planner.

### Consistency across tiers

Very far: activities are time blocks with need deltas (seeded); near: real activities with the same deltas.

### Need update (Sketch)

```cpp
// Sketch
void UpdateNeeds(FNeeds& N, const FNeedRates& R, float DtHours, const FActivityEffects* Current)
{
    N.Hunger  = FMath::Clamp(N.Hunger  + R.DecayPerHour.Hunger  * DtHours, 0.f, 1.f);
    N.Fatigue = FMath::Clamp(N.Fatigue + R.DecayPerHour.Fatigue * DtHours, 0.f, 1.f);
    N.Fun     = FMath::Clamp(N.Fun     - R.DecayPerHour.Fun     * DtHours, 0.f, 1.f);
    if (Current) Current->ApplyPerHour(N, DtHours);        // same deltas used by very-far abstraction
}
```

## Interfaces

| Direction | Interface |
|---|---|
| In | Archetype/culture rates, personality, episodes/relations, schedule, weather |
| Out | Activity selection, A-Life goals, agenda triggers |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| Hunger decay | 0.04 | 0.01–0.1 | /game h |
| Fatigue decay (awake) | 0.06 | 0.02–0.15 | /game h |
| Agenda threshold | 0.7 | 0.3–1 | strength |
| Variety penalty | 0.2 | 0–0.5 | utility |

## Budgets

- Needs update ≤ 1 µs per agent per second; selection ≤ 10 µs per evaluation.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| All needs satisfied, no slots | Idle/wander |
| Starvation (no food anywhere) | Expedition/trade goal; extreme → health loss (A-Life) |

## Debugging

- Needs bars per agent, utility breakdown for activity choice, agenda list with strength and source episode.

## Tests & KPIs

- Over 24 game hours, needs remain in healthy band for supplied camps.
- Variety entropy above threshold (no robotic repetition).
- Agenda event rate within bands.

## Modding

Needs rates, considerations, agenda types (data + script hooks).

## Open questions

- Should "warmth" depend on clothing items (requires inventory hooks)?

## See also

- `covert-agendas.md`, `schedules-and-culture.md`, `09-alife-lod/goals-and-routing.md`
