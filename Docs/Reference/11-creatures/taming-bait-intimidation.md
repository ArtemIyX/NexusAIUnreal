---
title: Taming, bait and intimidation
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [drives-and-courage.md, pack-behaviour.md, ../02-perception/smell-and-wind.md]
related-adrs: []
---

# Taming, bait and intimidation

## Purpose

Player–creature relations: **taming any species via data** (a tamed bear with balalaika and vodka is valid mod content), **lure and bait** using hunger and smell, and **intimidation** via fear stimuli.

## Responsibilities / Non-goals

**Responsibilities**: trust model, companion-as-pack (player = alpha), data-driven companion abilities, bait scent sources and suspicion, fear stimuli sensitivities.
**Non-goals**: companion command UI.

## Concepts

### Taming

- Any creature with a `TameDef`. Trust per individual: + feeding, calm approach, repeated non-hostile contact; − damage, sudden movement, gunfire nearby.
- Thresholds: wary → tolerant → follows → companion.
- **Companion = pack system with the player as alpha**: roles, jobs, tokens; player commands become pack jobs (attack, stay, track); dogs track scent trails for the player.
- **Companion abilities as data**: e.g. `PlayBalalaika` (emote anim + sound event + morale/stamina aura + cooldown), `ShareVodka` (item use on target). Optional companion inventory.
- Tamed animals get persistent individual records; loyalty reused from [../10-psychology/companions.md](../10-psychology/companions.md).

### Bait

- Bait = strong scent source + food item; attracts via hunger + smell; wind matters (place upwind).
- Lure onto enemies: creatures attack nearest threat/prey on the way.
- **Bait suspicion**: survivors of bait traps remember type/location; legends rarely fall for it.

### Intimidation

| Stimulus | Effect |
|---|---|
| Fire, flares | Strong for most species |
| Gunfire near | Medium; habituates in hunted regions |
| Shouting, standing tall, advancing | Weak–medium; stronger vs solo |
| Group size | More humans → more fear |
| Alpha killed | Big pack fear spike |

Modifiers: starving → bolder; alphas resist; cornered fight; heavies defend near lair.

## Data

```cpp
// Sketch
struct FTameDef {
    TArray<FName> AcceptedFood; float TrustGainFeed, TrustLossDamage;
    TArray<float> Thresholds;              // wary, tolerant, follows, companion
    TArray<FCompanionAbilityRef> Abilities;// data-composed verbs
    bool bHasInventory; FName RequiredAnimSet;
};
struct FCompanionAbilityDef { FName Anim; FSoundEventRef Sound; FAuraEffect Aura; float Cooldown; FName ItemUse; };
```

## Runtime

```cpp
// Sketch
void OnPlayerInteraction(FCreatureRecord& C, EInteraction I, const FTameDef& D) {
    switch (I) {
    case EInteraction::FedAccepted: C.Trust += D.TrustGainFeed * (1 - C.Fear); break;
    case EInteraction::Damaged:     C.Trust -= D.TrustLossDamage; C.Fear += 0.3f; break;
    case EInteraction::CalmNear:    C.Trust += 0.01f; break;
    }
    if (C.Trust >= D.Thresholds.Last()) MakeCompanion(C, /*alpha=*/PlayerEntity);
}
```

Fear stimuli raise the `Fear` drive by species sensitivity (in `IntimidationSensitivity`), feeding courage vs threat.

## Interfaces

Reads: interactions, smell plumes, fear stimuli. Writes: trust, companion pack membership, pack jobs, ability effects.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Trust per feeding | — | 0.1 | 0–0.5 |
| Companion threshold | — | 0.9 | 0.5–1 |
| Flare fear (wolf) | — | 0.6 | 0–1 |
| Bait scent strength | × body | 5 | 1–20 |

## Budgets

Companion creature = near creature budget.

## Failure modes & fallbacks

Modded companion missing required anim set → cook error; companion lost (too far) → returns via path or waits at last position.

## Debugging

Trust meter, fear stimuli log, bait attraction lines, companion jobs.

## Tests & KPIs

- Flare scares a normal pack; starving pack only hesitates.
- Bait upwind attracts; downwind does not (within detection range).
- Validation passes for modded companion with required parts.
- KPIs: taming success, bait trap success, intimidation success.

## Modding

`TameDef` and companion abilities fully data (balalaika bear is a valid mod); scripts for exotic aura effects.

## Open questions

- Multiple companions at once (a pack of tamed dogs)?

## See also

[pack-behaviour.md](pack-behaviour.md), [drives-and-courage.md](drives-and-courage.md), [../10-psychology/companions.md](../10-psychology/companions.md)
