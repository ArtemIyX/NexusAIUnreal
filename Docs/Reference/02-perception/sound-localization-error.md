---
title: Sound localization and classification error
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - hearing-reception-masking.md
  - ../03-memory-beliefs/navmesh-particle-filter.md
related-adrs:
  - ../00-overview/decisions/adr-0007-navmesh-particle-beliefs.md
---

# Sound localization and classification error

## Purpose

Turn a heard sound into an honest **percept**: a direction cone and distance range with realistic error, a possibly wrong category, and confidence. The AI should know "roughly from there", never the exact point.

## Responsibilities / Non-goals

**Responsibilities:** azimuth/elevation error, front–back confusion, distance estimate, misclassification, crack–thump logic, conversion of wedge to belief hypotheses, squad triangulation inputs.

**Non-goals:** track association and particle filter math (memory docs).

## Concepts

### Percept

```cpp
// Sketch
struct FSoundPercept {
    uint16    Category;            // may differ from truth
    uint8     ClassConfidence;     // 0..255
    float     Azimuth, AzimuthSigma;      // rad, world frame
    float     Elevation, ElevationSigma;  // large
    float     DistEstimate, DistLogSigma; // log-normal
    bool      FrontBackFlipped;
    uint64    TimeUs;
    uint32    TrackHint;           // filled by association
    uint8     WeaponClassGuess;    // veterans: AK vs M4 vs PKM
};
```

### Error model

| Error | Grows with | Shrinks with |
|---|---|---|
| Azimuth σ | Low SNR, Low band, indoor reverb, helmet | Skill, head turned toward source, repeated events |
| Front/back flip (5–15% at low SNR) | Low SNR, source near side axis | A head turn (reflex) resolves it |
| Elevation σ | Always large | Visual confirmation |
| Distance (log-normal ±30–60%) | Unknown loudness (suppressor), indoors | Experience with category, crack–thump |
| Misclassification | Low SNR, similar categories | Skill, repetition |

Examples:
- Suppressed shot → judged farther than real.
- Distant rifle at low SNR → "explosion?" or "door slam?" for a rookie; veteran → correct, maybe weapon class.
- Indoors → azimuth points to the portal with reverb error; distance mostly a guess.

### Crack–thump

- Rookie localizes the **crack** (perpendicular to trajectory) → wrong direction.
- Skilled: time gap Δt between crack and thump → distance ≈ Δt × 343 × v/(v−343) approximation; thump gives direction.

### Wedge → hypotheses

A percept is a wedge (azimuth ± kσ × distance range). Belief system samples nav polys inside the wedge:
```
weight = Gauss(azimuth) × LogNormal(distance) × walkablePrior
```
These feed `ThreatHypotheses` used by TQS and search.

### Triangulation

Two members hearing the same event from different positions and sharing callouts → squad intersects wedges → hypothesis collapse. Lone NPCs remain much less precise.

## Data

```cpp
// Sketch — cooked
struct FLocalizationSkill {
    float AzimuthBaseSigmaDeg;    // e.g. 8
    float AzimuthSnrSlope;        // σ growth per dB below 20 dB SNR
    float FrontBackFlipMax;       // at SNR ~0
    float DistanceLogSigma;
    float ClassificationAccuracy; // at high SNR
    bool  UsesCrackThump;
    bool  RecognizesWeaponClass;
};
```

## Runtime

```
for each released inbox item (after delay):
    rng = Seed(listenerId, eventSequence)          // deterministic
    σaz = base × bandMul × reverbMul × helmetMul + slope × max(0, 20 − SNR)
    az  = trueAzimuthFromPerceivedPos + rng.Gauss(σaz)
    if rng.Uniform() < flipProb(SNR, sideAngle) and !headTurnedRecently: az = mirrorFrontBack(az)
    dist = trueDist × exp(rng.Gauss(distLogSigma)) × suppressorBias
    category = Classify(trueCategory, SNR, skill, rng)
    → FSoundPercept → association → beliefs
```

Note: "true" here means the perceived position from propagation (portal position indoors), never source entity truth beyond perception.

## Interfaces

- In: inbox items, listener profile, head orientation from snapshot.
- Out: `FSoundPercept` to cognitive interpretation and belief system.

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| AzimuthBaseSigma | deg | 8 | 3–20 |
| FrontBackFlipMax | prob | 0.15 | 0–0.3 |
| ElevationSigma | deg | 25 | 10–45 |
| DistanceLogSigma | — | 0.35 | 0.15–0.6 |
| SuppressedDistanceBias | × | 1.6 | 1.0–2.5 |
| IndoorAzimuthExtra | deg | 10 | 0–25 |

## Budgets

Part of cognitive stage (≤ 0.6 ms avg AI thread for all perception cognition).

## LOD

Far: azimuth only with coarse σ, no flip modeling. Very far: none.

## Failure modes & fallbacks

Head pose missing → assume torso direction. Unknown category → "unknown noise" percept with low confidence.

## Debugging

Overlay: percept wedge vs true source; classification and confidence labels; crack/thump markers.

## Tests & KPIs

- Determinism per (listener, event) seed.
- Statistical: azimuth error distribution matches profile σ within tolerance (arena).
- Triangulation reduces hypothesis area by ≥ designed factor.

## Modding

Skill profiles and category confusion tables are data.

## Open questions

- Whether to expose weapon-class recognition to all factions or veterans only (current: skill-gated).

## See also

[hearing-propagation.md](hearing-propagation.md) · [../03-memory-beliefs/data-association.md](../03-memory-beliefs/data-association.md) · [../03-memory-beliefs/squad-knowledge-and-comms.md](../03-memory-beliefs/squad-knowledge-and-comms.md)
