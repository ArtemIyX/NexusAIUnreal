---
title: Vision — VisPair and detection stages
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - vision-candidates-and-rays.md
  - vision-foliage-density.md
  - ../07-combat/aim-model.md
related-adrs: []
---

# Vision — VisPair and detection stages

## Purpose

Turn ray results into **gradual detection** (Glimpse → Noticed → Identified → Recognized) with stealth that works but isn't an exploit, and provide the **single visibility record** that both detection and aiming use (fixes "ignores you, then headshots you").

## Responsibilities / Non-goals

**Responsibilities:** VisPair record, visibility V, detection accumulator, stages with hysteresis, decay, recognition (faction/individual), suspicion tracks.

**Non-goals:** aiming math (combat docs), ray scheduling.

## Concepts

### VisPair: single source of truth

```cpp
// Sketch
enum class EVisStage : uint8 { None, Glimpse, Noticed, Identified, Recognized };
struct FVisPair {
    FEntityHandle Target;
    EVisStage Stage;
    float     Accum;               // [0..1+]
    float     Visibility;          // weighted V, filtered
    uint8     PointMask;
    float     PointT[8];
    uint16    PointTestTick[8];
    uint32    LastSeenTick;
    FVector3f LastSeenPos;         // observer's estimate
    float     AngularSize;
    uint8     Priority;
};
```

```
V = Σ weight_p × T_p × (tested recently ? 1 : decay)
weights: head .15, chest .30, pelvis .15, shoulders .10 each, knees .07 each, weapon .06
```

Detection, aiming, cover evaluation and debugging all read the same record.

### Detection gain

```
gain/s = AngularSize × V × Contrast(light, camo vs background, sky silhouette, flashlight/laser)
       × Motion(speed, peripheral boost) × FovZone × AttentionGain × Arousal
       × Skill × (1 − Fatigue) × Equipment(NVG, thermal, scope) × Familiarity(re-acquisition ×2–3)
```

### Stages

| Stage | Threshold | Meaning | Reaction |
|---|---|---|---|
| Glimpse | 0.15 | "Did something move?" | Reflex head turn (fovea → higher gain) |
| Noticed | 0.35 | "Something's there" | Suspicion track, arousal↑, slow down, callout |
| Identified | 0.7 | "A person, there" | Precise track; may engage if hostile known |
| Recognized | 0.9 + recognition range | Faction / individual | Relations apply |

- Hysteresis: up at threshold, down at threshold − margin after min time.
- Decay when not visible: slow after Identified, faster from Glimpse; slower while observer looks at hypothesis area.
- Recognition requires distance and cues (outfit, face). At 300 m: Identified, faction unknown → wary encounters.

### Stealth

- Low gain keeps the accumulator under Identified; Glimpse/Noticed still cause head turns and investigation.
- Repeated suspicion in the same area escalates; squad posts `Investigate`.
- Player gets feedback (head turn, "Huh?") instead of surprise headshots.

### Coupling to aim (summary)

Aimed fire requires `Stage ≥ Identified` + hostile + a body point with T > 0.3 tested within ~150 ms. Otherwise suppressive fire at hypotheses (wide spread). Accuracy degraded by `1 − V`. See [../07-combat/aim-model.md](../07-combat/aim-model.md).

### Light percepts without a body

Flashlight beam, muzzle flash, campfire seen → separate light percept ("flash in that window") feeding hypotheses even when the body isn't visible.

## Data

Cooked `VisionProfile`: FOV zones, accumulator weights, thresholds, decay rates, recognition distances, equipment multipliers.

## Runtime

```
Per perception tick for each VisPair:
    V = WeightedVisibility(PointT, ages)
    if V > 0: Accum += gain(...) × dt  else Accum -= decay(stage) × dt
    stage = ApplyHysteresis(Accum, stage, minTime)
    on stage change → delay buffer → cognitive → beliefs (track create/update, identity)
```

## Interfaces

- In: VisPair point T from rays, snapshot (target speed, stance, light), attention state, equipment.
- Out: stage changes, light percepts, identity cues → beliefs; VisPair read by aim and TQS.

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| GlimpseThreshold | accum | 0.15 | 0.05–0.3 |
| NoticedThreshold | accum | 0.35 | 0.2–0.5 |
| IdentifiedThreshold | accum | 0.7 | 0.5–0.85 |
| HysteresisMargin | accum | 0.08 | 0.03–0.15 |
| RecognitionRangeFaction | m | 120 | 50–250 |
| RecognitionRangeFace | m | 25 | 10–40 |
| FamiliarityBonus | × | 2.5 | 1–4 |

## Budgets

Accumulator updates part of cognitive budget.

## LOD

Far: squad-level stage; individual pairs only when engaged. On promotion: seeded from squad stage.

## Failure modes & fallbacks

Missing pose → chest-only points. Light probe missing → time-of-day contrast.

## Debugging

Pair panel: T per point, V, gain breakdown, accumulator with thresholds, stage history; "how did he hit me" link to aim trace.

## Tests & KPIs

- Aimed fire never without a recently visible point (invariant across all scenarios).
- Stealth scenario: crawling in shadow at 40 m stays below Identified ≥ designed rate.
- KPI: detection time distributions by light/foliage/stance/motion.

## Modding

Vision profiles, camo multipliers per outfit/environment.

## Open questions

- Per-environment camo tables (forest/urban/snow) — authored vs derived from material colour.

## See also

[vision-candidates-and-rays.md](vision-candidates-and-rays.md) · [vision-foliage-density.md](vision-foliage-density.md) · [../03-memory-beliefs/tracks.md](../03-memory-beliefs/tracks.md)
