---
title: Snapshot and commands
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [ports-and-contracts.md, ecs-contract.md, threading-and-frame-timeline.md, determinism-and-rng.md]
related-adrs: [adr-0009-brain-body-split-with-ecs, adr-0001-ports-and-async-tickets]
---

# Snapshot and commands

## Purpose

The brain (AI thread) and the body (Flecs ECS) exchange data through exactly two channels:

1. **Snapshot** — an immutable, double-buffered, SoA copy of the body state the AI needs, published at the end of every Flecs frame.
2. **Commands** — intents written by the AI into per-worker buffers, merged into one command queue, drained by a Flecs system at a fixed pipeline point.

This makes the AI thread lock-free with respect to the ECS, deterministic, and replayable (record snapshots + ticket results ⇒ replay).

## Responsibilities / Non-goals

**Responsibilities**
- Define the snapshot schema per LOD tier and who builds it.
- Define the command schema, intent IDs, merge order and drain point.
- Report command outcomes back via snapshot flags.

**Non-goals**
- Brain state never goes into the snapshot (brain is AI-owned SoA pools).
- No arbitrary component access from the AI; if a field is needed, it is added to the schema.

## Concepts

```
Flecs frame N:   systems … → [SnapshotBuild system] → publish buffer B (atomic swap)
AI tick k:       acquire latest published buffer → read only → emit commands
Flecs frame N+1: [CommandDrain system] (start of pipeline) → apply intents → movement/weapons/...
```

- **Row** — one agent's data in the snapshot. Rows are sorted by entity ID (determinism).
- **Tier sections** — near, far rows have different field sets; very-far agents have no rows (records only).
- **Intent ID** — monotonically increasing per agent; echoed back in the snapshot so verbs know which intent the body is executing.
- **Completion flags** — `Arrived`, `PathBlocked`, `StanceReached`, `WeaponReady`, `CanFire`, `InTraversal`, `InteractionDone`, etc.

## Data

### Snapshot layout

```cpp
// Sketch — SoA, allocated from a per-buffer linear arena, read-only for the AI.
struct FAISnapshotNear
{
    uint32      Count;
    FEntityHandle* Handle;          // generation-safe
    FVector3f*  Pos;   FVector3f* Vel;   FQuat4f* Rot;
    FVector3f*  EyePos; FVector3f* HeadDir; FVector3f* MuzzlePos; FVector3f* AimDir;
    uint8*      Stance;  float* StanceProgress; int8* LeanSide; float* LeanAmount;
    uint8*      HandsState;                  // PrimaryReady, Swapping, GrenadeArmed, Medical...
    uint16*     WeaponId; uint16* MagRounds; uint8* WeaponFlags;   // Jammed, Reloading
    FVector2f*  RecoilOffset;
    float*      Health; uint16* WoundFlags; float* Stamina; float* Suppression;
    uint32*     LastIntentId;  uint32* StatusFlags;                // completion flags
    uint16*     Faction; uint16* Archetype;
    FBodyPose*  Pose;                        // body points for VisPairs (8 points, compressed)
    uint32*     GroundMaterial; uint32* RoomId; uint32* NavPoly;
};

struct FAISnapshotFar
{
    uint32 Count;
    FEntityHandle* Handle;
    FVector3f* Pos; FVector3f* Vel;
    uint8* Stance; float* Health; uint32* StatusFlags; uint32* LastIntentId;
    uint16* Faction; uint32* NavPoly;
};

struct FAISnapshot
{
    uint64 FrameIndex;  double SimTime;
    FAISnapshotNear Near;
    FAISnapshotFar  Far;
    FPlayerRows     Players;            // same fields as near + input-derived flags
    FEnvironmentRow Env;                // time of day, wind, fog, rain, light probe handle, emission state
    FHazardRows     Hazards;            // active hazard instances visible to perception
    FDoorRows       Doors;              // door state for portal tables
};
```

### Per-tier rules (from the AI–ECS contract)

| Tier | Built when | Fields |
|---|---|---|
| Near | Every Flecs frame | Full (`FAISnapshotNear`) |
| Far | At the far tier rate (1–5 Hz staggered); unchanged rows copied forward | Reduced (`FAISnapshotFar`) |
| Very far | Never | None (records in A-Life) |

### Commands

```cpp
// Sketch
enum class EAICmd : uint8 { MoveIntent, StopMove, LookIntent, AimIntent, Stance, Lean,
                            TriggerPress, TriggerRelease, Reload, SwitchWeapon, UseItem,
                            Interact, DropItem, Gesture, Bark, Traverse };

struct FAICommand
{
    uint32        AgentSortKey;   // entity ID (merge order)
    uint16        Seq;            // per-agent order within a tick
    EAICmd        Type;
    FEntityHandle Agent;
    uint32        IntentId;
    TAlignedBytes<48> Payload;    // POD payload per type (FMoveIntent, FAimIntent, ...)
};

struct FCommandBuffer            // one per AI worker, reset each tick
{
    TArray<FAICommand> Items;
    void Push(const FAICommand& C) { Items.Add(C); }
};
```

## Runtime

### Snapshot build (Flecs side)

1. `SnapshotBuild` system runs last in the Flecs pipeline.
2. Queries near-tier entities (tag `AINear`) and far-tier entities (tag `AIFar`, at tier rate).
3. Copies fields into the write buffer; **sorts rows by entity ID** (cheap insurance for determinism).
4. Publishes by atomic pointer swap; the previous buffer becomes the next write buffer once the AI releases it (triple buffering if the AI is mid-read: `Write`, `Published`, `InUseByAI`).

### AI read

```cpp
// Sketch — AI thread, start of tick
const FAISnapshot* Snap = SnapshotService.AcquireLatest();   // never blocks
Validate(Snap);         // generation check of handles bound to brain records
BuildSpatialIndex(Snap);
// ... all systems read Snap only ...
SnapshotService.Release(Snap);
```

If no new snapshot arrived since the previous tick (Flecs frame long), the AI reuses the last one and marks `SnapshotStale=true` so time-based systems use `SimTime` from the snapshot, not wall time.

### Command drain (Flecs side)

1. AI publishes its per-worker buffers at the end of its tick.
2. `CommandDrain` system (start of the Flecs pipeline, before locomotion and weapons) merges buffers **sorted by (AgentSortKey, Seq)**.
3. Each command is applied to components: e.g. `MoveIntent` writes `CLocomotionIntent`, `TriggerPress` sets `CWeaponTrigger`.
4. Invalid commands (stale handle, agent changed tier, forbidden by possession) are dropped and counted.

### Conflict rules

| Conflict | Winner |
|---|---|
| Two commands of the same type for one agent in one tick | Last by `Seq` |
| AI vs scripted sequence | Scripted sequence (agent gets `ScriptedOverride` status flag) |
| AI vs player possession / psi control on an NPC | Control system (AI receives `Controlled` flag) |
| Command for an agent that switched tier | Dropped; brain re-issues after tier change |

### Completion reporting

The body echoes the intent ID it is executing (`LastIntentId`) and sets status flags. Verbs compare their own intent ID with `LastIntentId` before trusting flags like `Arrived` (prevents reading the completion of an older intent).

## Interfaces

| Reads (Flecs → AI) | Writes (AI → Flecs) |
|---|---|
| Body components, pose points, weapon/hands state, environment, doors, hazards | Locomotion, look, aim, stance, lean, weapon, interaction, inventory commands, barks |

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| `Snapshot.Buffers` | count | 3 | 2–4 |
| `Snapshot.FarRefreshHz` | Hz | 5 | 1–10 |
| `Snapshot.PosePoints` | points | 8 | 4–12 |
| `Commands.MaxPerAgentPerTick` | commands | 16 | 8–32 |
| `Commands.MaxPerTick` | commands | 4096 | 1024–16384 |

## Budgets

| Work | Thread | Budget (avg / peak) |
|---|---|---|
| Snapshot build | Flecs | 0.4 / 0.6 ms |
| Snapshot ingest + validation | AI | 0.3 / 0.4 ms |
| Command drain | Flecs | 0.2 / 0.3 ms |

Memory: ~120 B per near row + ~200 B pose; 100 near + 500 far rows ⇒ well under 0.5 MB per buffer.

## Failure modes & fallbacks

| Failure | Behavior |
|---|---|
| Flecs frame late | AI reuses last snapshot (`SnapshotStale`), keeps ticking; no commands lost |
| AI tick late | Flecs drains whatever was published; locomotion keeps executing current intents |
| Command buffer overflow | Lowest-priority commands (gestures, barks) dropped first; counter |
| Stale handle | Command dropped; track loses body binding |

## Debugging

- Snapshot inspector: per-agent row values, flags, intent IDs.
- Command log in trace: `CommandEmitted` records with intent ID; mismatch detector warns if a verb waits on an intent never acknowledged within N ticks.
- Recorder stores snapshots (compressed deltas) for [deterministic replay](../14-tools/debugging/deterministic-replay.md).

## Tests & KPIs

- Property: merged command order is identical regardless of worker count.
- Property: a verb never reads completion flags of an older intent ID.
- Perf gates on build/ingest/drain times at 100 near + 500 far.
- KPI: dropped commands per minute (target 0 outside tier transitions).

## Modding

Mods cannot extend the snapshot schema. New data needs a game update (schema hash change, see [cooker](../14-tools/cooker-and-binary-formats.md)).

## Open questions

- Compress pose points to 16-bit relative offsets to halve snapshot size?
- Should far rows be delta-encoded to reduce copy costs at 500+ far agents?

## See also

[ECS contract](ecs-contract.md) · [Threading](threading-and-frame-timeline.md) · [Determinism](determinism-and-rng.md) · [Intents and body channels](../08-movement-animation/intents-and-body-channels.md)
