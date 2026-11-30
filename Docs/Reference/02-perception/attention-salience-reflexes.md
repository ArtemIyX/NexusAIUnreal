---
title: Attention, salience and reflexes
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - perception-overview.md
  - hearing-reception-masking.md
  - ../10-psychology/
related-adrs: []
---

# Attention, salience and reflexes

## Purpose

Explain **why an idle guard spins around at a shot behind him while a focused soldier keeps fighting**. Attention state decides how strongly the body reacts (reflex path) and how fast and well the mind interprets (cognitive path).

## Responsibilities / Non-goals

**Responsibilities:** attention state, salience computation, habituation, "explained" filtering, attention gating, reflex bands, cognitive latency, reaction delay buffer.

**Non-goals:** what to do strategically (utility/HTN); morale (psychology docs), though stress/arousal are shared inputs.

## Concepts

### Attention state

```cpp
// Sketch
struct FAttentionState {
    float     Arousal;          // 0 relaxed … 1 combat; decays slowly to baseline
    FVector3f FocusDir;         // aim dir, threat dir, task dir, scene (card game)
    float     FocusStrength;    // 0 diffuse … 1 tunnel (ADS, engaging)
    float     CognitiveLoad;    // #tracked threats, under fire, wounded, complex task
    float     Startle;          // short-term after a startle
    uint8     Habituation[MaxCategories][4];  // per category × direction quadrant
};
```

### Salience

```
Salience = Prior(category)        // gunshot 1.0, crack 1.0, explosion 1.0, scream 0.8, footsteps 0.3, door 0.4
         × Onset(category)        // impulsive pops out
         × SNRCurve               // barely audible → low
         × ProximityCurve
         × Novelty                // 1 − habituation
         × Unexplained            // matches known ally source → ×0.1
```

- **Unexplained (predictive):** sounds matching a known ally's believed position/activity are down-weighted. Wrong ally beliefs → realistic confusion.
- **Habituation:** per category × direction quadrant; repeated distant gunfire fades; recovers in ~30–60 s; closer or new direction → jump back.

### Attention gating (spotlight)

```
AttentionGain(dir) = inside focus cone:  1 + 0.5·FocusStrength
                     outside:            1 − 0.7·FocusStrength·(1 + CognitiveLoad)
S_eff = Salience × AttentionGain
```

### Reflex bands

| Condition | Reflex | Notes |
|---|---|---|
| **Startle override**: raw salience very high + proximity (crack near head, explosion < 20 m, shot < 10 m) | Flinch, duck, turn, weapon up | Ignores focus |
| `S_eff > OrientThreshold(Arousal)` | Orienting: head/eyes, then body; stop low-level activity; weapon ready | Threshold lower when relaxed |
| `S_eff > NoticeThreshold` | No body reaction; cognitive only | Typical for focused fighter |
| below | Nothing (habituation update) | |

Reflex outputs are **body commands** layered on the current behaviour plus HFSM event bits; they never change plans except startle → root interrupt.

### Latencies

| Path | Latency | Modifiers |
|---|---|---|
| Reflex | 100–250 ms | Arousal (relaxed: slightly slower but bigger startle), fatigue, substances |
| Cognitive | 300–1000 ms | Skill, stress (inverted U), cognitive load, primed direction (−100 ms inside focus) |
| Vision report | Same buffer as cognitive | |

## Data

```cpp
// Sketch — cooked AttentionProfile
struct FAttentionProfile {
    float OrientThreshold[4];      // by arousal band
    float NoticeThreshold;
    float StartleSalience, StartleDistance;
    float FocusInsideBonus, FocusOutsidePenalty;
    float HabituationGain, HabituationRecoveryPerSec;
    FFloatRange ReflexLatencyMs, CognitiveLatencyMs;
    float ArousalDecayPerSec;
};

struct FDelayedItem { uint64 ReadyReflexUs, ReadyCognitiveUs; uint32 SourceIndex; uint8 Modality; float Salience; };
```

## Runtime

```
OnInboxItem(item):
    s = Salience(item); sEff = s × AttentionGain(dir)
    band = ReflexBand(s, sEff, proximity, arousal)
    DelayBuffer.Push(item, readyReflex = arrival + reflexLatency, readyCog = arrival + cogLatency(primed?))

Per tick:
    for ready reflex items: EmitReflex(band)          // LookAt, Flinch, Crouch, WeaponReady + event bits
    for ready cognitive items (30 Hz staggered): Interpret → percept → beliefs → response profile
    UpdateHabituation(); DecayArousal(); UpdateFocus(from aim/threat/task)
```

The reflex head turn is perceptual action: it gives vision a chance, and resolves front/back confusion.

## Scenario matrix (reference behaviour)

| Situation | Result |
|---|---|
| Idle guard, shot behind 60 m | Orient + flinch (~0.4 s after shot), cognitive ~1 s, arousal → Danger, cover vs hypotheses, callout |
| Engaged, focus 0.9 north, shot behind 100 m | No body turn; fact `RearThreatProbability↑`, squad fact `FlankRisk(south)` → squad posts one `RearSecurity` job |
| Focused, bullet crack behind head | Startle override: duck to cover, then orient |
| Focused north, footstep 25 m behind | Not heard (masking + unattended) |
| Focused north, enemy reloads north 40 m | Primed: faster, better localized; `EnemyVulnerableWindow` |

## Interfaces

- In: inbox items, vision stage changes, smell percepts, snapshot (aim/head dirs), morale stress, activity attention state (sleep, card game).
- Out: reflex commands, HFSM event bits, percepts, attention facts (`FocusDir`, `Arousal`).

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| OrientThreshold (relaxed) | salience | 0.35 | 0.2–0.6 |
| OrientThreshold (combat) | salience | 0.75 | 0.5–0.95 |
| NoticeThreshold | salience | 0.15 | 0.05–0.3 |
| StartleDistance | m | 10 | 5–20 |
| FocusOutsidePenalty | × | 0.7 | 0.3–0.9 |
| HabituationRecovery | s | 45 | 20–120 |

## Budgets

Part of perception cognitive budget (≤ 0.6 ms avg AI thread).

## LOD

Far: arousal + simple notice threshold, no reflex animation. Very far: none.

## Failure modes & fallbacks

Missing focus info → diffuse attention (FocusStrength 0). Delay buffer overflow → drop lowest salience.

## Debugging

Per-listener: salience, attention gain, band fired, latency; spotlight cone overlay; habituation buckets.

## Tests & KPIs

- Scenario matrix above as automated scenario tests (Seeds ≥ 32).
- Reaction never before arrival + min latency.
- KPI: reflex/cognitive latency histograms per archetype.

## Modding

`AttentionProfile` per archetype/species; personality modifiers.

## Open questions

- Should attention spotlight support two focus cones (e.g. engaged + assigned sector)? Current: one cone + sector scan points.

## See also

[stimulus-response-profiles.md](stimulus-response-profiles.md) · [vision-detection-stages.md](vision-detection-stages.md) · [../10-psychology/](../10-psychology/) · [../13-daily-life/](../13-daily-life/)
