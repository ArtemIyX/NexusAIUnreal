---
title: Ports and contracts
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../00-overview/architecture-overview.md, tickets.md, snapshot-and-commands.md, ecs-contract.md]
related-adrs: [adr-0001-ports-and-async-tickets, adr-0009-brain-body-split-with-ecs, adr-0012-recast-as-path-provider]
---

# Ports and contracts

## Purpose

The AI core ("the brain") never touches Unreal, Box3D, Recast or Flecs directly. Every interaction with the world goes through a **port**: a narrow C++ interface with an explicit contract. Ports give us:

- **Swappable implementations** — a default implementation on stock Unreal (world line traces, UE NavMesh, actors, `AIMoveTo`) and the game implementation (Box3D, Recast-as-path-provider, Flecs ECS systems).
- **Headless testing** — mock ports drive the AI in plain C++ tests without a world (see [headless sim](../15-testing-quality/headless-sim-and-mock-ports.md)).
- **Threading safety** — the AI thread never calls into systems that are not thread-safe; it submits requests and receives results through [tickets](tickets.md).
- **Truth isolation** — ports are the only path to ground truth, and only perception and specific services may use the truth-bearing ones ([truth-leak guards](../03-memory-beliefs/truth-leak-guards.md)).

## Responsibilities / Non-goals

**Responsibilities**
- Define every world capability the AI needs as an interface with documented threading, latency and failure semantics.
- Keep requests asynchronous and batchable.
- Provide default (UE) and game (Box3D/Recast/Flecs) implementations with identical semantics.

**Non-goals**
- Ports do not contain AI logic. They don't decide, score or remember.
- Ports don't own world data; they read the world and the published snapshot.
- Navigation algorithms are not ours: Recast is used as a **path provider** only (ADR-0012). The port asks for paths/corridors/raycasts; how Recast computes them is out of scope.

## Concepts

| Term | Meaning |
|---|---|
| **Port** | Interface the brain uses to reach the world. |
| **Implementation** | Concrete binding (UE default, game, mock). Chosen at startup per world. |
| **Query port** | Read-only, asynchronous, returns a [ticket](tickets.md). Physics, nav, TQS. |
| **Sink port** | Write-only, fire-and-forget into a [command buffer](snapshot-and-commands.md). Movement, weapons, inventory. |
| **Snapshot port** | Synchronous read of the published, immutable [snapshot](snapshot-and-commands.md). World positions, states. |
| **Event source** | Stream of stimuli/events consumed by perception (from the separate event system, see [stimulus bus](../02-perception/stimulus-bus.md)). |

### The three interaction shapes

```
Query:    brain ──Submit(req)──► port ──► ticket ──(1–3 frames)──► result read on later tick
Sink:     brain ──Push(cmd)───► per-worker command buffer ──► merged queue ──► Flecs system
Snapshot: brain ──Read()──────► immutable SoA snapshot (published end of Flecs frame)
```

No port offers a synchronous "do it now and return" call into the physics or ECS world. That is the core rule of ADR-0001.

## Data

### Port set

```cpp
// Sketch — no UObjects, plain C++ interfaces owned by the AI module.
struct FAIPorts
{
    IPhysicsQueryPort*   Physics   = nullptr; // rays, sweeps, overlaps, material stacks (Box3D)
    INavQueryPort*       Nav       = nullptr; // paths, corridors, nav raycasts, bounded Dijkstra (Recast)
    IWorldQueryPort*     World     = nullptr; // snapshot access + light probe / weather / time of day
    ITacticalQueryPort*  Tactical  = nullptr; // TQS service entry point
    IMovementSink*       Movement  = nullptr; // move/look/aim/lean/stance intents
    IWeaponSink*         Weapon    = nullptr; // trigger, reload, mode, malfunction clear
    IInventoryPort*      Inventory = nullptr; // read via snapshot, commands via sink
    IInteractionSink*    Interact  = nullptr; // doors, smart objects, pickups
    ISoundEventSink*     Sounds    = nullptr; // AI-produced sounds: callouts, barks
    IHazardQueryPort*    Hazards   = nullptr; // hazard field sampling + forecast
};
```

### Example: physics query port

```cpp
// Sketch
struct FRayReq   { FVector3f From, To; uint16 Channel; uint8 Flags; /* WantMaterial, WantFoliage */ };
struct FRayHit   { bool bHit; float Fraction; FVector3f Point, Normal; uint16 Material; float FoliageOpticalDepth; };

class IPhysicsQueryPort
{
public:
    virtual ~IPhysicsQueryPort() = default;
    // Thread: AI thread or AI job workers. Never blocks.
    // Latency: results available after the next query phase (typically 1 frame).
    virtual FTicket SubmitRays(uint32 Requester, TConstArrayView<FRayReq> Rays, EQueryPriority Prio) = 0;
    virtual FTicket SubmitSweeps(uint32 Requester, TConstArrayView<FSweepReq> Sweeps, EQueryPriority Prio) = 0;
    virtual FTicket SubmitMaterialStack(uint32 Requester, const FRayReq& Line) = 0; // penetration
};
```

### Example: nav query port (Recast as path provider)

```cpp
// Sketch
struct FPathReq { FVector3f From, To; uint8 AgentSize; uint8 CostProfile; uint32 LinkMask; };
struct FPathResult { bool bFound; FPathHandle Corridor; float Cost; uint16 NumLinks; };

class INavQueryPort
{
public:
    virtual FTicket FindPath(uint32 Requester, const FPathReq& Req, EQueryPriority Prio) = 0;
    virtual FTicket BoundedDijkstra(uint32 Requester, FVector3f From, float MaxCost,
                                    uint8 AgentSize, uint8 CostProfile) = 0; // used by TQS NavDistance
    virtual FTicket NavRaycast(uint32 Requester, FVector3f From, FVector3f To, uint8 AgentSize) = 0;
    virtual bool    NearestPolySync(FVector3f P, uint8 AgentSize, uint32& OutPoly) const = 0; // read-only, cached tiles
};
```

`NearestPolySync` is the single synchronous nav call allowed: it reads immutable tile data and is lock-free.

### Example: movement sink

```cpp
// Sketch
class IMovementSink
{
public:
    virtual void SetMoveIntent(uint32 Agent, const FMoveIntent& I) = 0;
    virtual void StopMove(uint32 Agent, uint32 IntentId) = 0;
    virtual void SetLookIntent(uint32 Agent, const FLookIntent& I) = 0;
    virtual void SetAimIntent(uint32 Agent, const FAimIntent& I) = 0;
    virtual void SetStance(uint32 Agent, EStance S, uint32 IntentId) = 0;
    virtual void SetLean(uint32 Agent, int8 Side, float Amount) = 0;
};
```

Sinks only append to the calling worker's command buffer; see [snapshot-and-commands](snapshot-and-commands.md).

## Runtime

### Implementation matrix

| Port | UE default implementation | Game implementation | Mock (tests) |
|---|---|---|---|
| Physics | `UWorld::LineTraceMulti*` executed on the game thread in a batch | Box3D batched queries in the post-step query phase | Scripted hits / analytic primitives |
| Nav | UE NavMesh `FindPathSync` on a worker | Custom Recast tiles: `dtNavMeshQuery`-style path + corridor | Grid graph |
| World | Actor iteration → snapshot | Flecs snapshot build system | Hand-built snapshot |
| Movement | `AAIController::MoveTo`, `SetFocus` | Flecs locomotion component writes | Recorded command list |
| Weapon | Actor weapon component calls | Flecs weapon system | Recorded |
| Tactical (TQS) | Same TQS service on top of UE physics/nav ports | Same TQS service on game ports | Same service on mock ports |
| Hazards | Simple volume overlap | Hazard registry field sampling | Scripted fields |

The default implementation exists so the AI can be developed and tested in a stock UE map before Box3D/Recast/Flecs integration is complete, and so the editor previews (TQS preview, camp simulator) work in editor worlds.

### Binding

```cpp
// Sketch — chosen once per AI world at startup, never swapped mid-simulation.
FAIPorts MakeGamePorts(FGameWorld& W)
{
    FAIPorts P;
    P.Physics  = &W.Box3DQueryService;   // implements IPhysicsQueryPort
    P.Nav      = &W.RecastPathService;   // implements INavQueryPort
    P.World    = &W.SnapshotService;
    P.Movement = &W.AICommandRouter;     // routes to per-worker buffers
    // ...
    return P;
}
```

### Contract rules (apply to every port)

1. **Threading is documented per method**: "AI thread", "AI job workers", or "any". Implementations must be safe for the documented callers.
2. **Never block.** Query methods return a ticket immediately; if the request queue is full, they return an invalid ticket and increment an overload counter (caller falls back).
3. **Requests are values.** No pointers into AI memory are stored by the port beyond the submit call.
4. **Results are immutable after completion** and live in the ticket result slab until released.
5. **Priority** (`Emergency`, `Engaged`, `Normal`, `Background`) is honored by the batch scheduler; emergency requests (grenade escape) are never deferred.
6. **Determinism**: given the same world state and request set, results are identical; completion is processed in ticket-ID order (see [determinism](determinism-and-rng.md)).
7. **Truth**: query ports return world facts (geometry, materials). Ports that expose entity identity/positions (World) are read by perception and services; decision code reads beliefs only.

## Interfaces

| Reads | Writes |
|---|---|
| Published snapshot, physics world (in query phase), nav tiles, hazard fields | Ticket results, command buffers, sound events |

Consumers: perception (rays), TQS (rays, Dijkstra, paths), verbs (paths, intents), squad sensors (viewsheds via TQS), hazards (field sampling).

## Parameters

| Name | Unit | Default | Allowed range |
|---|---|---|---|
| `Ports.MaxPendingRayBatches` | batches | 256 | 64–1024 |
| `Ports.MaxPendingPathRequests` | requests | 128 | 32–512 |
| `Ports.EmergencyReserveRays` | rays/frame | 128 | 64–512 |
| `Ports.QueryPhaseBudget` | ms core-time | 3.3 | 1–6 |

## Budgets

Port overhead itself (submit, copy, completion) must stay under **0.1 ms** per frame on the AI thread. Query execution costs are budgeted in [scheduler-and-budgets](scheduler-and-budgets.md) and [16-performance/budgets](../16-performance/budgets.md).

## Failure modes & fallbacks

| Failure | Behavior |
|---|---|
| Queue full | Invalid ticket; caller treats as "no result yet", retries next tick; counter `Ports.Rejected` |
| Path not found | Result `bFound=false`; verb fails → HFSM transition; never hangs |
| Tile not loaded (path into unstreamed area) | `PartialPath` flag + corridor to boundary |
| Entity destroyed between submit and result | Results referencing stale handles are filtered at read time (generation check) |
| Implementation missing (mock without nav) | Startup assert in dev; null-port guard returns failure tickets in shipping |

## Debugging

- Trace records `TicketSubmit` / `TicketDone` include port, request count, latency in frames.
- Overlay: rays drawn by result (green clear, yellow foliage-attenuated, red solid), paths with cost profile color.
- Port stats panel: queue depth, rejected requests, average latency per priority.

## Tests & KPIs

- Contract tests run the **same test suite against every implementation** (UE default, game, mock): identical semantics for hits, partial paths, invalid input.
- Property: no port call blocks (watchdog in tests).
- KPI: p99 ticket latency per priority (target: Emergency ≤ 1 frame, Engaged ≤ 2, Normal ≤ 3).

## Modding

Mods cannot add ports. Mod scripts access the world only through the belief API and a read-only subset of query helpers exposed by the [scripting sandbox](../17-modding/scripting-sandbox.md).

## Open questions

- Should the hazard port be merged into the World port once the hazard registry stabilizes?
- Do we need a dedicated audio-occlusion query port, or is the portal table (perception-owned) sufficient?

## See also

- [Tickets](tickets.md) · [Snapshot and commands](snapshot-and-commands.md) · [ECS contract](ecs-contract.md) · [Threading](threading-and-frame-timeline.md)
- [Path cost profiles](../06-spatial-reasoning/path-cost-profiles.md) · [TQS overview](../06-spatial-reasoning/tqs/tqs-overview.md)
- [C++ examples](../19-cpp-examples/cpp-examples.md)
