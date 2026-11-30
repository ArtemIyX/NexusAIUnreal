---
title: Stimulus bus
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../01-core-runtime/threading-and-frame-timeline.md
  - ../01-core-runtime/determinism-and-rng.md
  - perception-overview.md
related-adrs:
  - ../00-overview/decisions/adr-0001-ports-and-async-tickets.md
---

# Stimulus bus

## Purpose

The stimulus bus carries **world events that can be perceived** (sounds, lights, smells, damage, special signals) from the ECS world to the AI perception service. It is the contract between the game's event system and AI.

## Responsibilities / Non-goals

**Responsibilities**
- Define the stimulus event format and categories.
- Guarantee the **stimulus event contract** (below).
- Coalesce repetitive events **exactly once**, before AI sees them.
- Deliver events to the AI thread lock-free, in deterministic order.

**Non-goals**
- Propagation and reception (done per listener in hearing/vision/smell docs).
- Gameplay audio playback (the audio engine is separate; it may share event sources).

## Concepts

### Who emits what

The AI never polls the world for stimuli. ECS systems emit events as a side effect of what they already do. Emission is owned by a **separate event system** (decided with the user), not by Flecs observers inside AI.

| Emitter (ECS system) | Stimuli |
|---|---|
| Weapon system | `Gunshot`, `SuppressedShot`, `BulletCrack`, `BulletImpact`, `Reload`, `MagDrop`, `DryFire`, `WeaponSwitch`, `MuzzleFlash` (light) |
| Movement system | `Footstep(surface, gait)`, `JumpLand`, `Prone`, `BushRustle`, `WaterSplash`, `LadderClimb`, `GroundVibration` |
| Interaction system | `DoorOpen/Close/Breach`, `GlassBreak`, `ContainerSearch`, `ItemPickup` |
| Explosives / physics | `Explosion`, `GrenadeBounce`, `GrenadePinPull`, `DebrisFall` |
| Voice / AI | `Callout(content)`, `Command(content)`, `Scream`, `Pain`, `Talk`, `Radio` |
| Activities | `Music`, `Laughter`, `CampfireLight`, `CookingSmell` (continuous sources) |
| Hazards | Signatures from `HazardDef` (fire crackle, detector beep, gas smell, psi noise) |
| Creatures | `Howl`, `Growl`, `ScentEmit` (smell puffs) |

### The stimulus event contract

1. **Sim-time stamps.** Every event carries simulation time of emission. Speed-of-sound delay and ordering use it.
2. **Coalescing happens once.** The emitter side coalesces bursts, footstep cadence and continuous sources; AI never re-coalesces.
3. **Lock-free delivery.** Events are written to per-thread buffers, merged and published to the AI thread via a double buffer (same pattern as the snapshot).
4. **Deterministic order.** The published batch is sorted by `(SimTime, SourceEntity, Category, Sequence)`.
5. **Truth fields only for perception.** `SourceEntity` and exact `Pos` are readable only by the perception module (module boundary). Brain code receives percepts.

## Data

```cpp
// Sketch — POD, no UObjects
enum class EStimulusKind : uint8 { Sound, Light, Smell, Damage, Special, Social };

struct FStimulusEvent {
    uint64    SimTimeUs;          // emission time (simulation clock)
    uint32    Sequence;           // per-emitter monotonically increasing
    FEntityHandle SourceEntity;   // TRUTH — perception-only access
    FVector3f Pos;                // TRUTH
    FVector3f Dir;                // trajectory for BulletCrack, facing for voice
    uint16    Category;           // cooked id from SoundStimulusDef / LightDef / SmellDef
    EStimulusKind Kind;
    uint8     Count;              // coalesced count (burst of 6 shots → 1 event, Count=6)
    uint8     Flags;              // Impulsive, Continuous, Moving, Indoor, Phantom(truth-only)
    float     Loudness1m;         // dB SPL at 1 m (sound) / intensity (light) / strength (smell)
    uint32    RoomId;             // 0 = outdoors
    uint32    PayloadOffset;      // optional content (callout type, command id, damage info)
};

struct FStimulusBatch {           // published once per sim frame
    TArray<FStimulusEvent> Events;    // sorted deterministically
    TArray<uint8>          Payload;
    uint64 FrameSimTimeUs;
};
```

### Continuous sources

Ongoing sounds or lights (generator, campfire, music, distant battle) are **ambient sources**, not per-frame events. They are registered with start/stop events and raise noise floors or light levels in their area.

```cpp
// Sketch
struct FAmbientSource { FEntityHandle Owner; FVector3f Pos; uint16 Category; float Loudness1m; float Radius; uint32 RoomId; };
```

## Runtime

### Coalescing rules (emitter side)

| Rule | Window | Notes |
|---|---|---|
| Same source + same category | 150–250 ms (per category) | Burst = 1 event with `Count` |
| Footsteps | per step (anim foot plant) | Quiet steps below threshold skipped or merged every 0.5 s |
| Continuous | start/stop only | Becomes ambient source |
| Bullet crack | per bullet near listeners only | Emitted along trajectory segment near any listener cell |

### Delivery

```
Flecs worker threads ──► per-thread append buffers (no locks)
                          │ end of Flecs frame
                          ▼
                    merge + sort (deterministic) + coalesce check
                          │ publish (atomic pointer swap, double buffer)
                          ▼
                    AI thread: intake at start of AI tick
```

The AI thread reads the latest published batch; missed batches are not possible because batches are queued (ring of N batches) if the AI tick runs late.

## Interfaces

- **Producers:** event system API `EmitStimulus(const FStimulusEvent&)`, `RegisterAmbient`, `UnregisterAmbient`.
- **Consumer:** `IStimulusSource::AcquireBatches(span<FStimulusBatch*>)` on the AI thread.
- **Phantom stimuli** (psi creatures) use the same API with `Phantom` flag set in truth; see [special-senses.md](special-senses.md).

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| CoalesceWindowGunshot | ms | 200 | 100–300 |
| CoalesceWindowFootstep | ms | per step | — |
| MaxEventsPerTick (after coalescing) | events | 256 | 128–512 |
| BatchRingSize | batches | 4 | 2–8 |

## Budgets

Intake ≤ 0.1 ms avg / 0.3 ms peak on the AI thread. Emission + merge on Flecs side counts toward the 0.8 ms "AI-related Flecs work" budget.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| More than `MaxEventsPerTick` | Lowest-loudness / lowest-category-priority events dropped, counted in telemetry |
| Ring full (AI thread stalled) | Oldest batch merged into next (coalesce again by category) — logged as anomaly |
| Unknown category id (mod mismatch) | Event dropped, cook validation should prevent |

## Debugging

Trace: per-tick event count, coalescing ratio, drops. Overlay: sound/light rings at emission positions with category labels.

## Tests & KPIs

- Property test: batches are sorted; replaying the same emission stream yields identical batches.
- Coalescing ratio target ~10× in firefights.
- No brain module links against `SourceEntity` accessors (static check).

## Modding

New categories via `SoundStimulusDef` / `LightDef` / `SmellDef` assets. Mods cannot emit raw events from scripts except via declared ability effects.

## Open questions

- Whether radio messages travel as stimuli or as direct squad channel messages (current: direct with latency, plus local talk sound).

## See also

[hearing-propagation.md](hearing-propagation.md) · [smell-and-wind.md](smell-and-wind.md) · [other-stimuli.md](other-stimuli.md) · [../01-core-runtime/determinism-and-rng.md](../01-core-runtime/determinism-and-rng.md)
