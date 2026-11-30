---
title: Companions (softened morale)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [morale-model.md, ../05-squads-factions/squads-and-elements.md, ../04-decision/utility/utility-ai.md]
related-adrs: []
---

# Companions (softened morale)

## Purpose

Apply the morale model to player companions and temporary helpers (recruited prisoners) with a **loyalty** softening: they can be pinned and panic, rarely rout, and may **refuse suicidal orders** with a readable alternative.

## Responsibilities / Non-goals

**Responsibilities**: loyalty value, order evaluation and refusal, softened breakdown weights, temporary helper lifecycle.
**Non-goals**: companion commands UI; creature companions (see [../11-creatures/taming-bait-intimidation.md](../11-creatures/taming-bait-intimidation.md)), though they reuse loyalty.

## Concepts

- **Loyalty** (0..1): bonus to morale and compliance toward the player.
- **Order evaluation**: an order is a squad job pinned by the player; the companion estimates **expected exposure and odds** (TQS path exposure, threat estimate).
- **Refusal**: above a threshold scaled by Loyalty × Bravery → refuse with bark and propose an alternative ("Not through the door — I'll take the window").
- **Temporary helpers**: recruited prisoners, time/task limited, low starting loyalty.

## Data

```cpp
// Sketch
struct FCompanionState {
    float Loyalty;
    bool  bTemporary; uint32 ExpiresTime; uint32 BoundTask;
    float Mistreatment;               // accumulates from bad treatment
};

struct FOrderAssessment { float Exposure; float Odds; float Risk; FJobRef Alternative; };
```

## Runtime

```cpp
// Sketch
EOrderResponse AssessOrder(const FJob& Order, FCompanionCtx& C) {
    FOrderAssessment A = EstimateRisk(Order, C);         // TQS exposure + belief threat
    const float Tolerance = 0.4f + 0.4f * C.Comp.Loyalty + 0.2f * C.Traits.Bravery;
    if (A.Risk <= Tolerance) return EOrderResponse::Accept;
    A.Alternative = FindSaferAlternative(Order, C);       // same intent, lower exposure
    return A.Alternative.IsValid() ? EOrderResponse::CounterPropose : EOrderResponse::Refuse;
}
```

- **Breakdown weights softened**: Rout weight × (1 − Loyalty)²; Surrender to the player's enemies lowered; Pinned and Panic unchanged.
- **Loyalty changes**: + shared survival, healing them, sharing loot, wins; − used as bait, abandonment, mistreatment, friendly fire.
- **Very low loyalty**: desertion; recruited prisoners may betray (Deceit rules).
- **Temporary helpers** leave on expiry/task completion with a farewell bark; relation memory persists.
- **Controlled player**: if a psi creature controls the player, companions treat the player as "controlled" (reluctance to shoot; prefer breaking control by killing the controller or non-lethal hit).

## Interfaces

Reads: player orders (pinned jobs), TQS exposure, beliefs, morale. Writes: job responses, barks, loyalty, desertion events.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Base risk tolerance | — | 0.4 | 0.2–0.7 |
| Loyalty tolerance weight | — | 0.4 | 0–0.6 |
| Recruit starting loyalty | — | 0.25 | 0–0.5 |
| Desertion loyalty threshold | — | 0.1 | 0–0.3 |

## Budgets

Order assessment uses one TQS exposure query (normal priority); ≤ 10 µs excluding the query.

## Failure modes & fallbacks

- No safe alternative → refuse with explanation bark; player may force (loyalty −).

## Debugging

Order assessment breakdown (exposure, odds, tolerance), loyalty timeline with causes.

## Tests & KPIs

- Companion refuses order over threshold and proposes alternative.
- Companion rarely routs (rate ≪ normal NPC under same scenario).
- KPIs: refusal rate, desertions, loyalty trajectories.

## Modding

Loyalty rules and tolerance in data; companion archetypes moddable.

## Open questions

- Should long-term companions gain hardening faster (shared fights)?

## See also

[morale-model.md](morale-model.md), [surrender-and-prisoners.md](surrender-and-prisoners.md)
