---
title: Special senses (psi, tremor, thermal) and phantom stimuli
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - perception-overview.md
  - stimulus-bus.md
  - ../11-creatures/
related-adrs: []
---

# Special senses

## Purpose

Support non-human and anomalous perception (psi sense, tremor sense, thermal vision) and psi **phantom stimuli** within the same perception pipeline, so they are explicit, readable and testable rather than hidden cheats.

## Responsibilities / Non-goals

**Responsibilities:** psi sense, tremor sense, thermal vision, phantom stimulus injection and later rejection, psi-protection modifiers.

**Non-goals:** psi control effects on bodies/players (creatures/psychology docs), creature behaviour.

## Concepts

### Psi sense (anomalous creatures)

- Senses "minds" within radius **through walls**: a deliberate, explicit wallhack.
- Readable: player gets a psi cue (audio/screen) while being sensed; psi protection gear lowers the signal.
- Produces percepts with moderate position error (no exact point), feeding tracks.

### Tremor sense (burrowers)

- Footstep stimuli emit `GroundVibration` with strength from gait and weight; soft ground transmits farther, rock/concrete less.
- Sneaking or standing still hides you.
- Percept: direction + distance band through ground.

### Thermal vision (some mutants, thermal gear)

- Vision variant: ignores darkness, foliage σ reduced (gaps easier), hot sources (fires, fresh corpses) attract attention.
- Implemented as a `VisionProfile` with modified contrast (heat vs background) and media σ multipliers.

### Phantom stimuli (psi attacks)

- Psi creatures inject stimuli with `Phantom` flag (truth-only): phantom sounds, visuals, voices, distorted localization.
- **AI believes them**: phantom tracks form, NPCs may shoot hallucinations.
- Phantoms fail consistency checks over time: no scent, no impacts, VisPair rays hit nothing, no sound repetition → confidence decays faster for skilled / psi-protected agents.

## Data

```cpp
// Sketch
struct FPsiSenseProfile { float Radius; float PositionSigma; float ProtectionResistMul; };
struct FTremorProfile   { float Threshold; float SoftGroundMul; float HardGroundMul; };
struct FThermalProfile  { float FoliageSigmaMul; float DarkPenalty /*0*/; float HeatContrastGain; };

struct FPhantomEmission {           // emitted by psi ability effects
    FStimulusEvent Event;           // Flags |= Phantom (truth)
    FEntityHandle  Targets[8];      // only these listeners receive it (psi affects specific minds)
    float          Duration;
};
```

## Runtime

```
Psi sense (10 Hz): for minds within radius (spatial index, ignores occlusion): percept with σ; psi protection scales signal.
Tremor (30 Hz): ground vibration events → attenuation by ground material path (coarse) → percept.
Thermal: VisPair march with thermal multipliers; contrast uses heat map from snapshot flags.
Phantom: delivered only to targeted listeners' inboxes; consistency checker per phantom-derived track:
     if (no supporting evidence for N s) and (skill or protection): confidence decay ×k
```

### Phantom consistency checks

| Check | Evidence that supports a track | Phantom fails because |
|---|---|---|
| Vision rays | VisPair point T > 0 on the believed body | Rays hit nothing at believed position |
| Impacts | Bullet impacts near agent from track direction | No projectiles exist |
| Smell (creatures, dogs) | Scent puffs from that position | No emitter |
| Repetition | Footsteps continue along plausible path | Sounds jump inconsistently |
| Squad corroboration | Other members perceive it | Only targeted minds received it |

Each failed check multiplies the phantom-derived track's confidence by `PhantomDecayMul` (skill and psi protection increase it). Agents shooting at phantoms produce real stimuli (shots), which is intended chaos.

### Psi protection

| Gear / trait | Effect |
|---|---|
| Psi helmet | Psi sense signal −60%, phantom acceptance −50%, faster rejection |
| Psi-blocker drug | Temporary −40% for duration |
| Veteran trait "psi-hardened" | Faster phantom rejection |
| Trauma (psi) | Higher phantom acceptance for days |

## Interfaces

- In: snapshot (minds = living agents with brain flag), ground materials, heat flags, psi ability effects.
- Out: percepts, psi-cue events for player feedback (player systems).

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| PsiSenseRadius | m | 30 | 10–80 |
| PsiPositionSigma | m | 4 | 1–10 |
| TremorThresholdWalk | strength | 0.3 | 0.1–0.6 |
| ThermalFoliageSigmaMul | × | 0.5 | 0.2–1 |
| PhantomMaxLifetimeUnsupported | s | 8 | 3–20 |

## Budgets

Small: few special-sense agents; included in creature budgets.

## LOD

Near only; far uses coarse presence checks; very far none.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No ground material data | Default soil transmission |
| Psi cue not shown (player system missing) | Sense still works; fairness risk logged as anomaly |
| Phantom target handle stale | Phantom dropped |
| Heat flags missing in snapshot | Thermal uses body-temperature default for living agents |
| Too many phantom emissions | Cap per psi creature (`MaxActivePhantoms`); oldest expire |

### Additional parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| PhantomDecayMul (rookie) | × per failed check | 0.85 | 0.7–0.95 |
| PhantomDecayMul (psi-protected) | × per failed check | 0.5 | 0.3–0.7 |
| MaxActivePhantoms per creature | count | 4 | 1–8 |
| TremorSoftGroundRange | m | 25 | 10–50 |
| TremorHardGroundRange | m | 6 | 2–15 |

## Debugging

Psi sense radius overlay, phantom markers (truth view), tremor rings, thermal contrast view.

## Tests & KPIs

- Phantom tracks never persist beyond max lifetime without evidence.
- Psi-protected agents discard phantoms faster (metamorphic).
- Standing still defeats tremor sense.
- Phantoms reach only targeted listeners (no leakage to untargeted agents).
- Thermal observers detect a target in medium foliage faster than normal vision (metamorphic).
- KPI: phantom shots fired per psi encounter; average phantom lifetime by protection level.

## Modding

New special senses via profiles; phantom types via psi ability assets. A mod phantom type declares stimulus category, targeting rule (LOS, radius), duration and cap. Script hooks may decide targets at low rate; never per-tick.

## Open questions

- Whether psi sense also works on the player in co-op through walls for all players equally (yes by default).

## See also

[smell-and-wind.md](smell-and-wind.md) · [other-stimuli.md](other-stimuli.md) · [../11-creatures/](../11-creatures/)
