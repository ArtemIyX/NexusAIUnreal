---
title: Morale breakdowns
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [morale-model.md, ../04-decision/utility/utility-ai.md, ../04-decision/hfsm/hfsm-runtime.md, ../06-spatial-reasoning/tqs/tqs-overview.md]
related-adrs: [adr-0004-dual-utility-selection]
---

# Morale breakdowns

## Purpose

Define what an NPC does when morale fails: pinned/cowering, orderly retreat, rout, surrender, panic, berserk, playing dead. Choose the outcome from personality × situation, and execute it with readable behaviour and voice.

## Responsibilities / Non-goals

**Responsibilities**: outcome selection when Broken; Pinned sub-state; HFSM subtrees for each outcome; recovery rules.
**Non-goals**: the morale value itself ([morale-model.md](morale-model.md)); what happens after surrender ([surrender-and-prisoners.md](surrender-and-prisoners.md)).

## Concepts

| Outcome | Description | Favoured by traits | Favoured by situation |
|---|---|---|---|
| **Pinned** | Hug cover, blind fire, no peeks | Low Experience | Sustained suppression |
| **Orderly retreat** | Squad-level `BreakContact` with covering fire | High Discipline | SquadMorale low, not broken |
| **Rout** | Flee, drop heavy gear, ignore orders | Low Discipline | Escape route exists (TQS flee query) |
| **Surrender** | Hands up, drop weapon, beg | Low Fanaticism; believes enemy takes prisoners | No escape, enemy close and dominant, wounded, no ammo |
| **Panic** | Freeze or panic fire into a wedge | Volatile, low Experience | Surprise, near explosions, psi |
| **Berserk** | Reckless charge, ignores cover | Volatile, high Anger, stims, grudge | Friend just killed by this enemy, cornered |
| **Play dead** | Lie still, wait | High Deceit | Wounded and down, enemy approaching |

**Surrender requires a belief about the enemy**: "will they kill me?" from doctrine, player's execution reputation and rumours. Executing prisoners makes that faction stop surrendering.

## Data

```cpp
// Sketch
enum class EBreakdown : uint8 { None, Rout, Surrender, Panic, Berserk, PlayDead };

struct FBreakdownWeights {        // from MoraleProfile, modified by traits
    float Rout, Surrender, Panic, Berserk, PlayDead;
};

struct FBreakdownContext {
    bool  EscapeRouteExists;       // TQS FleeQuery result
    float EnemyDistance, EnemyDominance;
    float BeliefEnemyKillsPrisoners;  // 0..1 from doctrine + reputation flags
    bool  Wounded, Downed, OutOfAmmo;
    float Anger, StimLevel;
};
```

## Runtime

### Selection (on entering Broken)

```cpp
// Sketch
EBreakdown SelectBreakdown(const FPsycheTraits& T, const FBreakdownContext& C,
                           const FBreakdownWeights& W, FRng& Rng)
{
    if (T.Fanaticism >= Doctrine.FanaticFloor) return EBreakdown::Berserk; // never rout/surrender
    float w[5];
    w[0] = W.Rout      * (C.EscapeRouteExists ? 1.f : 0.05f) * (1 - T.Discipline);
    w[1] = W.Surrender * (1 - T.Fanaticism) * (1 - C.BeliefEnemyKillsPrisoners)
                       * (C.EscapeRouteExists ? 0.4f : 1.5f) * (C.OutOfAmmo ? 1.5f : 1.f);
    w[2] = W.Panic     * T.Temperament * (1 - T.Experience);
    w[3] = W.Berserk   * T.Temperament * (C.Anger + C.StimLevel);
    w[4] = W.PlayDead  * T.Deceit * (C.Downed ? 2.f : 0.f);
    return WeightedPick(w, Rng);   // seeded, deterministic
}
```

### Execution

Breakdown outcomes are options in a **Breakdown bucket** (rank above Combat) that only exists while `State == Broken`. Each maps to an HFSM subtree:

| Outcome | Subtree verbs |
|---|---|
| Rout | `DropHeavyItems`, `MoveToTacticalPoint(FleeQuery, Sprint)`, `Scream`; ignores jobs |
| Surrender | `EnsureHands(Empty)`, `DropWeapon`, `PlayLoop(HandsUp)`, `Plead`; → captive state machine |
| Panic | `FreezeLoop` or `PanicFire(wedge, wide spread)` |
| Berserk | `Charge(target)`, `FireOnMove`, ignores cover considerations |
| PlayDead | `Collapse`, `HoldStill`, perception continues; `BetrayOpportunity` option |

### Pinned

Pinned is a sub-state of Shaken/Wavering driven by suppression (near misses / s). Utility: peek options disabled, `BlindFire` enabled, `TakeCover` weight ↑. Exit when suppression < threshold for N s.

### Recovery

- Rout: after reaching distance/safety and arousal decays → morale recovers; may regroup with squad (rally point) or **desert** (A-Life: becomes loner) by Loyalty.
- Panic/Berserk: time-limited (5–20 s), then re-evaluate.
- PlayDead: ends on opportunity (flee/attack) or discovery.

## Interfaces

Reads: morale state, traits, TQS flee query, beliefs, doctrine. Writes: HFSM events, barks, animation posture, squad facts (`MemberRouted`, `MemberSurrendered`), episodes.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Panic duration | s | 8 | 3–20 |
| Berserk duration | s | 12 | 5–30 |
| Pinned enter suppression | near-miss/s | 1.5 | 0.5–4 |
| Pinned exit quiet time | s | 4 | 2–10 |
| Desertion chance after rout | — | 0.2 × (1−Loyalty) | 0–0.6 |

## Budgets

Selection ≤ 5 µs; flee query uses TQS emergency-lite priority.

## Failure modes & fallbacks

- No flee route and surrender disallowed → Berserk or fight-to-death.
- Missing animation set → generic posture + bark only.

## Debugging

Breakdown choice record with weights and context; morale timeline marker; overlay icon per outcome.

## Tests & KPIs

- Zealots never Rout/Surrender (property test).
- Executions witnessed by faction X → future surrender weight for X falls.
- PlayDead only when Downed.
- KPIs: outcome distribution per faction, mean time pinned, desertion rate.

## Modding

Weights per faction/archetype in data; new outcome types require a new HFSM subtree + verbs (data) or sandboxed script hooks.

## Open questions

- Should routing NPCs drop loot bags that other NPCs pick up during the fight?

## See also

[morale-model.md](morale-model.md), [surrender-and-prisoners.md](surrender-and-prisoners.md), [companions.md](companions.md)
