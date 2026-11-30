---
title: Data association
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [tracks.md, ../02-perception/perception-overview.md]
related-adrs: [adr-0007-navmesh-particle-beliefs]
---

# Data association

## Purpose

Every new percept must either update an existing track or create a new one. Association decides "which entity is this?" — and it is allowed to be wrong in human-like ways.

## Responsibilities / Non-goals

**Responsible:** gating, scoring, assignment, track creation, merge and split.

**Not responsible:** percept generation (perception), track ageing (tracks).

## Concepts

1. **Gate:** likelihood of the percept under each track (Gaussian or summed particle likelihood) plus **plausibility** (could the entity have moved there since last update at its max speed?).
2. **Identity cues:** recognized individual (face, outfit, voice), weapon sound class ("same suppressed AK"), faction outfit, descriptor match, scent signature (creatures).
3. **Assignment:** best match above threshold → update; ambiguous or none → new track ("someone else?").
4. **Merge:** evidence shows two tracks are one entity (timing only consistent with one person; identity revealed).
5. **Split:** two things seen at once where one track was assumed.

Mistakes are features: decoys pull tracks to wrong places; two players moving together look like one until both seen (AI underestimates numbers).

## Data

```cpp
// Sketch
struct FPerceptRef {
    EPerceptModality Modality;      // Vision, Sound, Smell, Damage, Callout, Psi, Tremor
    FVector3f Mean; float Sigma;    // or wedge for sound/smell
    FWedge    Wedge;                // azimuth, sigma, dist range (if wedge)
    uint32    IdentityCue;          // recognized handle / descriptor / weapon class id
    uint32    Tick;
};

struct FAssocScore { uint16 TrackId; float LogLikelihood; bool Plausible; };
```

## Runtime

Per perception tick, per agent, for all matured percepts:

```cpp
// Sketch
void Associate(FAgentMemory& M, TArrayView<const FPerceptRef> Percepts, uint32 Now)
{
    for (const FPerceptRef& P : Percepts) {
        FAssocScore Best{0, -INF, false}, Second{0, -INF, false};
        for (FTrack& T : M.Tracks) {
            if (!KindCompatible(T, P)) continue;
            const float MaxTravel = MaxSpeed(T) * (Now - T.LastUpdateTick) * kTickSec + T.Sigma + P.Sigma;
            if (!WithinTravel(T, P, MaxTravel)) continue;                 // plausibility gate
            float L = (T.ParticleCount ? ParticleLogLik(M, T, P) : GaussLogLik(T, P));
            L += IdentityBonus(T, P);                                     // strong when recognized
            Rank(Best, Second, {T.TrackId, L, true});
        }
        const bool Ambiguous = Best.LogLikelihood - Second.LogLikelihood < AmbiguityMargin;
        if (Best.LogLikelihood > GateThreshold && !Ambiguous) UpdateTrack(M, Best.TrackId, P);
        else if (Best.LogLikelihood > GateThreshold && Ambiguous && P.IdentityCue) UpdateByIdentity(M, P);
        else CreateTrack(M, P);                                           // "someone else?"
        Trace(M, P, Best, Second);
    }
    TryMergeSplit(M, Now);
}
```

### Merge / split rules

| Rule | Condition |
|---|---|
| Merge | Same recognized identity; or one track Lost and the other appeared where the first's particles are dense, with consistent timing and no simultaneous observation |
| Merge descriptor → individual | Unmasked/recognized while matching descriptor |
| Split | Two simultaneous vision detections inside one track's gate |
| Swarm | Many small percepts inside an area → single Swarm area-track |

### Phantoms

Psi phantoms are ordinary percepts. They create/update tracks normally. Support checks fail over time (no scent, no impacts, rays hit nothing); psi-protected or skilled agents apply a faster confidence decay on tracks lacking multi-modal support.

## Interfaces

- In: matured percepts from delay buffer; identity cues from recognition.
- Out: track updates/creations/merges, trace records, learning observations (e.g. decoy discovered when a track evaporates at an investigated spot with only a thrown object found).

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| `GateThreshold` | log-lik | −6 | −10…−3 |
| `AmbiguityMargin` | log-lik | 1.0 | 0.3–3 |
| `IdentityBonus.Recognized` | log-lik | +8 | 4–12 |
| `IdentityBonus.WeaponClass` | log-lik | +1.5 | 0–3 |
| `MaxSpeedHuman` | m/s | 7 | 5–9 |

## Budgets

O(percepts × tracks) with ≤16 tracks: ≤ 1 µs per percept typical.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Track pool full on create | Evict lowest importance (tracks doc) |
| Oscillating assignment between two tracks | Hysteresis bonus for previous assignment |

## Debugging

Per-percept trace: candidates, log-likelihoods, gate result, chosen action (update/create/merge). Visual lines percept → track.

## Tests & KPIs

- Scenario: decoy sound → a track moves to decoy position (expected), later decays without support.
- Scenario: two players moving together → one track until simultaneously seen → split.
- Property: deterministic given same inputs.
- KPI: false merge rate, false split rate in arenas.

## Modding

Thresholds in `MemoryProfile`; identity-cue weights per faction/species.

## Open questions

- Scent signatures as identity cues for creatures — per-individual or per-species?

## See also

[tracks.md](tracks.md) · [navmesh-particle-filter.md](navmesh-particle-filter.md) · [truth-leak-guards.md](truth-leak-guards.md)
