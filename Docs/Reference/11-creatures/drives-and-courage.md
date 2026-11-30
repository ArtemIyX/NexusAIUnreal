---
title: Drives and courage
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [creatures-overview.md, ../04-decision/utility/utility-ai.md, ../03-memory-beliefs/memory-overview.md]
related-adrs: [adr-0004-dual-utility-selection]
---

# Drives and courage

## Purpose

Creatures act from **drives**, not doctrine. This doc defines drives, the fight/flight/freeze courage-vs-threat model, and the drive-based utility buckets that select creature behaviour.

## Responsibilities / Non-goals

**Responsibilities**: drive state and update; threat and courage computation; creature utility bucket layout; personality variation within species ranges.
**Non-goals**: pack coordination ([pack-behaviour.md](pack-behaviour.md)); attacks ([melee-and-grabs.md](melee-and-grabs.md)).

## Concepts

```cpp
// Sketch
struct FCreatureDrives {
    float Hunger, Fatigue, Fear, Aggression, Curiosity, PackBond, Pain;
};
struct FCreaturePersonality { float Boldness, Curiosity, Temper; };   // rolled within species range
```

- Drives rise/decay at species rates; activities satisfy them (eat, rest).
- **Courage vs threat** decides fight, test, or flee.

```
Threat  = Σ hostile/threat tracks: size, weapons/fire seen, numbers, damage dealt to us, proximity
Courage = Boldness × (1 + PackSizeBonus + AlphaPresent + HungerBoldness + TerritoryBonus(near lair))
          × (1 − Pain) × Health
Cornered (TQS flee query fails) → Courage × 2
```

| Relation | Behaviour |
|---|---|
| Courage ≫ Threat | Hunt / Attack |
| Courage ≈ Threat | Test / Display / Harass (circle, growl, feint lunges) — readability zone |
| Courage < Threat | Flee (or Freeze if prey and unnoticed) |

## Data

`DriveProfile` in `SpeciesDef`: baselines, rates, satisfaction mapping, courage weights, personality ranges. Fear sensitivities in `IntimidationSensitivity`.

## Runtime

### Utility buckets (dual utility)

```
Survival (5): Flee, EscapeGrab, AvoidHazard, DodgeCharge
Combat   (4): Attack(target), Lunge, Grab, Charge, Harass, Display, DefendLair
Pack     (3): DoPackJob, FollowAlpha, Regroup
Needs    (2): Eat(corpse/bait), Hunt(prey), Drink, Rest, ReturnToLair
Idle     (1): Wander, Groom, Howl, Sniff, Play
```

Considerations are drive values + belief facts (distance, threat, prey vulnerability, scent strength, time of day).

```cpp
// Sketch
float ComputeCourage(const FCreatureCtx& C) {
    float c = C.Pers.Boldness * (1.f + 0.15f * C.PackSizeNear + (C.AlphaNear ? 0.3f : 0.f)
            + 0.4f * C.Drives.Hunger + C.TerritoryBonus);
    c *= (1.f - C.Drives.Pain) * C.Health01;
    if (C.Facts.Cornered) c *= 2.f;
    return c;
}
float ComputeThreat(const FCreatureCtx& C) {
    float t = 0.f;
    for (const FTrack& T : C.Beliefs.HostileTracks())
        t += SizeFactor(T) * WeaponFactor(T) * ProximityFactor(T) * (T.Flags.Has(DamagedUs) ? 1.5f : 1.f);
    return t * C.Species.ThreatSensitivity * (1.f + C.RegionalFearOf(TrackKinds));
}
```

`CourageMinusThreat` is the main consideration across Combat and Survival buckets.

### Human categorisation by region

Species-regional memory decides whether armed humans are prey or threat (hunted regions → threat).

## Interfaces

Reads: beliefs, snapshot (health), pack state, territory maps, regional memory. Writes: facts `Courage`, `Threat`, `Cornered`, drives.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Hunger rate | /h | 0.08 | 0.01–0.3 |
| Fear decay half-life | s | 30 | 5–300 |
| Pack size bonus | per member | 0.15 | 0–0.3 |
| Cornered multiplier | × | 2 | 1–3 |
| Test band width | ratio | ±0.2 | 0.05–0.5 |

## Budgets

Courage/threat ≤ 4 µs per evaluation at 5 Hz.

## Failure modes & fallbacks

No tracks → threat 0 → Needs/Idle buckets.

## Debugging

Courage vs threat graph over time with drive bars; bucket winner.

## Tests & KPIs

- Metamorphic: more hunger → courage never decreases.
- Cornered animal attacks when no flee route.
- KPIs: flee vs attack ratio per species, time in "test" band.

## Modding

Drive profiles, weights and buckets in data.

## Open questions

- Should drives be visible via animation layers (thin, starving wolves)?

## See also

[pack-behaviour.md](pack-behaviour.md), [taming-bait-intimidation.md](taming-bait-intimidation.md)
