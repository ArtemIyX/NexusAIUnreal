---
title: Melee and grabs
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../07-combat/engagement-decision.md, ../08-movement-animation/intents-and-body-channels.md, pack-behaviour.md]
related-adrs: []
---

# Melee and grabs

## Purpose

Physical creature melee: telegraphed attacks with real Box3D hit volumes, predicted lunges, committed charges, knockdowns, and a **grab system** shared between attacker and victim (player, NPC or creature). Fairness: **harsh but telegraphed**.

## Responsibilities / Non-goals

**Responsibilities**: `AttackDef` execution, prediction, hit volumes, knockdown, grab state machine, escape, pile-on, human rescue response, creature-vs-creature symmetry.
**Non-goals**: damage numbers (combat data), ragdoll physics internals.

## Concepts

```
Attack phases:  Requirements → Windup (TELL) → Commit (warp to predicted pos) → Active (hit volume) → Recovery (PUNISH WINDOW) → Cooldown
Grab:           Telegraph → Attempt → Grabbed (synced anim, victim input restricted) → Struggle → DoT/drag/pin → Release
```

**Harsh but telegraphed**: grabs by heavies/ambushers can kill if tells were ignored; pack members may pile on a grabbed victim. Always: minimum windup, distinct audio cue, escape never zero, teammate damage always staggers the attacker.

## Data

```cpp
// Sketch
struct FAttackDef {
    FName Id;
    FAttackRequirements Req;        // range, cone, token, stance
    float WindupMs;                 // ≥ species minimum (cook-validated)
    FTellRef Tell;                  // audio + pose
    EAttackMotion Motion;           // Lunge(predicted), Charge(committed line), Swipe, Pounce
    float PredictionSkill;          // lead accuracy
    TArray<FHitVolume> Volumes;     // Box3D sweep shapes on bones
    float ActiveMs, RecoveryMs, CooldownMs;
    FDamageSpec Damage; float KnockdownImpulse;
    FGrabDefRef Grab;               // optional
};

struct FGrabDef {
    ESizeClass MinVictim, MaxVictim;
    FName SyncAnimSet;              // size-class rig, optional pair override
    FEscapeModel Escape;            // stamina, strength, gear, struggle input, knife/sidearm
    float DotPerSec; bool DragToLair; float MaxDurationSec;
    uint8 PileOnExtraTokens;        // harsh: allows +1 attacker
};
```

## Runtime

### Prediction (lunge)

```cpp
// Sketch
FVector3f PredictLungeTarget(const FTrack& T, float TimeToImpact, float Skill, FRng& Rng) {
    FVector3f Lead = T.Velocity * TimeToImpact * Skill;
    return T.Mean + Lead + Rng.Gauss3() * (1.f - Skill) * 0.5f;   // sidestep at right time works
}
```

- Motion warping toward predicted point, capped by max lunge distance.
- **Charges** commit to a line with large turn radius; hitting trees/walls stuns (counterplay).
- Hit volumes are real sweeps in the ECS weapon/melee system; missing because you dodged is physical.
- Knockdown: impulse vs victim stability (stance, weight, gear).

### Grab state machine (shared)

```
FREE ─attempt hit─► GRABBED ─struggle success / attacker staggered / timeout / attacker dead─► RELEASED
                      │ DoT, drag toward lair, pin
                      └─ pile-on: extra token for pack members
```

- Synced animation via **size-class grab rigs** + procedural IK; species-pair overrides optional (mods can add).
- Player escape: struggle input, stamina/strength/gear, knife or sidearm action.
- NPC victim: escape roll per tick from stats.
- Creature victim (creature vs creature): symmetric rules.

### Human AI reaction

A grabbed squad member → urgent squad job `Rescue(member)` (maxClaimants 1): aimed fire at attacker with friendly-fire lane check against the grabbed teammate, or melee/knife rescue; others cover.

### Damage to creatures

Hit zones head/body/legs; leg injury changes locomotion (three-legged dog slower, shorter lunge); staggers interrupt windups; death → ragdoll + corpse record (scent source, scavenger food, mutant parts loot).

## Interfaces

Reads: tracks (velocity), tokens, snapshot. Writes: attack/grab commands to ECS, grab state in snapshot, squad jobs, sound events (tells).

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Min windup (any grab) | ms | 300 | 200–600 |
| Escape chance floor | per s | 0.05 | > 0 |
| Max grab duration | s | 6 | 2–15 |
| Pile-on extra tokens | count | 1 | 0–2 |
| Difficulty escape multiplier | × | 1 | 0.5–2 |

## Budgets

Attack decision ≤ 5 µs; hit volume sweeps in ECS weapon budget.

## Failure modes & fallbacks

No sync anim for size pair → generic rig; grab target dies → release.

## Debugging

Attack phase timeline, predicted vs actual target, hit volume draw, grab state with escape meter.

## Tests & KPIs

- Every grab preceded by tell ≥ min windup (property test).
- Escape probability never zero.
- Grabbed NPC → exactly one Rescue claimant; FF lane respected.
- KPIs: grab rate, escape rate, lethality per species/difficulty.

## Modding

`AttackDef`/`GrabDef` data, pair animations, script hooks for exotic on-hit effects.

## Open questions

- Should the player be able to grab/kick small creatures (dogs)?

## See also

[pack-behaviour.md](pack-behaviour.md), [archetypes.md](archetypes.md), [creature-locomotion.md](creature-locomotion.md)
