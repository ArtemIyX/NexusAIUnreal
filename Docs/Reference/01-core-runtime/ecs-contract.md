---
title: AI–ECS contract (Flecs)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [snapshot-and-commands.md, threading-and-frame-timeline.md, determinism-and-rng.md]
related-adrs: [adr-0009-brain-body-split-with-ecs]
---

# AI–ECS contract

## Purpose

Our game uses a custom ECS on Flecs for the body (transform, movement, weapons, inventory, animation inputs). The AI brain is a separate module. This document is the binding contract between them — decided with the engine team and authoritative for both sides.

## Decisions (authoritative)

| # | Topic | Contract |
|---|---|---|
| 1 | Ownership | **Body in Flecs components; brain in AI-owned SoA pools**, keyed by generation-safe entity handle. |
| 2 | Snapshot | Built **per LOD tier** (near every frame, far at tier rate, very far none). Double/triple buffered, atomic publish. |
| 3 | Commands | AI per-worker command buffers → **one command queue** → drained by a Flecs system at a fixed pipeline point (before locomotion and weapons). |
| 4 | Threading | Flecs pipeline on its own threads; AI on its own thread. Sync points: snapshot publish, command drain, ticket completions, stimulus buffer publish. |
| 5 | Handles | **Generation-safe IDs.** Stale handle ⇒ track loses body binding, never crash. |
| 6 | LOD tiers | Tier change = **add/remove components**, batched in deferred mode and spread over frames (max one squad per frame on min spec). |
| 7 | Spatial index | **AI-owned rich index** on the AI thread (factions, listeners, tracks, cover). **Flecs keeps a separate movement-only grid** (positions + radii) for avoidance, swarms, contact damage. |
| 8 | Stimuli | Emitted by a **separate event system**; contract in section "Stimulus event contract". |
| 9 | Determinism | Snapshot rows sorted by entity ID; command merge sorted by (agent, seq); ticket completions processed sorted by ticket ID. |
| 10 | Networking | Custom replication; AI pools are never replicated; clients see body components only; AI runs only on the server/host. |

## Responsibilities / Non-goals

**AI side**: brain pools, snapshot consumption, command production, spatial index, perception, all decisions.
**ECS side**: body components, snapshot build system, command drain system, movement-only grid, event emission, replication.
**Non-goals**: Flecs internals, archetype storage strategy, system scheduling inside Flecs.

## Concepts

### Components the AI relies on (body)

| Component | Contents | Written by |
|---|---|---|
| `CTransform`, `CVelocity` | Pose, velocity | Locomotion |
| `CLocomotionIntent` | Current move intent + intent ID | CommandDrain |
| `CLookAim` | Look/aim/lean intents | CommandDrain |
| `CStance` | Stance, transition progress | Locomotion/anim |
| `CHands`, `CWeapon`, `CInventory` | Hands state, weapon state, items | Weapons/inventory |
| `CHealth`, `CWounds`, `CStamina`, `CSuppression` | Body condition | Damage systems |
| `CPosePoints` | 8 body points + eye/head/muzzle | Animation |
| `CFaction`, `CArchetype` | Identity data | Spawn |
| `CNavBinding` | Nav poly, room ID | Locomotion |
| Tier tags `AINear`, `AIFar` | LOD membership | LOD manager via commands |
| `AIStatusFlags` | Arrived, PathBlocked, WeaponReady, CanFire, InTraversal, Controlled, ScriptedOverride ... | Body systems |

### Brain pools (AI side, never in Flecs)

Tracks, particles, VisPairs, HFSM agent state + verb memory, utility state, aim state, perception inbox, attention, morale/psyche short-term state, squad blackboards, job boards. Keyed by `FEntityHandle`; pools are per tier (near pool, far pool).

```cpp
// Sketch
struct FEntityHandle { uint32 Index; uint32 Generation; };

class FBrainRegistry
{
    TMap<uint32 /*Index*/, FBrainSlot> Slots;    // Slot → near/far pool indices
public:
    FBrainSlot* Resolve(FEntityHandle H)          // nullptr if generation mismatch
    {
        FBrainSlot* S = Slots.Find(H.Index);
        return (S && S->Generation == H.Generation) ? S : nullptr;
    }
};
```

## Runtime

### Tier change sequence

```
LOD manager (AI) decides: squad S near → far
  1. Brain: compress near pools → far pools (particles → Gaussian, drop VisPairs, map HFSM state → intent)
  2. Command: SetTier(S members, Far)
Flecs CommandDrain (deferred mode, batched):
  3. Remove AINear + near-only components (pose points, IK inputs), add AIFar
  4. Snapshot build places rows in the Far section from next frame
AI next tick:
  5. Validate rows exist in Far section; far HFSM program enters state mapped from intent
```

Promotion (far → near, very far → near) is the reverse plus materialization (see [tier transitions](../09-alife-lod/tier-transitions.md)). Very-far agents have **no entity**; promotion creates one (spawn command) with concrete inventory from the record.

### Spatial structures

| Structure | Owner | Contents | Users |
|---|---|---|---|
| AI spatial index | AI thread | Agent rows + faction, tier, listener flags, cover points, hazard instances | Perception candidates, hearing listeners, TQS generators, squad sensors |
| Movement grid | Flecs | Positions + radii only | ORCA avoidance, swarm boids, swarm contact damage |

Some duplication, zero cross-thread coupling.

### Stimulus event contract

The event system (not the AI) collects stimuli emitted by ECS systems (weapons, movement footsteps, doors, explosions, voice/barks, hazards). It must:
1. Stamp every event with **simulation time** and source ID.
2. **Coalesce exactly once** before the AI sees events (bursts per source/category window, one footstep per step, continuous sources as ambient).
3. Publish a **double-buffered, sorted** (time, source ID) buffer each frame.
4. Include truth fields (source entity), readable only by perception code.

See [stimulus bus](../02-perception/stimulus-bus.md).

### Replication

- Replicated: body components only.
- Never replicated: brain pools, tracks, job boards, trace.
- Clients in co-op do not run AI. Swarm members: server replicates swarm centroid/density/target; clients simulate members locally (seeded).

## Interfaces

| AI reads from ECS | AI writes to ECS |
|---|---|
| Snapshot (body components), stimulus buffer, ticket results | Command queue (intents, tier changes, spawns for promotion) |

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| `ECS.TierChangesPerFrame` | agents | 8 (one squad) | 1–32 |
| `ECS.MovementGridCell` | m | 4 | 2–8 |
| `ECS.DeferredBatchMax` | ops | 256 | 64–1024 |

## Budgets

Flecs-side AI-related work (snapshot build, command drain, event publish): ≤ 0.8 ms avg / 1.2 ms peak. Archetype moves for tier changes: ≤ 0.2 ms per frame on min spec.

## Failure modes & fallbacks

| Failure | Behavior |
|---|---|
| Stale handle in track/reservation | Resolve returns null → binding cleared, reservation released |
| Tier change command dropped | LOD manager re-issues after timeout; brain pools kept consistent with snapshot section |
| Spawn for promotion fails (placement invalid) | Promotion deferred; record stays very far |
| Event buffer late | Perception uses previous buffer; events never duplicated (sequence numbers) |

## Debugging

- ECS inspector link from AI inspector (entity handle → components).
- Tier change log with reasons and frame numbers.
- Determinism hash includes snapshot row order and command order.

## Tests & KPIs

- Contract tests: promote/demote 1000 times randomly ⇒ no orphan brain slots, no orphan entities.
- Worker-count independence of command order.
- KPI: tier changes per frame p99 ≤ cap; archetype move cost.

## Modding

Mods can't add components to the contract. Mod-defined creatures/companions use existing body components and data assets.

## Open questions

- Pool compaction strategy for near pool after mass demotion (defrag every N seconds vs free list)?

## See also

[Snapshot and commands](snapshot-and-commands.md) · [Threading](threading-and-frame-timeline.md) · [LOD tiers](../09-alife-lod/lod-tiers-and-relevance.md) · [Records and persistence](../09-alife-lod/records-and-persistence.md)
