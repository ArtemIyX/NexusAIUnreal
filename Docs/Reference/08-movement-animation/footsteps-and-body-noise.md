---
title: Footsteps and body noise
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [locomotion-and-avoidance.md, intents-and-body-channels.md]
related-adrs: []
---

# Footsteps and body noise

## Purpose

The hearing model starts at the body. Footsteps and body noises are emitted by the movement/animation side into the **stimulus event system** (decision B contract) for AI and player alike. Symmetry matters: if the player hears an AI's boots on metal, the AI hears the player the same way. This document defines sources, loudness drivers, coalescing, the event contract and far-tier emission.

## Responsibilities / Non-goals

**Responsibilities**
- Define body-noise sources and their triggers (animation events, movement state).
- Compute loudness at 1 m from gait, weight, footwear, surface, gear.
- Emit events with simulation time, coalesced once, in deterministic order.
- Emit ground-vibration (tremor) events for burrower species.
- Far-tier emission without animation.

**Non-goals**
- Sound propagation and reception (perception: hearing docs).
- Player audio playback (audio system; it may share the same events).

## Concepts

| Source | Trigger | Loudness drivers |
|---|---|---|
| Footstep | Foot-plant anim event | Gait, weight (encumbrance), footwear, **surface material** (Box3D ground hit: grass, gravel, metal, wood, water) |
| Gear rattle | Movement with loose gear | Encumbrance, gear tags |
| Breathing | Exhaustion | Stamina |
| Weapon handling | Mag out/in, bolt, safety, swap | Item definitions |
| Prone/crawl | Movement in prone | Surface (bush rustle) |
| Bush rustle | Moving through foliage volumes | Speed × foliage density (also a visual "bush moved" cue) |
| Water | Wading/splashing | Speed × depth |
| Tremor | Footsteps, landing, running | Weight × gait (for tremor-sense species) |

Sneaking is quieter by gait and animation (smaller, slower steps). Quiet movement below a threshold emits a summarised "quiet movement" event every 0.5 s instead of per step.

## Data

Sketch:

```cpp
struct FSoundEvent {
    double    SimTime;          // simulation time (speed-of-sound delays, ordering)
    FVector3f Pos;
    uint32    SourceEntity;     // ground truth: readable only by perception (truth-leak boundary)
    uint16    Category;         // cooked SoundStimulusDef id
    uint8     Count;            // coalesced count
    uint8     Flags;            // Impulsive, Continuous, Moving, Indoor
    float     Loudness1m;       // dB SPL at 1 m
    uint32    RoomId;           // 0 = outdoors
};

struct FSurfaceAcoustics {      // data: per physical material
    float FootstepDbOffset;     // metal +, grass −
    uint8 Category;             // FootstepMetal, FootstepGrass...
};
```

## Runtime

1. Animation emits foot-plant events (near tier) → movement system reads ground material under the foot (Box3D hit cached from ground check).
2. Loudness = category base + gait offset + encumbrance offset + surface offset + footwear offset (dB).
3. Below a per-category emit threshold → accumulate into a "quiet movement" summary.
4. Event written to the per-thread stimulus buffer with `SimTime`.
5. **Coalescing happens exactly once**, in the stimulus event system, before delivery to the AI thread (per-step footsteps kept; bursts and quiet movement summarised).
6. Delivery via lock-free double buffer; events sorted by (SimTime, SourceEntity) for determinism.

### Far tier

No animation: emit footsteps at gait cadence from velocity (one per step interval), same loudness rules, using the coarse ground material of the nav poly.

## Interfaces

| Direction | Interface |
|---|---|
| In | Anim foot-plant events, movement state (gait, stance, speed), inventory encumbrance, ground material |
| Out | `FSoundEvent` stream to stimulus system; tremor events |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Quiet movement summary interval | 0.5 s | 0.25–1.0 |
| Sprint offset | +8 dB | 4–12 |
| Sneak offset | −10 dB | −15 to −6 |
| Heavy encumbrance offset | +4 dB | 0–8 |
| Metal surface offset | +6 dB | 3–10 |
| Grass surface offset | −6 dB | −10 to −3 |

## Budgets

- Emission ≤ 0.5 µs per event; footstep events count toward the 256 events/tick cap after coalescing.
- No allocations; per-thread fixed buffers.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Ground material unknown | Use nav poly area type default |
| Buffer full | Drop lowest-loudness events first; count drops in telemetry |

## Debugging

- Overlay: footstep markers with dB and surface; quiet-movement summaries.
- Per-agent noise meter (dev) to tune stealth.

## Tests & KPIs

- Symmetry: same footstep event for player and AI on same surface/gait (unit test).
- Metamorphic: metal louder than grass; sprint louder than walk; sneak quieter than walk.
- Determinism: same input movement → same event stream.
- KPIs: events per second per agent by gait, drop count.

## Modding

Surface acoustics, footwear and gear rattle tags are data; new materials need only a `FSurfaceAcoustics` entry.

## Open questions

- Snow/mud footprints as visual tracking trail (environment awareness) — emit from the same foot-plant event?

## See also

- [locomotion-and-avoidance.md](locomotion-and-avoidance.md)
- [reactions-suppression-injuries.md](reactions-suppression-injuries.md)
