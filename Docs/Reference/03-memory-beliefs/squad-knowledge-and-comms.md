---
title: Squad knowledge and communication
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [tracks.md, ../02-perception/hearing-propagation.md, ../05-squads-factions/communication-and-leadership.md]
related-adrs: [adr-0003-htn-for-squads, adr-0007-navmesh-particle-beliefs]
---

# Squad knowledge and communication

## Purpose

Knowledge moves between agents only through communication — callouts (sound events) and radio — with delay, range limits, masking and loss of detail. This doc defines the squad picture, faction intel, how messages degrade, triangulation, and **provenance** to avoid echo chambers.

## Responsibilities / Non-goals

**Responsible:** message content and encoding, delivery rules, fusion into squad picture, faction intel integration, provenance.

**Not responsible:** bark audio selection (dialogue/barks), sound propagation physics (perception).

## Concepts

```
Agent track ──callout (sound event)──► teammates in earshot ──► their tracks (degraded)
            ──radio (needs radio)────► squad picture ──► squad HTN sensors
                                                 └──► faction intel (slow, coarse)
```

- **Lossy:** "Contact, north-west, about a hundred meters" → direction bucket ± error, distance bucket; never the speaker's exact particles.
- **Frame conversion:** listener converts wedge from the speaker's **believed** position.
- **Delay:** speech duration + listener reaction (≈0.5–1.5 s); radio: transmit time + operator delay.
- **Range and masking:** callouts are sound events; gunfire masks them. Radio ignores masking but requires a radio + operator alive.
- **Disagreement is allowed:** individuals read own tracks + what they were told; a member who missed a callout acts on stale info.
- **Triangulation:** squad picture intersects wedges from different speakers.
- **Provenance:** each belief carries original observer, observation tick, modality. Relays don't count as independent confirmation.

## Data

```cpp
// Sketch
enum class ECommContent : uint8 { Contact, Moving, Lost, Grenade, Hazard, Down, Reloading, NeedHelp,
                                  Clear, ManDown, Order, Rumor };

struct FCommMessage {
    ECommContent Content;
    uint32  Speaker;
    uint8   DirBucket;           // 8 or 16 sectors relative to speaker
    uint8   DistBucket;          // close / 50 / 100 / 200 / far
    uint8   KindHint;            // human / mutant / sniper / vehicle
    uint16  CountHint;
    FProvenance Prov;            // original observer + tick + modality
    uint32  EmitTick;
    bool    bRadio;
};

struct FProvenance {
    uint32 OriginalObserver;
    uint32 ObservationTick;
    uint8  Modality;             // Seen, Heard, Told, Intel, Instinct
    uint8  HopCount;
};
```

### Squad picture

Fused tracks (≤16) with per-source contributions; particle pool 512; viewshed grid; cleared map (high-res local); fight-scope learning profile.

### Faction intel

Per region: known hostiles summary, danger map (coarse), known places, player profile, rumours with credibility.

## Runtime

1. Agent decides to call out (utility/HFSM, doctrine: quiet comms during stack-up) → emits **sound event** with `FCommMessage` payload (loudness by doctrine: whisper / shout).
2. Hearing pipeline delivers to listeners (range, portals, masking, delay).
3. Listener decodes: wedge from speaker's believed position → association (modality `Told`, lower weight).
4. Squad picture fusion on arrival: if a contribution with the same `OriginalObserver + ObservationTick` exists, update instead of adding confidence.
5. Radio: delivered to all squad members with radio + to squad picture after delay; to faction when reported (radio to base or physical return).
6. Faction report delay → integrate into intel; generate rumours (credibility decays with hops; distortion: exaggerated counts, wrong descriptor).

### Confidence fusion with provenance

```cpp
// Sketch
float FuseConfidence(const TArray<FContribution>& C) {
    // group by independent origin; within group take max; across groups noisy-OR
    float NotSeen = 1.f;
    for (auto& G : GroupByOrigin(C)) NotSeen *= (1.f - G.MaxConfidence);
    return 1.f - NotSeen;
}
```

## Interfaces

- In: agent tracks, comm intents from HFSM verbs (`Callout`), sound delivery, radio state.
- Out: listener tracks, squad picture facts (`EnemyKnown`, `EnemyInBuilding`, `FlankRisk`…), faction intel, rumours, trace.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| `CalloutLoudness.Shout` | dB@1m | 85 | 70–95 |
| `CalloutLoudness.Whisper` | dB@1m | 45 | 35–55 |
| `SpeechDuration` | s | 1.0 | 0.5–2 |
| `ToldWeight` | 0–1 | 0.6 | 0.3–0.9 |
| `RadioDelay` | s | 1.5 | 0.5–5 |
| `FactionReportDelay` | s | 60 | 10–600 |
| `RumorCredibilityPerHop` | × | 0.7 | 0.4–0.9 |

## Budgets

Messages are rare (≤ dozens/s); fusion ≤ 0.05 ms/tick.

## Failure modes & fallbacks

| Failure | Behaviour |
|---|---|
| Radio operator killed | Squads revert to voice-only; platoon coordination degrades (intended) |
| Callout masked | Teammates miss it (intended) |
| Echo loops | Prevented by provenance grouping |

## Debugging

Message log with sender, listeners reached, delays, masked recipients; provenance chain on every track ("from Vasya's glimpse 14 s ago, relayed by leader").

## Tests & KPIs

- Property: relayed info never increases fused confidence beyond original observation.
- Scenario: two members hearing same shot from different positions → squad σ shrinks ≥ 50%.
- Scenario: callout during heavy gunfire → some teammates miss it.
- KPI: communication latency, squad picture accuracy.

## Modding

`CommProfile` per faction (loudness, radio availability, discipline, languages understood).

## Open questions

- Should enemies understand each other's callouts (language per faction)? Current default: same language unless doctrine sets otherwise.

## See also

[tracks.md](tracks.md) · [episodic-spatial-social.md](episodic-spatial-social.md) · `05-squads-factions/`
