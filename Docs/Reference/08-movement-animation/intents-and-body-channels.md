---
title: Movement intents and body channels
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../01-core-runtime/snapshot-and-commands.md]
related-adrs: [adr-0001-ports-and-async-tickets]
---

# Movement intents and body channels

## Purpose

Defines **how the AI asks the body to move, look and aim**, and how the body reports back. AI decides, ECS (Flecs) moves, animation presents. The AI never sets positions or plays animations directly.

## Principles

1. Intents, not motions: the AI sends `SetMoveIntent`, `SetAimIntent`, `SetLookIntent`, `SetLean`, `SetStance`, `Traverse`, `Gesture`, `Interact`.
2. Same character movement as the player (capsule, speeds, stamina, stances, lean, traversal).
3. **Animation is the truth for senses:** eye position, head direction and muzzle position in the snapshot come from the animated pose. Perception and ballistics use them.
4. Locomotion capsule-driven; discrete actions root-motion with warping.
5. Every action reports completion via snapshot flags (echoing `IntentId`).

## Data

Sketch:

```cpp
enum class EGait   : uint8 { Sneak, Walk, Jog, Run, Sprint };
enum class EStance : uint8 { Stand, Crouch, Prone };
enum class EFacing : uint8 { MoveDir, FaceTarget, FaceDir, ScanSector, KeepCurrent };

struct FMoveIntent {
    uint32 IntentId; FPathHandle Path; EGait Gait; EStance Stance;
    EFacing Facing; FTargetRef FacingTarget;
    float ArriveRadius; EArrivePose ArrivePose; FVector3f ArriveFacing;
    uint8 Urgency; uint8 FormationSlot;
};
struct FAimIntent  { uint32 IntentId; FTargetRef Target; EAimMode Mode; /* LowReady, HighReady, ADS, Hip */ };
struct FLookIntent { uint32 IntentId; FTargetRef Target; ELookMode Mode; /* Fixed, Scan, Reflex */ FScanSpec Scan; };
struct FLeanIntent { int8 Side; float Amount; };

// Snapshot (body → AI), per near agent
struct FBodySnapshot {
    FVector3f Pos, Vel; EStance Stance; float StanceTransition01;
    FVector3f EyePos, HeadDir, MuzzlePos, AimDir; float Lean;
    EHandsState Hands; uint16 Flags; // Arrived, PathBlocked, InTraversal, WeaponReady, CanFire, Stumbling, Grabbed...
    uint32 LastMoveIntentId, LastAimIntentId, LastActionIntentId;
};
```

## Body channels

```
             ┌── Move direction (path)                     ← move intent
Body ────────┼── Pelvis / torso facing (facing policy)     ← move intent facing
             ├── Weapon aim (aim offset ±90° from pelvis)  ← aim controller
             └── Head look (±70° from torso, fastest)      ← attention / scan / reflex
```

- Aim target outside aim-offset range → pelvis turns (strafe) or turn-in-place (costs time → acquisition delay in aim model).
- Head target outside head range → torso follows.
- Perception reads `HeadDir` from snapshot: the AI sees only where its head points.

### Facing policies

| Policy | Use | Weapon |
|---|---|---|
| MoveDir | Travel, patrol | Low ready / slung |
| ScanSector | Tactical movement, overwatch | Low/high ready along scan points |
| FaceTarget (strafe) | Moving while engaging | ADS/hip; backpedal/strafe penalties |
| FaceDir | Holding angle | High ready / ADS on expected reappearance point |
| Sprint | Rush | Weapon down, `CanFire=false`, sprint-to-ready delay |

### Scanning

Scan points = assigned sector + points of interest (doorways, windows, corners, bush edges, expected reappearance points). Head leads, weapon follows, dwell time per point by skill and arousal. Corners checked sequentially, not swept.

## Weapon readiness

```
Slung → Lowered → LowReady → HighReady → ADS   (transitions = anim events; weight/ergonomics)
```
Aim controller cannot converge until `WeaponReady` for the requested mode. `CanFire=false` during reload, traversal, interaction, sprint, stumble, some stance transitions.

## Runtime flow

1. Verb pushes intents into the per-worker command buffer (with IntentId).
2. Commands merged (sorted by agent id) and drained by a Flecs system before movement/weapons.
3. ECS executes; animation updates pose; snapshot published with flags and echoed IntentIds.
4. Verb waits on flags matching its IntentId (never on timers).

## Interfaces

| Direction | Content |
|---|---|
| AI → ECS | Command queue (intents) |
| ECS → AI | Body snapshot (per tier), flags |
| Animation | Reads movement state; writes pose-derived eye/head/muzzle |

## Parameters

| Parameter | Default |
|---|---|
| Aim offset yaw range | ±90° |
| Head yaw range | ±70° |
| Scan dwell | 0.4–1.2 s by skill/arousal |
| Sprint-to-ready | 0.3–0.6 s by weapon |

## Budgets

Intent emission ≤ 0.1 ms/tick total; snapshot body fields per near agent ~96 B.

## Failure modes

| Failure | Fallback |
|---|---|
| Intent superseded before completion | New IntentId; verb sees mismatch → treats as interrupted |
| Pose data missing (far tier) | Eye = capsule top estimate; no head channel |

## Debugging

Arrows for move dir, pelvis, aim, head with limit cones; IntentId matching panel (issued vs echoed).

## Tests & KPIs

- Perception never uses directions outside head FOV (property).
- Verb completion only on echoed IntentId (unit tests with mock snapshots).

## See also

[locomotion-and-avoidance.md](locomotion-and-avoidance.md), [stances-cover-peek.md](stances-cover-peek.md), [traversal-and-doors.md](traversal-and-doors.md)
