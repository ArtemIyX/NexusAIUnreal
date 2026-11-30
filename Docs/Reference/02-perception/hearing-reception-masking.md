---
title: Hearing — reception and masking
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - hearing-propagation.md
  - attention-salience-reflexes.md
related-adrs: []
---

# Hearing — reception and masking

## Purpose

Decide what **this particular listener** can actually hear: equipment, hearing damage, ambient noise and masking by loud sounds, and which sounds get its limited attention.

## Responsibilities / Non-goals

**Responsibilities:** SNR computation, noise floor model, hearing modifiers, inbox with salience-ranked capacity, hearing damage (temporary threshold shift).

**Non-goals:** loudness propagation (previous doc), direction error (next doc), reaction choice.

## Concepts

### Signal-to-noise

```
SNR = L_received − NoiseFloor(listener) − HearingModifiers
Heard if SNR > HearingThreshold(profile)
```

### Noise floor (masking)

```
NoiseFloor = max( EnvironmentAmbient(cell),          // wind, rain, generator room, fire crackle
                  AmbientSources nearby,             // music, generator, distant battle
                  Decay(recent loud sounds),         // 1–3 s decay
                  OwnActions )                       // own gun firing, own sprinting, own breathing
```

Consequences (intended gameplay):
- **In a firefight nobody hears footsteps.** Flanking engaged squads works, both ways.
- **After a fight, silence returns** and a reload click gives you away.
- **Rain and storms** make stealth easier; **thunder masks gunshots**.
- **Camp music** masks approach footsteps near the camp.

### Hearing modifiers

| Modifier | Effect |
|---|---|
| Helmet | −dB, narrower directionality |
| Active headset (Comtac-style) | Amplifies quiet, compresses loud |
| Hearing damage | Temporary threshold shift after nearby explosions/shots (tinnitus window) |
| Wounds, fatigue, stimulants, alcohol | Threshold up, classification worse |
| Sleeping | Large threshold increase; high-salience wakes (see daily life) |
| Species | Dogs: better High band; some mutants: Low band / tremor |

### Inbox

Fixed-size per listener: near 8–16 slots, far 2–4. When full, the **least salient** stimulus is dropped. Salience is defined in [attention-salience-reflexes.md](attention-salience-reflexes.md).

## Data

```cpp
// Sketch
struct FListenerState {
    float NoiseFloorDb;          // recomputed per tick
    float LoudDecayDb;           // decaying loud-sound contribution
    float ThresholdShiftDb;      // hearing damage, decays
    float ThresholdShiftUntil;
    uint8 EquipmentFlags;        // Helmet, Headset
    TFixedRing<FInboxItem, 16> Inbox;
};

struct FInboxItem { uint32 EventIndex; float ReceivedDb; float Snr; uint64 ArrivalUs; FVector3f PerceivedFrom; float Salience; };

struct FListenerProfile {        // cooked
    float HearingThresholdDb;
    float BandSensitivity[3];    // Low/Mid/High
    float DamageSusceptibility;
    float ClassificationSkill;
    uint8 InboxSize;
};
```

## Runtime

```
Per tick, per listener (SoA loop):
  NoiseFloor = max(envAmbient, ambientSources, loudDecay, ownActions)
  for each candidate from propagation:
      snr = received − NoiseFloor − modifiers(band)
      if snr < threshold: continue
      salience = ComputeSalience(...)      // attention doc
      Inbox.PushOrReplaceLeastSalient(item)
  // loud sounds also update LoudDecayDb and hearing damage
```

Hearing damage: received > `DamageDb` (e.g. 140 dB) → `ThresholdShiftDb += f(excess)` for 2–8 s.

## Interfaces

- In: propagation candidates, ambient conditions, own action flags from snapshot, equipment.
- Out: inbox items to delay buffer.

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| HearingThreshold (human) | dB SNR | 3 | 0–10 |
| LoudDecayTime | s | 2 | 1–3 |
| OwnGunfireFloor | dB | 70 | 50–90 |
| RainAmbient | dB | 50 | 35–65 |
| ThunderSpike | dB | 90 | 70–110 |
| DamageThreshold | dB | 140 | 125–150 |
| MaxShiftDuration | s | 8 | 2–15 |

## Budgets

Included in sound propagation budget (workers) + ≤ 0.1 ms AI thread for floor updates.

## LOD

Far: one noise floor per squad; inbox 2–4. Very far: none.

## Failure modes & fallbacks

Missing ambient grid → global weather value. Inbox overflow → salience-based drop (counted).

## Debugging

Per-listener panel: floor components, SNR per item, "why not heard" (e.g. "masked by own gunfire, −12 dB below floor").

## Tests & KPIs

- Engaged listener does not hear footsteps at 20 m (scenario).
- Post-fight silence: reload click heard at 15 m.
- Rain reduces footstep detection distance by designed ratio (metamorphic).
- KPI: share of stimuli dropped by inbox (should be low outside big fights).

## Modding

Listener profiles, equipment modifiers, ambient categories are data.

## Open questions

- Player hearing symmetry: share the same floor model in custom audio pipeline (recommended).

## See also

[hearing-propagation.md](hearing-propagation.md) · [sound-localization-error.md](sound-localization-error.md) · [attention-salience-reflexes.md](attention-salience-reflexes.md)
