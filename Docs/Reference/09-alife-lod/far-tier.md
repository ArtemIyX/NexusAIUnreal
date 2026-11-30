---
title: Far tier
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [lod-tiers-and-relevance.md, ../04-decision/hfsm/hfsm-runtime.md, ../07-combat/aim-model.md]
related-adrs: [adr-0008-discrete-event-alife]
---

# Far tier

## Purpose

The far tier keeps agents **alive in the loaded world** cheaply: they move, fight, emit sounds and tracers the
player can hear and see from afar, but without animation, full perception or aim controllers.

## Responsibilities / Non-goals

**Responsibilities**
- Light ECS entities (position, velocity, health, inventory ref, squad).
- Reduced brain: squad HTN ~0.5–1 Hz, utility 1–5 Hz, far HFSM program with coarse verbs.
- Squad-level perception; sampled combat; stimulus emission when within player senses.

**Non-goals**
- Animation (presentation LOD may still render far agents seen through optics).

## Concepts

| System | Far behaviour |
|---|---|
| Brain | Far HFSM program verbs: `TravelCorridor`, `OccupySlot`, `HoldPosition`, `EngageFar`, `LootFar`, `Flee` |
| Navigation | Path corridors on fine navmesh where loaded, coarse nav elsewhere; simple separation |
| Perception | Squad centroid visibility (1–3 rays + foliage at 1–2 Hz) + hearing (distance + horizon) + region events |
| Memory | Gaussian tracks (no particles), summaries |
| Combat | Each shot samples a miss vector from the **same error distribution** as near aim; simplified ballistic ray through Box3D at low rate; real damage |
| Daily life | Occupies slots without animation; signatures still emitted (campfire light, music) |
| Traversal | Time cost only |

## Data

```cpp
// Sketch
struct FFarAgent {
    FEntityHandle Body;
    uint16 ProgramState;           // far HFSM
    FGaussTrack Tracks[4];
    float NextThinkTime;           // staggered 1–5 Hz
    uint16 SlotId;                 // daily life slot or 0
};
```

## Runtime

- Staggered round-robin over squads; far HFSM verbs mostly wait on movement arrival or timers.
- Engaged far squads create **reduced VisPairs** (centroid-level) and per-agent sampled shots at ~2–5 shots/s cap.
- Tracers and gunshot events are emitted normally → player hears a firefight 600 m away.
- Mid-fight promotion continues seamlessly (state is the same: positions, tracks, ammo, health).

### Far HFSM program (example)

```
FarRoot
├─ Combat        (event: EngagedFar)       → EngageFar (sampled shots), HoldPosition / Flee by squad HTN
├─ Travel        (intent: Travel)          → TravelCorridor(edge corridor, gait)
├─ Activity      (intent: AtSlot)          → OccupySlot(slot) — no animation, timer = activity duration
├─ Loot          (intent: LootSite)        → LootFar (timer + abstract→concrete inventory transfer)
└─ Idle                                     → HoldPosition
```

### Sampled shot (Sketch)

```cpp
// Sketch — same error distribution as the near aim model, sampled per shot
FVector3f SampleShotDir(const FAimSkill& K, const FFarShotCtx& C, FRng& Rng)
{
    const float Floor = K.ErrorFloorDeg * C.StanceMul * C.WeaponMul * C.StressMul;
    const float Track = K.TrackingPenalty * C.TargetAngularSpeed;
    const float Conv  = C.AcquireError0 * FMath::Exp(-C.TimeOnTarget / K.AcquireTau);
    const float SigmaRad = FMath::DegreesToRadians(Floor + Track) + Conv;
    const FVector2f Err = Rng.Gauss2() * SigmaRad;
    return RotateByYawPitch(C.DirToBeliefTarget, Err) + C.HoldoverError;   // ray cast via physics port
}
```

### Squad-level perception

| Check | Method | Rate |
|---|---|---|
| Visibility squad↔squad | Centroid→centroid rays (1–3) + foliage march + horizon test | 1–2 Hz |
| Hearing | Distance + horizon, no portals | Event-driven |
| Region events | "Battle heard in region X" | Event-driven |

When squads become engaged, reduced per-agent VisPairs are created and **seed** full VisPairs on promotion.

## Interfaces

| Direction | Interface |
|---|---|
| In | Snapshot (reduced fields), squad intents, world graph (coarse nav) |
| Out | Move commands (corridor), fire commands (sampled), stimulus events |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `FarThinkRate` | 2 | 0.5–5 | Hz |
| `FarSquadVisRays` | 3 | 1–6 | rays per pair |
| `FarShotRateCap` | 3 | 1–6 | shots/s per agent |

## Budgets

- ≤ 2 µs per far agent per tick average; ~500 agents → ~1 ms AI thread.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Coarse nav dead end | Re-route via world graph edge; else hold |
| Calibration drift vs near combat | CI arena gate |

## Debugging

- Overlay: far agents as icons with program state, squad vis lines, sampled shot rays.

## Tests & KPIs

- Calibration: far vs near hit rates within ±5% for reference archetypes.
- Promotion continuity: no position jumps > 1 m; same ammo/health.
- KPI: far tier cost per agent, emitted events per second.

## Modding

Far programs are cooked HFSM assets like near ones; mods may author far variants for new archetypes.

## Open questions

- Should creatures in far tier use pack-level single brains to save cost further?

## See also

- `tier-transitions.md`, `encounters-and-statistical-combat.md`, `16-performance/budgets.md`
