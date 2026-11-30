---
title: Tracks
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [memory-overview.md, ../02-perception/vision-detection-stages.md]
related-adrs: [adr-0007-navmesh-particle-beliefs]
---

# Tracks

## Purpose

A **track** is an agent's belief about one entity — which may be wrong about *which* entity it is. Tracks are the core of working memory and the single source for "where is the enemy / ally / stranger".

## Responsibilities / Non-goals

**Responsible:** state per known entity (position belief, identity, faction guess, threat, flags), life cycle, decay, capacity and eviction.

**Not responsible:** how positions spread when unseen ([navmesh-particle-filter.md](navmesh-particle-filter.md)), matching percepts to tracks ([data-association.md](data-association.md)).

## Concepts

### Life cycle

```
            vision Identified                     not seen > Recent timeout
  (new) ───────────────────────► VISIBLE ──────────────────────────► RECENT
    │   sound / noticed / report    ▲   ▲                                │ not seen > Lost timeout,
    │                               │   └──── re-seen ───────────────────┤ or particles diverged
    └──────────► RECENT (wide) ─────┘                                    ▼
                                                    search exhausted   LOST ──► search behaviour
                                    STALE ◄──────────────────────────────┘
                                      │  → episodic memory ("enemy was around the barn")
                                      ▼
                                   forgotten (evicted)
```

| State | Position representation | Used for |
|---|---|---|
| Visible | Point + small σ (vision) | Aim, engage |
| Recent | Gaussian, σ grows with time × speed | Pre-aim, hold angles |
| Lost | Particles on navmesh | Search, cover vs hypotheses, flank guesses |
| Stale | None, "area was dangerous" | Danger map, caution |

### Identity

```
Identity
  FactionGuess + confidence   ← outfit, insignia, behaviour, origin
  Individual                  ← face (close), voice, known gear, "the guy who robbed me"
  Descriptor                  ← unidentified: "masked man with scoped SVD"
```

Disguise changes `FactionGuess`; masks keep `Individual` empty. Descriptor and individual merge when identity is revealed.

### Kinds

`Unknown`, `Human`, `Mutant`, `Vehicle`, `Swarm` (area entity — a moving region with density), `Phantom` is never a kind: phantoms are ordinary tracks whose evidence fails over time.

## Data

```cpp
// Sketch — AI-owned SoA pool row (no UObjects)
enum class ETrackState : uint8 { Visible, Recent, Lost, Stale };
enum class EEntityKind : uint8 { Unknown, Human, Mutant, Vehicle, Swarm };

struct FTrack {
    uint16      TrackId;
    EEntityKind Kind;
    uint32      BelievedIdentity;     // entity handle if recognized; 0 = anonymous
    uint32      DescriptorId;         // for unidentified actors
    uint8       FactionGuess;
    uint8       FactionConfidence;    // 0..255
    ETrackState State;

    FVector3f   Mean;                 // when well localized
    float       Sigma;                // 1σ radius, meters
    uint8       ParticleCount;        // 0 = Gaussian only
    uint16      ParticleOffset;       // into agent particle pool

    FVector3f   Velocity;
    uint32      LastSeenTick, LastHeardTick, LastUpdateTick;
    float       Confidence;           // exists & roughly there [0..1]
    float       ThreatEstimate;       // weapon, attacked us, armor, numbers

    uint16      Flags;                // AttackedMe, AttackedSquad, Wounded, Reloading, Healing,
                                      // InBuilding, Fleeing, Pushing, ProbablyDown, Controlled
    FProvenance Sources;              // see squad-knowledge-and-comms.md
};

inline float Importance(const FTrack& T, uint32 Now) {
    const float Recency = Exp(-(Now - T.LastUpdateTick) * kTickSec / 30.f);
    return T.Confidence * (0.25f + T.ThreatEstimate) * Recency;
}
```

## Runtime

Per perception tick (30 Hz, staggered):

1. Association updates/creates tracks from percepts.
2. **Ageing:** Visible → Recent after `RecentTimeout` without vision; Recent: `Sigma += Speed * dt`; Recent → Lost when `Sigma > SigmaToParticles` (seed particles from Gaussian) or `LostTimeout`.
3. Lost → Stale when the particle filter reports search exhausted (all modes observed, weights collapsed, reinjection budget spent).
4. **Decay:** `Confidence *= exp(-dt / DecayTau(flags, personality))`.
5. Capacity: if full, evict min `Importance`; write episode if `ThreatEstimate` high or `AttackedMe`.
6. Mark dirty for derived facts.

### Decay rules

| Thing | Faster when | Slower when |
|---|---|---|
| Confidence | Low threat, only a glimpse | AttackedMe, killed teammate, high threat |
| Position | Target fast | Camping, wounded |

Personality: vigilant → slow suspicion decay; lazy → fast; vengeful → keeps `AttackedMe` tracks long.

### Death and "probably down"

AI never knows truth of death. Seen fall + no motion → `ProbablyDown` flag; confirm-kill or caution behaviours read it. Playing dead is possible.

## Interfaces

- Read API (decision layers): `GetTrack`, `ForEachHostile`, `PrimaryThreat`, `TrackModes(trackId)` (≤4 clustered modes).
- Write API: **perception, association, comms only**.
- TQS context `ThreatHypotheses` = modes of hostile tracks weighted by confidence × threat.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| `RecentTimeout` | s | 2 | 1–5 |
| `LostTimeout` | s | 20 | 10–60 |
| `SigmaToParticles` | m | 6 | 3–15 |
| `DecayTau.Glimpse` | s | 15 | 5–60 |
| `DecayTau.Identified` | s | 120 | 30–600 |
| `DecayTau.AttackedMe` | s | 600 | 120–3600 |
| `MaxTracksNear / Far` | count | 16 / 4 | 8–32 / 2–8 |

## Budgets

~128 B per track; 16 tracks near. Update cost ≤ 2 µs per track per tick.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Handle of believed body invalid (destroyed) | Keep belief, unbind body |
| Two tracks for one entity | Merge on contradiction evidence (association) |
| Wrong faction guess | Corrected by recognition; behaviour follows belief meanwhile (intended) |

## Debugging

Track list per agent with state, σ, identity, flags, provenance; ghost overlay belief vs truth; timeline of state changes.

## Tests & KPIs

- Property: states only transition along allowed edges.
- Property: eviction never removes the engaged target track.
- Scenario: target hides 30 s → track Lost, particles present; re-seen → Visible within one perception tick of Identified.
- KPI: track churn per minute; false merges; belief error vs time.

## Modding

`MemoryProfile`: decay taus, capacities, eviction weights. Read-only access for scripts.

## Open questions

- Swarm area-tracks: single polygon set or density grid representation?

## See also

[navmesh-particle-filter.md](navmesh-particle-filter.md) · [data-association.md](data-association.md) · [derived-facts.md](derived-facts.md)
