---
title: Perception profile editors
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 02-perception/perception-overview.md
  - 02-perception/stimulus-response-profiles.md
  - 11-creatures/smell-and-wind.md
related-adrs: []
---

# Perception profile editors

## Purpose

Author and tune all perception data — sound stimuli, material acoustics, listener/attention/vision/smell/awareness profiles and stimulus response profiles — with **calculators that call the real runtime math**, so designers can answer "will he hear/see/smell this?" without playing.

## Users

| User | Use |
|---|---|
| Designers | Detection tuning, response rules |
| Audio designers | Loudness and categories of game sounds |
| AI programmers | New signatures, profiles, budgets |
| Modders | New sound categories, creature senses |

## Features

- One editor shell with tabs per asset type.
- Calculators: Hearing, Vision, Smell, Hazard awareness.
- Charts: detection time vs distance/stance/light; audibility vs distance indoor/outdoor.
- Profile comparison (two archetypes side by side).
- Live mode: select PIE agent → show its profile values and current inputs.

## Asset fields edited

| Asset | Fields |
|---|---|
| `SoundStimulusDef` | Category, Loudness1m (dB), Band (Low/Mid/High), MaxRange, Onset (Impulsive/Continuous), SaliencePrior, CoalesceWindow, ThreatClass, Ambient (bool) |
| `MaterialAcoustics` | Wall loss, door open/closed loss, window loss, footstep dB per surface × gait, splash |
| `ListenerProfile` | HearingThreshold, Helmet/Headset modifiers, LocalizationSkill, ClassificationSkill, FrontBackConfusion |
| `AttentionProfile` | Orient/Notice thresholds per arousal band, FocusGainInside/Outside, StartleBands (distance, salience), Habituation rate/recovery, Reflex latency range |
| `VisionProfile` | FOV zones (angles, gains), accumulator weights, stage thresholds + hysteresis, decay rates, recognition distances, refresh rates per stage, fairness floor |
| `SmellProfile` | Sensitivity, puff detection threshold, trail tracking skill, emitter strengths (body, sweat, blood, food, bait) |
| `StimulusResponseProfile` | Rows: percept (category, distance class, relation to focus, arousal band) → arousal delta, HFSM events, facts, squad facts, callouts |
| `AwarenessProfile` | Detectable hazard signatures, recognition delay/accuracy, prediction skill, equipment flags |

## UI layout (text mock)

### Shell

```
┌ Perception Profiles ──────────────────────────────────────────────────────────────────┐
│ [Sounds] [Materials] [Listener] [Attention] [Vision] [Smell] [Responses] [Awareness]   │
│ Asset: [VP_HumanVeteran ▾]  Compare with: [VP_HumanRookie ▾]   [Live: Agent 17 ▾]      │
└───────────────────────────────────────────────────────────────────────────────────────┘
```

### Vision tab + calculator

```
┌ Vision: VP_HumanVeteran ───────────────────────┬ Calculator ────────────────────────────┐
│ FOV fovea ±10° ×1.0 | central ±30° ×0.6 |       │ Target: Crouch  Speed 1.2 m/s          │
│     periph ±100° ×0.2 (motion ×3)              │ Light 0.3 (dusk)  Foliage σ·dl 0.8     │
│ Weights: angular 1 · exposure 1 · contrast 1   │ Distance 60 m  Zone central            │
│ Stages: Glimpse .15 Noticed .35 Ident .70      │ Observer arousal Alert, focus .4       │
│         Recognized .90 (≤ 80 m)                │ → gain 0.41/s                          │
│ Hysteresis .08  MinStageTime .3 s              │   Glimpse 0.4 s · Noticed 0.9 s        │
│ Refresh: engaged 30 Hz · ident 12 · cand 3     │   Identified 1.7 s · Recognized —      │
│ Fairness floor: engaged full refresh ☑         │ [Chart: time-to-identify vs distance]  │
└────────────────────────────────────────────────┴────────────────────────────────────────┘
```

### Hearing calculator

```
┌ Hearing calculator ─────────────────────────────────────────────────────────────┐
│ Stimulus [Gunshot_AK ▾] 155 dB  Listener [LP_Veteran ▾]  Distance [120 m]        │
│ Path: (•) outdoor (horizon blocked ☐)  ( ) indoor portals [U1→landing→H→D2]      │
│ Noise floor [34 dB]  Arousal [Alert]  Focus dir offset [150°] focus [0.9]        │
│ → received 92 dB · SNR 58 · salience .95 · S_eff .31 · band: NOTICE (no reflex)  │
│   azimuth σ 6° · front/back flip 3% · distance est. 70–180 m · arrival 0.35 s    │
└──────────────────────────────────────────────────────────────────────────────────┘
```

### Response table

```
┌ Responses: SRP_HumanDefault ─────────────────────────────────────────────────────┐
│ Percept        Dist   Focus   Arousal  → Arousal  Events            Facts/Callout│
│ Gunshot        Near   any     Relaxed     +0.6    HeardGunfire     ThreatNear… │
│ Gunshot        Far    any     Relaxed     +0.3    HeardDistant     CombatInArea│
│ Gunshot        any    outside Combat       0      —                FlankRisk   │
│ BulletCrack    any    any     any          +0.4   UnderFire        Suppression │
│ [+ Row] [Duplicate] [Test percept…]                                             │
└──────────────────────────────────────────────────────────────────────────────────┘
```

## Validation

| Rule | Severity |
|---|---|
| Stage thresholds not monotonic | Error |
| Hysteresis margin ≥ smallest stage gap | Error |
| Engaged refresh below fairness floor | Error |
| MaxRange missing or above global cap | Error |
| Response rows overlapping with conflicting outputs | Error |
| Sound category without SoundStimulusDef used by audio events | Warning |
| Response row without outputs | Warning |
| Smell profile on species without smell sense flag | Warning |

## Workflows

**Audio designer: new sound**
1. Create `SoundStimulusDef` (or from audio event link).
2. Use hearing calculator to check audibility against design table (e.g. "suppressed pistol inaudible beyond 60 m outdoors").
3. Validate; cook.

**Designer: tune detection**
1. Adjust vision weights/thresholds.
2. Check chart vs target curves (detection time per stance/light).
3. Run perception scenario subset → KPI diff (detection time distributions).

**Modder: new creature senses**
1. Create Smell/Vision/Listener profiles for the species.
2. Use calculators; add response rows; cook.

## Live preview / debug integration

- Live mode shows the selected agent's current perception inputs; "send to calculator" copies a real situation into the calculator.
- Perception inspector links back to the exact profile row/threshold used.

## Hot reload

Profiles are tables; hot reload applies on next perception tick (accumulators preserved).

## CI hooks

- Calculator golden values (target curves) as tests: detection time and audibility tables must stay within bands.
- Changed profile → perception scenarios + stealth arena KPI diff.

## Integration

Calculators call the same runtime functions as the game; cooked into perception tables; generates `reference/stimulus-categories.md`.

## Open questions

- Should audio middleware events auto-create stimulus defs? Proposed: optional link, never automatic.

## See also

- [blackboard-layout-editor.md](blackboard-layout-editor.md)
- [../debugging/inspectors.md](../debugging/inspectors.md)
