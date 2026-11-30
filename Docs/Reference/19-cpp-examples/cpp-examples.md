---
title: C++ implementation examples
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../00-overview/architecture-overview.md, ../01-core-runtime/ports-and-contracts.md]
---

# C++ implementation examples

## Purpose

This document shows **how the AI layer is meant to look in code**. Each section takes one system from the design docs and gives realistic headers and key `.cpp` fragments, so engineers can see the data layout, the threading rules and the contracts between systems before writing production code.

It's a companion to the system docs, not a replacement: the **why** lives in the system docs (linked in each section), and the **how** lives here.

## Conventions

| Rule | Meaning |
|---|---|
| **Illustrative sketches** | Code is "compiling in spirit": names, types and control flow are deliberate, but includes, error handling and some helpers are omitted. Don't copy-paste into production without review |
| **UE coding standard** | `F` for structs/classes, `I` for interfaces, `E` for enums, `T` for templates, `b` for bools. `check`/`ensure` for invariants |
| **No UObjects in the AI runtime** | Runtime modules (`AICore`, `AIPerception`, `AIBeliefs`, `AIDecision`, `AITQS`, `AIALife`) never touch `UObject`, `AActor` or `UWorld`. UObjects exist only in editor and asset modules, and in the UE default port implementations |
| **SoA pools** | Per-agent brain data lives in AI-owned structure-of-arrays pools indexed by a dense agent index; entity handles map to indices |
| **POD cooked data** | Everything the runtime executes (HFSM programs, utility profiles, HTN domains, TQS queries) is cooked plain data with offsets and indices, loadable with a memcpy and version-checked by hash |
| **Determinism** | Seeded RNG per agent, stable iteration order, deterministic merges of per-worker buffers |
| **Threading** | The AI thread reads only the published snapshot and its own pools. It talks to the world only through ports, commands and tickets |
| **Time** | `FSimTime` = simulation time in seconds as `double`; ticks are `uint32` |

## Module layout

| Module | Type | Contents |
|---|---|---|
| `AICore` | Runtime | Handles, tickets, snapshot, commands, blackboard, condition VM, reservations, RNG, trace, scheduler |
| `AIPerception` | Runtime | Stimulus bus, hearing, vision (VisPair, ray scheduler, foliage march), smell, attention, hazards awareness |
| `AIBeliefs` | Runtime | Tracks, particle filter, data association, squad knowledge, memory, learning profiles |
| `AIDecision` | Runtime | Utility, HFSM runtime + verbs, squad HTN, job board, morale, creature drives, aim controller, daily life |
| `AITQS` | Runtime | Tactical query service, generators, tests, tactical data per tile |
| `AIALife` | Runtime | World graph, records, discrete-event simulation, statistical combat, LOD tiers and transitions |
| `AIPortsUE` | Runtime | Default port implementations on UE (`UWorld` traces, `UNavigationSystemV1`, actors) for prototyping and editor previews |
| `AIPortsGame` | Runtime | Game port implementations on Box3D, custom Recast and Flecs |
| `AIEditor` | Editor | StateTree schema and cooker, asset editors, previews, validators |
| `AITests` | Editor/Program | Headless sim harness, mock ports, scenario DSL, property tests |

Dependencies point **downward only**: `AIDecision` → `AIBeliefs` → `AIPerception` → `AICore`. Port implementations depend on `AICore` and on the engine or game, never the other way.

## Contents

1. [Ports](#1-ports)
2. [Ticket pool](#2-ticket-pool)
3. [Snapshot double buffer and command queue](#3-snapshot-double-buffer-and-command-queue)
4. [ECS contract: Flecs systems](#4-ecs-contract-flecs-systems)
5. [Blackboard layout and cooked offsets](#5-blackboard-layout-and-cooked-offsets)
6. [Condition VM](#6-condition-vm)
7. [Reservations and leases](#7-reservations-and-leases)
8. [Stimulus bus and hearing](#8-stimulus-bus-and-hearing)
9. [Attention, salience and reflexes](#9-attention-salience-and-reflexes)
10. [VisPair, ray scheduler, foliage march](#10-vispair-ray-scheduler-foliage-march)
11. [Detection accumulator](#11-detection-accumulator)
12. [Tracks and the navmesh particle filter](#12-tracks-and-the-navmesh-particle-filter)
13. [Utility evaluation](#13-utility-evaluation)
14. [HFSM runtime and verbs](#14-hfsm-runtime-and-verbs)
15. [StateTree cooker (editor)](#15-statetree-cooker-editor)
16. [Squad HTN planner](#16-squad-htn-planner)
17. [Job board allocator](#17-job-board-allocator)
18. [TQS pipeline](#18-tqs-pipeline)
19. [Aim controller](#19-aim-controller)
20. [Hazard framework](#20-hazard-framework)
21. [Morale and contagion](#21-morale-and-contagion)
22. [Creature drives and courage](#22-creature-drives-and-courage)
23. [Smell puffs and wind](#23-smell-puffs-and-wind)
24. [A-Life discrete events and statistical combat](#24-a-life-discrete-events-and-statistical-combat)
25. [Tier promotion with invisible placement](#25-tier-promotion-with-invisible-placement)
26. [Daily life: assignment and scenes](#26-daily-life-assignment-and-scenes)
27. [Learning tendencies](#27-learning-tendencies)
28. [Trace macros and ring buffer](#28-trace-macros-and-ring-buffer)
29. [Tests: scenarios, properties, mock ports](#29-tests-scenarios-properties-mock-ports)
30. [Sandboxed script hooks](#30-sandboxed-script-hooks)

---

## Shared basic types

Used by every section below.

```cpp
// AICore/Public/AITypes.h
#pragma once
#include "CoreMinimal.h"

using FSimTime = double;          // simulation seconds
using FTickIndex = uint32;

// Generation-safe handle to a body entity (mirrors the Flecs entity id + generation).
struct FAIEntity
{
    uint32 Index = 0;
    uint32 Generation = 0;
    bool IsValid() const { return Index != 0; }
    bool operator==(const FAIEntity& O) const { return Index == O.Index && Generation == O.Generation; }
};

// Dense index into AI SoA pools (stable while the agent has a brain).
struct FAgentIdx  { uint32 Value = INDEX_NONE; bool IsValid() const { return Value != INDEX_NONE; } };
struct FSquadIdx  { uint32 Value = INDEX_NONE; };

enum class ESimTier : uint8 { Near, Far, VeryFar };

// Deterministic per-agent random stream (PCG32-like).
struct FAIRng
{
    uint64 State = 0x853c49e6748fea9bULL;
    uint64 Inc   = 0xda3e39cb94b95bdbULL;
    void   Seed(uint64 S, uint64 Stream) { State = 0; Inc = (Stream << 1u) | 1u; Next(); State += S; Next(); }
    uint32 Next()
    {
        const uint64 Old = State;
        State = Old * 6364136223846793005ULL + Inc;
        const uint32 X = uint32(((Old >> 18u) ^ Old) >> 27u);
        const uint32 R = uint32(Old >> 59u);
        return (X >> R) | (X << ((~R + 1u) & 31));
    }
    float   Uniform()  { return (Next() >> 8) * (1.f / 16777216.f); }
    float   Gauss()    { float U1 = FMath::Max(Uniform(), 1e-7f), U2 = Uniform();
                         return FMath::Sqrt(-2.f * FMath::Loge(U1)) * FMath::Cos(2.f * PI * U2); }
    FVector2f Gauss2() { return { Gauss(), Gauss() }; }
};
```

---

## 1. Ports

Design: [../01-core-runtime/ports-and-contracts.md](../01-core-runtime/ports-and-contracts.md)

The AI core reaches the world **only** through ports. Every query that touches physics or navigation is **async and ticketed** (section 2). The UE default implementation lets us prototype on stock UE; the game implementation runs on Box3D, custom Recast and Flecs.

```cpp
// AICore/Public/Ports/AIPorts.h
#pragma once
#include "AITypes.h"
#include "Tickets/AITicket.h"

struct FRayRequest
{
    FVector3f From, To;
    uint16    ChannelMask;      // solid geometry, characters, ...
    uint8     Flags;            // bWantMaterial, bWantAllHits (penetration), ...
};

struct FRayResult
{
    bool      bHit = false;
    float     Fraction = 1.f;
    FVector3f Normal;
    uint16    MaterialId = 0;   // Box3D material → ballistic/acoustic class
    FAIEntity HitEntity;
};

struct FPathRequest
{
    FAIEntity  Agent;
    FVector3f  From, To;
    uint8      AgentSizeClass;  // human, small, medium, large creature
    uint8      CostProfile;     // MinExposure, Assault, Sneak, Retreat, Bounding...
    uint32     ExposureLayer;   // optional: enemy viewshed / danger layer id
};

struct FPathResult
{
    bool     bFound = false;
    uint32   PathHandle = 0;    // corridor owned by the nav system, consumed by ECS movement
    float    Length = 0.f;
    float    Exposure = 0.f;
};

class IAIPhysicsQuery
{
public:
    virtual ~IAIPhysicsQuery() = default;
    // Batched. Results are delivered through the ticket pool after the physics query phase.
    virtual FAITicket SubmitRays(FAgentIdx Requester, TConstArrayView<FRayRequest> Rays) = 0;
    virtual FAITicket SubmitSweep(FAgentIdx Requester, const FVector3f& From, const FVector3f& To, float Radius, uint16 Mask) = 0;
};

class IAINavQuery
{
public:
    virtual ~IAINavQuery() = default;
    virtual FAITicket FindPath(const FPathRequest& Req) = 0;
    virtual FAITicket BoundedDijkstra(FAgentIdx Requester, const FVector3f& Origin, float MaxCost, uint8 CostProfile) = 0;
    virtual uint32    NearestPoly(const FVector3f& P, uint8 SizeClass) const = 0;   // sync, read-only
};

class IAIWorldQuery
{
public:
    virtual ~IAIWorldQuery() = default;
    virtual const struct FWorldSnapshot& Snapshot() const = 0;
};

class IAICommandSink
{
public:
    virtual ~IAICommandSink() = default;
    virtual struct FAICommandBuffer& BufferForWorker(int32 WorkerIndex) = 0;
};

struct FAIPorts
{
    IAIPhysicsQuery* Physics  = nullptr;
    IAINavQuery*     Nav      = nullptr;
    IAIWorldQuery*   World    = nullptr;
    class IAITacticalQuery* Tactical = nullptr;   // TQS service (section 18)
    IAICommandSink*  Commands = nullptr;
};
```

### UE default implementation (prototype / editor preview)

```cpp
// AIPortsUE/Private/UEPhysicsQuery.cpp
// Runs on the game thread inside a tick function; completes tickets immediately (one frame latency kept
// by publishing results at the same point as the game implementation does).
class FUEPhysicsQuery final : public IAIPhysicsQuery
{
public:
    FUEPhysicsQuery(UWorld* InWorld, FAITicketPool& InTickets) : World(InWorld), Tickets(InTickets) {}

    virtual FAITicket SubmitRays(FAgentIdx Requester, TConstArrayView<FRayRequest> Rays) override
    {
        const FAITicket T = Tickets.Alloc(Requester);
        FPending& P = Pending.AddDefaulted_GetRef();
        P.Ticket = T;
        P.Rays.Append(Rays.GetData(), Rays.Num());
        return T;
    }

    // Called by an engine tick function after physics simulation.
    void Flush()
    {
        FCollisionQueryParams Params(SCENE_QUERY_STAT(AIRay), /*bTraceComplex*/ false);
        for (FPending& P : Pending)
        {
            TArray<FRayResult, TInlineAllocator<16>> Results;
            for (const FRayRequest& R : P.Rays)
            {
                FHitResult Hit;
                const bool bHit = World->LineTraceSingleByChannel(Hit, FVector(R.From), FVector(R.To), ECC_Visibility, Params);
                Results.Add({ bHit, bHit ? float(Hit.Time) : 1.f, FVector3f(Hit.ImpactNormal), /*Material*/ 0, {} });
            }
            Tickets.Complete(P.Ticket, Results.GetData(), Results.Num() * sizeof(FRayResult));
        }
        Pending.Reset();
    }

private:
    struct FPending { FAITicket Ticket; TArray<FRayRequest> Rays; };
    UWorld* World;
    FAITicketPool& Tickets;
    TArray<FPending> Pending;
};
```

### Game implementation (Box3D)

```cpp
// AIPortsGame/Private/Box3DPhysicsQuery.cpp
// Requests are queued by the AI thread (lock-free), executed as parallel jobs in the "AI query phase"
// right after the Box3D step, while no step is running.
class FBox3DPhysicsQuery final : public IAIPhysicsQuery
{
public:
    virtual FAITicket SubmitRays(FAgentIdx Requester, TConstArrayView<FRayRequest> Rays) override
    {
        const FAITicket T = Tickets.Alloc(Requester);
        Incoming.Enqueue({ T, TArray<FRayRequest>(Rays.GetData(), Rays.Num()) });
        return T;
    }

    // Called from the Flecs pipeline in the query phase.
    void RunQueryPhase(b3WorldId World, FJobSystem& Jobs)
    {
        TArray<FBatch> Batch;
        FBatch B; while (Incoming.Dequeue(B)) { Batch.Add(MoveTemp(B)); }
        // Deterministic: process in ticket order, not arrival order.
        Batch.Sort([](const FBatch& A, const FBatch& C) { return A.Ticket.Index < C.Ticket.Index; });

        Jobs.ParallelFor(Batch.Num(), [&](int32 i)
        {
            FBatch& Job = Batch[i];
            TArray<FRayResult, TInlineAllocator<16>> Out;
            for (const FRayRequest& R : Job.Rays)
            {
                b3RayResult Hit = b3World_CastRayClosest(World, ToB3(R.From), ToB3(R.To - R.From), ToFilter(R.ChannelMask));
                Out.Add({ Hit.hit, Hit.fraction, FromB3(Hit.normal), MaterialOf(Hit.shapeId), EntityOf(Hit.shapeId) });
            }
            Tickets.Complete(Job.Ticket, Out.GetData(), Out.Num() * sizeof(FRayResult));
        });
    }

private:
    struct FBatch { FAITicket Ticket; TArray<FRayRequest> Rays; };
    TQueue<FBatch, EQueueMode::Mpsc> Incoming;
    FAITicketPool& Tickets;
};
```

---

## 2. Ticket pool

Design: [../01-core-runtime/tickets.md](../01-core-runtime/tickets.md)

A ticket is a handle to an async result. Ports complete tickets on their threads; the AI thread checks and consumes them. Generations make stale tickets harmless.

```cpp
// AICore/Public/Tickets/AITicket.h
#pragma once
#include "AITypes.h"
#include <atomic>

struct FAITicket
{
    uint32 Index = 0;        // 0 = invalid
    uint32 Gen = 0;
    bool IsValid() const { return Index != 0; }
};

class FAITicketPool
{
public:
    enum class EState : uint8 { Free, Pending, Ready };

    explicit FAITicketPool(uint32 Capacity, uint32 ResultArenaBytes);

    FAITicket Alloc(FAgentIdx Requester);                               // AI thread only
    void      Complete(FAITicket T, const void* Data, uint32 Size);     // any thread
    bool      IsReady(FAITicket T) const;                               // AI thread
    template<class TResult> TConstArrayView<TResult> Results(FAITicket T) const;
    void      Release(FAITicket T);                                     // AI thread

    // Agents whose tickets completed since last drain (to wake sleeping HFSMs).
    void DrainWakeups(TArray<FAgentIdx>& Out);

private:
    struct FSlot
    {
        std::atomic<uint8> State { uint8(EState::Free) };
        uint32 Gen = 0;
        FAgentIdx Requester;
        uint32 ResultOffset = 0, ResultSize = 0;
    };
    TArray<FSlot> Slots;
    TArray<uint32> FreeList;                     // AI thread only
    FAIResultArena Arena;                        // lock-free bump allocator, reset per frame pair
    TQueue<FAgentIdx, EQueueMode::Mpsc> Wakeups;
};
```

```cpp
// AICore/Private/Tickets/AITicket.cpp
FAITicket FAITicketPool::Alloc(FAgentIdx Requester)
{
    checkf(FreeList.Num() > 0, TEXT("Ticket pool exhausted: raise capacity or lower request rate"));
    const uint32 I = FreeList.Pop(EAllowShrinking::No);
    FSlot& S = Slots[I];
    S.Gen++;
    S.Requester = Requester;
    S.State.store(uint8(EState::Pending), std::memory_order_relaxed);
    return { I, S.Gen };
}

void FAITicketPool::Complete(FAITicket T, const void* Data, uint32 Size)
{
    FSlot& S = Slots[T.Index];
    if (S.Gen != T.Gen) { return; }                         // released/cancelled meanwhile: drop result
    S.ResultOffset = Arena.Write(Data, Size);
    S.ResultSize = Size;
    S.State.store(uint8(EState::Ready), std::memory_order_release);   // publish result before state
    Wakeups.Enqueue(S.Requester);
}

bool FAITicketPool::IsReady(FAITicket T) const
{
    const FSlot& S = Slots[T.Index];
    return S.Gen == T.Gen && S.State.load(std::memory_order_acquire) == uint8(EState::Ready);
}

void FAITicketPool::Release(FAITicket T)
{
    if (!T.IsValid()) return;
    FSlot& S = Slots[T.Index];
    if (S.Gen != T.Gen) return;
    S.Gen++;                                                // invalidates late completions
    S.State.store(uint8(EState::Free), std::memory_order_relaxed);
    FreeList.Push(T.Index);
}

void FAITicketPool::DrainWakeups(TArray<FAgentIdx>& Out)
{
    FAgentIdx A; while (Wakeups.Dequeue(A)) { Out.Add(A); }
    Out.Sort([](FAgentIdx X, FAgentIdx Y) { return X.Value < Y.Value; });   // deterministic processing
}
```

---

## 3. Snapshot double buffer and command queue

Design: [../01-core-runtime/snapshot-and-commands.md](../01-core-runtime/snapshot-and-commands.md)

```cpp
// AICore/Public/World/WorldSnapshot.h
struct FWorldSnapshot
{
    FSimTime  Time = 0.0;
    uint32    Frame = 0;

    // Near tier: full rows. Far tier: reduced rows. Sorted by entity index (determinism).
    struct FNearRows
    {
        TArray<FAIEntity>  Entity;
        TArray<FVector3f>  Pos, Vel, EyePos, HeadDir, AimDir, MuzzlePos;
        TArray<uint8>      Stance, HandsState, Faction;
        TArray<float>      Health, Stamina;
        TArray<uint16>     Flags;           // Arrived, PathBlocked, InTraversal, WeaponReady, CanFire...
        TArray<uint32>     LastIntentId;    // echo for command completion
        TArray<FVector3f>  BodyPoints[8];   // head, chest, pelvis... from animation pose
        TArray<uint16>     AmmoInMag, Mags;
    } Near;

    struct FFarRows
    {
        TArray<FAIEntity> Entity;
        TArray<FVector3f> Pos, Vel;
        TArray<float>     Health;
        TArray<uint8>     Faction, Stance;
    } Far;

    TMap<FAIEntity, uint32> NearLookup;     // entity → row (built once per publish)
};

class FSnapshotExchange
{
public:
    // Flecs side: write into the back buffer, then publish.
    FWorldSnapshot& BeginWrite() { return Buffers[WriteIdx]; }
    void Publish()
    {
        Latest.store(WriteIdx, std::memory_order_release);
        WriteIdx = (WriteIdx + 1) % 3;      // triple buffer: writer never blocks the reader
    }
    // AI side: acquire the latest complete snapshot.
    const FWorldSnapshot& Acquire()
    {
        ReadIdx = Latest.load(std::memory_order_acquire);
        return Buffers[ReadIdx];
    }
private:
    FWorldSnapshot Buffers[3];
    std::atomic<int32> Latest { 0 };
    int32 WriteIdx = 1, ReadIdx = 0;
};
```

```cpp
// AICore/Public/Commands/AICommands.h
enum class EAICommand : uint8 { SetMoveIntent, StopMove, SetAimIntent, SetLookIntent, SetStance, SetLean,
                                TriggerPress, TriggerRelease, UseItem, Interact, Traverse, Gesture, EmitVoice };

struct FAICommand
{
    FAIEntity  Target;
    EAICommand Type;
    uint32     IntentId;        // echoed back in the snapshot (completion matching)
    uint32     Seq;             // per-agent sequence for stable ordering
    alignas(16) uint8 Payload[48];
};

struct FAICommandBuffer          // one per AI worker, no locking
{
    TArray<FAICommand> Commands;
    template<class T> void Push(FAIEntity E, EAICommand Ty, uint32 Intent, uint32 Seq, const T& Data)
    {
        static_assert(sizeof(T) <= 48);
        FAICommand& C = Commands.AddUninitialized_GetRef();
        C.Target = E; C.Type = Ty; C.IntentId = Intent; C.Seq = Seq;
        FMemory::Memcpy(C.Payload, &Data, sizeof(T));
    }
};

// End of AI tick: deterministic merge into the queue consumed by Flecs.
void MergeCommandBuffers(TArrayView<FAICommandBuffer> Workers, TArray<FAICommand>& OutQueue)
{
    OutQueue.Reset();
    for (FAICommandBuffer& W : Workers) { OutQueue.Append(W.Commands); W.Commands.Reset(); }
    // Stable regardless of which worker processed which agent.
    Algo::StableSort(OutQueue, [](const FAICommand& A, const FAICommand& B)
    {
        return A.Target.Index != B.Target.Index ? A.Target.Index < B.Target.Index : A.Seq < B.Seq;
    });
}
```

---

## 4. ECS contract: Flecs systems

Design: [../01-core-runtime/ecs-contract.md](../01-core-runtime/ecs-contract.md)

Body data lives in Flecs components. The AI brain lives in AI-owned pools. Tier changes add or remove components. Flecs systems build the snapshot per tier and drain the command queue.

```cpp
// AIPortsGame/Private/FlecsAIBridge.cpp
// Components (body side)
struct CTransform  { FVector3f Pos; FQuat4f Rot; };
struct CVelocity   { FVector3f V; };
struct CHealth     { float Value; };
struct CFaction    { uint8 Id; };
struct CStance     { uint8 Value; };
struct CAnimPose   { FVector3f Eye, HeadDir, AimDir, Muzzle, BodyPoints[8]; };
struct CWeaponState{ uint8 Hands; uint16 Ammo, Mags; uint16 Flags; };
struct CMoveIntent { uint32 IntentId; uint32 PathHandle; uint8 Gait, Stance, Facing; FVector3f FacingTarget; };
// Tier tags
struct TAINear {}; struct TAIFar {};

void RegisterAIBridge(flecs::world& W, FSnapshotExchange& Exchange, FAICommandQueue& Queue)
{
    // 1) Drain commands early in the frame (before movement/weapons).
    W.system("AI_DrainCommands").kind(flecs::PreUpdate).run([&](flecs::iter& It)
    {
        TArray<FAICommand> Cmds; Queue.Swap(Cmds);          // single consumer
        It.world().defer_begin();
        for (const FAICommand& C : Cmds)
        {
            flecs::entity E = It.world().get_alive(C.Target.Index);
            if (!E.is_valid() || Generation(E) != C.Target.Generation) continue;   // stale handle: drop
            ApplyCommand(E, C);   // sets CMoveIntent / aim / stance components, enqueues weapon actions
        }
        It.world().defer_end();
    });

    // 2) Build the snapshot at the end of the frame, per tier.
    W.system("AI_BuildSnapshot").kind(flecs::PostUpdate).run([&](flecs::iter& It)
    {
        FWorldSnapshot& S = Exchange.BeginWrite();
        ResetKeepCapacity(S);
        S.Time = CurrentSimTime(It.world()); S.Frame = CurrentFrame(It.world());

        It.world().query_builder<const CTransform, const CVelocity, const CHealth, const CFaction,
                                 const CStance, const CAnimPose, const CWeaponState>()
            .with<TAINear>().build()
            .each([&](flecs::entity E, const CTransform& T, const CVelocity& V, const CHealth& H,
                      const CFaction& F, const CStance& St, const CAnimPose& P, const CWeaponState& Wp)
            {
                AppendNearRow(S.Near, ToHandle(E), T, V, H, F, St, P, Wp);
            });

        // Far tier: refreshed only for the slice scheduled this frame (staggered), other rows copied.
        It.world().query_builder<const CTransform, const CVelocity, const CHealth, const CFaction>()
            .with<TAIFar>().build()
            .each([&](flecs::entity E, const CTransform& T, const CVelocity& V, const CHealth& H, const CFaction& F)
            {
                AppendFarRow(S.Far, ToHandle(E), T, V, H, F);
            });

        SortRowsByEntity(S);      // determinism, independent of archetype/table order
        BuildLookup(S);
        Exchange.Publish();
    });
}

// Tier change requested by the AI LOD manager (batched, applied in deferred mode, max N per frame).
void ApplyTierChange(flecs::world& W, FAIEntity Handle, ESimTier NewTier)
{
    flecs::entity E = W.get_alive(Handle.Index);
    if (!E.is_valid()) return;
    switch (NewTier)
    {
    case ESimTier::Near: E.remove<TAIFar>().add<TAINear>().add<CAnimPose>().add<CWeaponState>(); break;
    case ESimTier::Far:  E.remove<TAINear>().remove<CAnimPose>().add<TAIFar>(); break;
    case ESimTier::VeryFar: E.destruct(); break;   // record persists in A-Life; body is gone
    }
}
```

---

## 5. Blackboard layout and cooked offsets

Design: [../01-core-runtime/blackboard-layout.md](../01-core-runtime/blackboard-layout.md)

The blackboard is the ABI between perception, beliefs, squad, utility and HFSM: names in the editor, offsets at runtime.

```cpp
// AICore/Public/Blackboard/AIBlackboard.h
enum class EBBType : uint8 { Bool, Int, Float, Vec3, Entity, Track, Tag };

struct FBBKeyCooked { uint32 NameHash; uint16 Offset; EBBType Type; };

struct FBlackboardLayoutCooked
{
    uint32 LayoutHash = 0;           // must match every program cooked against it
    uint16 SizeBytes = 0;
    TArray<FBBKeyCooked> Keys;       // sorted by NameHash (editor/debug lookup only)
    TArray<uint8> Defaults;          // SizeBytes of default values
};

// SoA-friendly: one contiguous blob per agent inside a pool.
class FBlackboardPool
{
public:
    void Init(const FBlackboardLayoutCooked& L, int32 MaxAgents)
    {
        Layout = &L; Stride = Align(L.SizeBytes, 16);
        Data.SetNumZeroed(Stride * MaxAgents);
    }
    uint8* Agent(FAgentIdx A) { return Data.GetData() + A.Value * Stride; }
    template<class T> T&       Ref(FAgentIdx A, uint16 Off) { return *reinterpret_cast<T*>(Agent(A) + Off); }
    template<class T> const T& Get(FAgentIdx A, uint16 Off) const { return *reinterpret_cast<const T*>(Data.GetData() + A.Value * Stride + Off); }
    void Reset(FAgentIdx A) { FMemory::Memcpy(Agent(A), Layout->Defaults.GetData(), Layout->SizeBytes); }
private:
    const FBlackboardLayoutCooked* Layout = nullptr;
    uint32 Stride = 0;
    TArray<uint8, TAlignedHeapAllocator<16>> Data;
};

// A cooked parameter: literal, blackboard, or snapshot field.
template<class T>
struct FAIParamCooked
{
    uint8  Source;          // 0 literal, 1 blackboard, 2 snapshot field
    uint16 Offset;          // BB offset or snapshot field id
    T      Literal;
};
```

```cpp
// AIEditor/Private/BlackboardCooker.cpp
FBlackboardLayoutCooked CookLayout(const UAIBlackboardLayout& Asset, FCookLog& Log)
{
    TArray<const FAIBlackboardKeyDef*> Keys;
    for (const FAIBlackboardKeyDef& K : Asset.Keys) Keys.Add(&K);
    // Pack by alignment (largest first) for tight layout.
    Keys.Sort([](const auto& A, const auto& B) { return AlignOf(A.Type) > AlignOf(B.Type); });

    FBlackboardLayoutCooked Out; uint16 Off = 0;
    for (const FAIBlackboardKeyDef* K : Keys)
    {
        Off = Align(Off, AlignOf(K->Type));
        Out.Keys.Add({ GetTypeHash(K->Name), Off, K->Type });
        Off += SizeOf(K->Type);
    }
    Out.SizeBytes = Off;
    Out.Defaults.SetNumZeroed(Off);
    WriteDefaults(Asset, Out);
    Out.Keys.Sort([](const auto& A, const auto& B) { return A.NameHash < B.NameHash; });
    Out.LayoutHash = HashLayout(Out);
    return Out;
}
```

---

## 6. Condition VM

Design: [../01-core-runtime/condition-vm.md](../01-core-runtime/condition-vm.md)

One small stack VM evaluates HFSM transitions, HTN preconditions, TQS inputs and utility consideration inputs. In **explain mode** (focused agents) it records every value for the "why" trace.

```cpp
// AICore/Public/VM/AIConditionVM.h
enum class EOp : uint8
{
    PushF, LoadBBF, LoadBBB, LoadSnapF, EventSet,
    Add, Sub, Mul, Div, Min, Max, Abs, Clamp01,
    CmpLt, CmpLe, CmpGt, CmpGe, CmpEq,
    And, Or, Not,
    CallPred, CallInput,
    Ret
};

struct FVMContext
{
    FAgentIdx Agent;
    const uint8* Blackboard;
    const FWorldSnapshot* Snap;
    uint32 SnapRow;
    uint32 PendingEvents;
    const struct FAIPredicateTable* Preds;
    struct FVMExplain* Explain = nullptr;     // non-null only for focused agents
};

class FAIConditionVM
{
public:
    static float Eval(const uint8* Code, FVMContext& C)
    {
        float Stack[16]; int32 Sp = 0;
        const uint8* Ip = Code;
        for (;;)
        {
            const EOp Op = EOp(*Ip++);
            switch (Op)
            {
            case EOp::PushF:     Stack[Sp++] = Read<float>(Ip); break;
            case EOp::LoadBBF:   Stack[Sp++] = *reinterpret_cast<const float*>(C.Blackboard + Read<uint16>(Ip)); break;
            case EOp::LoadBBB:   Stack[Sp++] = C.Blackboard[Read<uint16>(Ip)] ? 1.f : 0.f; break;
            case EOp::LoadSnapF: Stack[Sp++] = C.Snap->ReadFloatField(Read<uint16>(Ip), C.SnapRow); break;
            case EOp::EventSet:  Stack[Sp++] = (C.PendingEvents & Read<uint32>(Ip)) ? 1.f : 0.f; break;
            case EOp::Add: Sp--; Stack[Sp-1] += Stack[Sp]; break;
            case EOp::Mul: Sp--; Stack[Sp-1] *= Stack[Sp]; break;
            case EOp::CmpLt: Sp--; Stack[Sp-1] = Stack[Sp-1] <  Stack[Sp] ? 1.f : 0.f; break;
            case EOp::CmpGe: Sp--; Stack[Sp-1] = Stack[Sp-1] >= Stack[Sp] ? 1.f : 0.f; break;
            case EOp::And: Sp--; Stack[Sp-1] = (Stack[Sp-1] != 0.f && Stack[Sp] != 0.f) ? 1.f : 0.f; break;
            case EOp::Or:  Sp--; Stack[Sp-1] = (Stack[Sp-1] != 0.f || Stack[Sp] != 0.f) ? 1.f : 0.f; break;
            case EOp::Not: Stack[Sp-1] = Stack[Sp-1] != 0.f ? 0.f : 1.f; break;
            case EOp::Clamp01: Stack[Sp-1] = FMath::Clamp(Stack[Sp-1], 0.f, 1.f); break;
            case EOp::CallPred:  Stack[Sp++] = C.Preds->Call(Read<uint16>(Ip), C) ? 1.f : 0.f; break;
            case EOp::Ret:       return Sp > 0 ? Stack[Sp-1] : 0.f;
            default: checkNoEntry(); return 0.f;
            }
            if (C.Explain) C.Explain->Record(uint32(Ip - Code), Op, Stack[Sp-1]);   // value after each op
        }
    }
    static bool EvalBool(const uint8* Code, FVMContext& C) { return Eval(Code, C) != 0.f; }

private:
    template<class T> static T Read(const uint8*& Ip) { T V; FMemory::Memcpy(&V, Ip, sizeof(T)); Ip += sizeof(T); return V; }
};
```

The explain record is rendered by the debugger using the cooked debug table (op offset → source expression), e.g. `Outnumber (1.2) >= 1.5 ✗`.

---

## 7. Reservations and leases

Design: [../01-core-runtime/reservations-and-leases.md](../01-core-runtime/reservations-and-leases.md)

Cover points, jobs, slots, door links: anything one agent must hold exclusively (or up to N). Claims are CAS-based so parallel HFSM groups can claim without locks; leases expire as a backstop against leaks.

```cpp
// AICore/Public/Reservations/AIReservations.h
struct FReservation { uint32 Slot = INDEX_NONE; uint32 Gen = 0; bool IsValid() const { return Slot != INDEX_NONE; } };

class FReservationTable
{
public:
    // Packed word: [owner agent 24 bits][expiry tick low 8 bits used only as change counter]
    bool TryClaim(uint32 ResourceId, FAgentIdx Agent, FTickIndex Now, uint32 LeaseTicks, FReservation& Out)
    {
        FEntry& E = Entries[ResourceId];
        uint64 Expected = E.Word.load(std::memory_order_acquire);
        for (;;)
        {
            const bool bFree = Owner(Expected) == FreeOwner || ExpiryOf(ResourceId) < Now;
            if (!bFree && Owner(Expected) != Agent.Value) return false;
            const uint64 Desired = Pack(Agent.Value, Counter(Expected) + 1);
            if (E.Word.compare_exchange_weak(Expected, Desired, std::memory_order_acq_rel))
            {
                Expiry[ResourceId] = Now + LeaseTicks;     // written only by the owner
                Out = { ResourceId, Counter(Desired) };
                return true;
            }
        }
    }

    void Renew(const FReservation& R, FTickIndex Now, uint32 LeaseTicks)
    {
        if (StillMine(R)) Expiry[R.Slot] = Now + LeaseTicks;
    }

    void Release(FReservation& R)
    {
        if (!R.IsValid()) return;
        FEntry& E = Entries[R.Slot];
        uint64 Expected = E.Word.load(std::memory_order_acquire);
        if (Counter(Expected) == R.Gen)
            E.Word.compare_exchange_strong(Expected, Pack(FreeOwner, Counter(Expected) + 1));
        R = {};
    }

    // Multi-claimant resources (jobs with maxClaimants > 1) use a small counter instead.
    bool TryClaimShared(uint32 ResourceId, uint8 MaxClaimants);

private:
    static constexpr uint32 FreeOwner = 0xFFFFFF;
    struct FEntry { std::atomic<uint64> Word { Pack(FreeOwner, 0) }; };
    TArray<FEntry> Entries;
    TArray<FTickIndex> Expiry;
    static uint64 Pack(uint32 Owner, uint32 Ctr) { return (uint64(Owner) << 32) | Ctr; }
    static uint32 Owner(uint64 W) { return uint32(W >> 32); }
    static uint32 Counter(uint64 W) { return uint32(W); }
    FTickIndex ExpiryOf(uint32 Id) const { return Expiry[Id]; }
    bool StillMine(const FReservation& R) const { return Counter(Entries[R.Slot].Word.load()) == R.Gen; }
};
```

**Rule:** every verb that claims something releases it in `Exit` (section 14). The lease expiry only catches bugs; the leak detector reports any lease that expired while its owner was alive.


---

## 8. Stimulus bus and hearing

Design: [../02-perception/stimulus-bus.md](../02-perception/stimulus-bus.md), [../02-perception/hearing-propagation.md](../02-perception/hearing-propagation.md), [../02-perception/hearing-reception-masking.md](../02-perception/hearing-reception-masking.md)

ECS systems emit sound events into a separate event system. Events are **coalesced once** on intake, then propagated to listeners on workers. Arrival time includes the **speed of sound**.

```cpp
// AIPerception/Public/Stimuli/AISoundEvent.h
struct FSoundEvent
{
    FSimTime  Time;
    FVector3f Pos;
    FAIEntity SourceTruth;        // readable by perception only (truth-leak boundary)
    uint16    Category;           // cooked SoundStimulusDef id
    uint8     Count = 1;          // coalesced count
    uint8     Flags;              // Impulsive, Continuous, Phantom (psi), ...
    float     Loudness1m;         // dB SPL at 1 m
    uint32    RoomId;             // 0 = outdoors
    FVector3f Dir;                // bullet crack: trajectory direction
};

struct FSoundCategoryCooked
{
    float MaxRange;
    float AbsorptionDbPerM;       // band-dependent atmospheric absorption
    float CoalesceWindow;         // seconds
    float SaliencePrior;
    uint8 Band;                   // 0 Low / 1 Mid / 2 High
};
```

```cpp
// AIPerception/Private/Stimuli/SoundCoalescer.cpp
// Merges bursts and repeated events per (source, category) within the category window.
void FSoundCoalescer::Intake(TArrayView<const FSoundEvent> Raw, TArray<FSoundEvent>& Out)
{
    for (const FSoundEvent& E : Raw)
    {
        const FCoalesceKey Key{ E.SourceTruth, E.Category };
        if (FOpen* Open = OpenBySource.Find(Key))
        {
            if (E.Time - Open->Event.Time <= Cats[E.Category].CoalesceWindow)
            {
                Open->Event.Count = uint8(FMath::Min<int32>(255, Open->Event.Count + E.Count));
                Open->Event.Loudness1m = FMath::Max(Open->Event.Loudness1m, E.Loudness1m);
                continue;
            }
            Out.Add(Open->Event);
        }
        OpenBySource.Add(Key, { E });
    }
    FlushExpired(Out);
    Algo::Sort(Out, [](const FSoundEvent& A, const FSoundEvent& B)        // deterministic order
    { return A.Time != B.Time ? A.Time < B.Time : A.SourceTruth.Index < B.SourceTruth.Index; });
}
```

```cpp
// AIPerception/Private/Hearing/HearingPropagation.cpp
static constexpr float SpeedOfSound = 343.f;

struct FHeardSound { FAgentIdx Listener; uint32 EventIdx; float ReceivedDb; FSimTime ArrivalTime; FVector3f ApparentDir; };

float FHearing::Attenuate(const FSoundEvent& E, const FListener& L, FVector3f& OutApparentDir) const
{
    const FSoundCategoryCooked& Cat = Cats[E.Category];
    float Db; FVector3f ApparentPos = E.Pos;

    if (E.RoomId != 0 || L.RoomId != 0)
    {
        // Indoors/mixed: precomputed room-to-room table; apparent source = last portal on the path.
        const FPortalPath& P = Portals.Lookup(E.RoomId, L.RoomId);      // O(1), refreshed on door changes
        if (!P.bConnected) return -999.f;
        const float D = FVector3f::Dist(E.Pos, P.EntryPortalPos) + P.InnerDistance + FVector3f::Dist(P.ExitPortalPos, L.Pos);
        Db = E.Loudness1m - 20.f * FMath::LogX(10.f, FMath::Max(D, 1.f)) - P.PortalLossDb - Cat.AbsorptionDbPerM * D;
        // Loud sounds also pass straight through walls.
        const float Direct = FVector3f::Dist(E.Pos, L.Pos);
        const float WallDb = E.Loudness1m - 20.f * FMath::LogX(10.f, FMath::Max(Direct, 1.f))
                           - Walls.TransmissionLossDb(E.RoomId, L.RoomId);
        if (WallDb > Db) { Db = WallDb; } else { ApparentPos = P.ExitPortalPos; }
    }
    else
    {
        const float D = FVector3f::Dist(E.Pos, L.Pos);
        if (D > Cat.MaxRange) return -999.f;
        Db = E.Loudness1m - 20.f * FMath::LogX(10.f, FMath::Max(D, 1.f)) - Cat.AbsorptionDbPerM * D;
        if (Terrain.IsBelowHorizon(L.Pos, E.Pos)) Db -= Cat.Band == 2 ? 14.f : 8.f;   // diffraction over a ridge
        Db -= Terrain.ForestLossDb(L.Pos, E.Pos);
    }
    OutApparentDir = (ApparentPos - L.Pos).GetSafeNormal();
    return Db;
}

// Worker job: one coalesced event → all candidate listeners.
void FHearing::PropagateEvent(uint32 EventIdx, const FSoundEvent& E, TArray<FHeardSound>& Out) const
{
    TArray<FAgentIdx, TInlineAllocator<64>> Candidates;
    ListenerGrid.Query(E.Pos, Cats[E.Category].MaxRange, Candidates);
    for (FAgentIdx A : Candidates)
    {
        const FListener& L = Listeners[A.Value];
        FVector3f Dir;
        const float Db = Attenuate(E, L, Dir);
        if (Db < L.NoiseFloorDb + L.HearingThresholdDb) continue;          // masked: cheap early out
        const float Dist = FVector3f::Dist(E.Pos, L.Pos);
        Out.Add({ A, EventIdx, Db, E.Time + Dist / SpeedOfSound, Dir });
    }
}

// Listener noise floor: decays toward ambient, raised by loud sounds and own actions (masking).
void FListener::UpdateNoiseFloor(float AmbientDb, float RecentLoudestDb, float OwnActionDb, float Dt)
{
    const float Target = FMath::Max3(AmbientDb, RecentLoudestDb - 25.f, OwnActionDb);
    NoiseFloorDb = Target > NoiseFloorDb ? Target : FMath::FInterpTo(NoiseFloorDb, Target, Dt, 0.7f);
}
```

The listener inbox keeps at most 16 entries ranked by salience (section 9). The delay buffer releases each entry at `ArrivalTime + reaction latency`, and only then does localisation error get sampled (seeded per listener and event).

```cpp
// AIPerception/Private/Hearing/Localization.cpp
FSoundPercept Localize(const FHeardSound& H, const FSoundEvent& E, const FListenerSkill& K, FAIRng& Rng)
{
    const float Snr = H.ReceivedDb - K.NoiseFloorDb;
    FSoundPercept P;
    const float AzSigma = FMath::DegreesToRadians(K.BaseAzimuthDeg * (E.Band == 0 ? 1.6f : 1.f))
                        * FMath::Lerp(2.5f, 1.f, FMath::Clamp(Snr / 30.f, 0.f, 1.f)) * (E.RoomId ? 1.8f : 1.f);
    P.Azimuth = FMath::Atan2(H.ApparentDir.Y, H.ApparentDir.X) + Rng.Gauss() * AzSigma;
    P.AzimuthSigma = AzSigma;
    if (Rng.Uniform() < K.FrontBackFlipChance(Snr)) { P.Azimuth = MirrorFrontBack(P.Azimuth, K.HeadYaw); P.bFlipped = true; }
    const float TrueDist = FVector3f::Dist(E.Pos, K.Pos);
    P.DistLogSigma = K.DistLogSigma * (E.Flags & SoundFlag_Suppressed ? 1.5f : 1.f);
    P.DistEstimate = TrueDist * FMath::Exp(Rng.Gauss() * P.DistLogSigma) * (E.Flags & SoundFlag_Suppressed ? 1.6f : 1.f);
    P.Category = K.Classify(E.Category, Snr, Rng);                      // may misclassify at low SNR
    P.Time = H.ArrivalTime;
    return P;
}
```

---

## 9. Attention, salience and reflexes

Design: [../02-perception/attention-salience-reflexes.md](../02-perception/attention-salience-reflexes.md)

```cpp
// AIPerception/Public/Attention/AIAttention.h
struct FAttentionState
{
    float     Arousal = 0.2f;        // 0 relaxed … 1 combat
    FVector3f FocusDir = FVector3f::ForwardVector;
    float     FocusStrength = 0.f;   // 0 diffuse … 1 tunnel
    float     CognitiveLoad = 0.f;
    uint8     Habituation[64][4];    // category × direction quadrant, 0..255
};

struct FAttentionProfileCooked
{
    float OrientThreshold[3];        // by arousal band: relaxed / alert / combat
    float NoticeThreshold;
    float StartleSalience, StartleDistance;
    float InsideGain, OutsideGain;   // focus spotlight gains
    float FocusConeCos;
};

enum class EReflexBand : uint8 { None, Notice, Orient, Startle };
```

```cpp
// AIPerception/Private/Attention/AIAttention.cpp
float ComputeSalience(const FSoundCategoryCooked& Cat, const FAttentionState& S, const FSoundPercept& In,
                      float SnrDb, float Distance, bool bExplainedByFriendly)
{
    const float Snr       = FMath::Clamp(SnrDb / 30.f, 0.f, 1.f);
    const float Proximity = FMath::Clamp(1.f - Distance / 60.f, 0.f, 1.f);
    const float Novelty   = 1.f - S.Habituation[In.Category][DirectionQuadrant(In)] / 255.f;
    const float Unexpl    = bExplainedByFriendly ? 0.1f : 1.f;       // predictive: own squad's shots are expected
    return Cat.SaliencePrior * (0.5f + 0.5f * Snr) * (0.4f + 0.6f * Proximity) * Novelty * Unexpl;
}

EReflexBand DecideReflex(const FAttentionState& S, const FAttentionProfileCooked& P,
                         const FSoundPercept& In, float RawSalience, float Distance)
{
    // Startle override ignores focus: bullet crack by the head, explosion close.
    if (RawSalience >= P.StartleSalience && Distance <= P.StartleDistance) return EReflexBand::Startle;

    const bool bInside = FVector3f::DotProduct(S.FocusDir, In.WorldDir) >= P.FocusConeCos;
    const float Gain = bInside
        ? 1.f + P.InsideGain * S.FocusStrength
        : FMath::Max(0.f, 1.f - P.OutsideGain * S.FocusStrength * (1.f + S.CognitiveLoad));
    const float Effective = RawSalience * Gain;

    const int32 Band = S.Arousal < 0.33f ? 0 : (S.Arousal < 0.66f ? 1 : 2);
    if (Effective >= P.OrientThreshold[Band]) return EReflexBand::Orient;
    if (Effective >= P.NoticeThreshold)       return EReflexBand::Notice;
    return EReflexBand::None;
}

// Reflex output: body commands layered on top of the current behaviour, plus an HFSM event bit.
void ApplyReflex(FAgentIdx A, EReflexBand Band, const FSoundPercept& P, FPerceptionCtx& Ctx)
{
    switch (Band)
    {
    case EReflexBand::Startle:
        Ctx.Cmds.Push(Ctx.Entity(A), EAICommand::Gesture, 0, Ctx.NextSeq(A), FGestureCmd{ EGesture::Flinch });
        Ctx.Cmds.Push(Ctx.Entity(A), EAICommand::SetStance, 0, Ctx.NextSeq(A), FStanceCmd{ EStance::Crouch });
        [[fallthrough]];
    case EReflexBand::Orient:
        Ctx.Cmds.Push(Ctx.Entity(A), EAICommand::SetLookIntent, 0, Ctx.NextSeq(A),
                      FLookCmd{ ELookMode::Reflex, P.ApparentWorldPos });
        Ctx.Hfsm.RaiseEvent(A, Band == EReflexBand::Startle ? EAIEvent::Startled : EAIEvent::Oriented);
        break;
    default: break;
    }
}
```

---

## 10. VisPair, ray scheduler, foliage march

Design: [../02-perception/vision-candidates-and-rays.md](../02-perception/vision-candidates-and-rays.md), [../02-perception/vision-foliage-density.md](../02-perception/vision-foliage-density.md)

```cpp
// AIPerception/Public/Vision/AIVisPair.h
enum class EVisStage : uint8 { None, Glimpse, Noticed, Identified, Recognized };

struct FVisPair
{
    FAIEntity  Target;
    EVisStage  Stage = EVisStage::None;
    float      Accum = 0.f;
    float      Visibility = 0.f;          // weighted body visibility V
    float      PointT[8] = {};            // transmittance per body point
    FTickIndex PointTestTick[8] = {};
    FTickIndex LastSeenTick = 0;
    FVector3f  LastSeenPos;
    float      AngularSize = 0.f;
    float      TimeInStage = 0.f;
    uint8      NextPoint = 0;             // round-robin cursor
    bool       bEngaged = false;          // fairness floor: always refreshed
};

static constexpr float BodyWeights[8] = { 0.15f, 0.30f, 0.15f, 0.10f, 0.10f, 0.07f, 0.07f, 0.06f };

inline float ComputeVisibility(const FVisPair& P, FTickIndex Now)
{
    float V = 0.f;
    for (int32 i = 0; i < 8; ++i)
    {
        const float Age = float(Now - P.PointTestTick[i]) / 60.f;
        V += BodyWeights[i] * P.PointT[i] * FMath::Clamp(1.f - Age * 2.f, 0.f, 1.f);   // stale points fade
    }
    return V;
}
```

```cpp
// AIPerception/Private/Vision/RayScheduler.cpp
struct FRayJob { FAgentIdx Observer; uint16 PairIdx; uint8 Point; float Priority; };

void FRayScheduler::Schedule(FPerceptionWorld& W, FTickIndex Tick, int32 Budget, TArray<FRayJob>& Out)
{
    TArray<FRayJob> Wanted;
    for (FAgentIdx A : W.NearObservers)
    {
        TArray<FVisPair>& Pairs = W.Pairs[A.Value];
        for (int32 i = 0; i < Pairs.Num(); ++i)
        {
            FVisPair& P = Pairs[i];
            const float RateHz = P.bEngaged ? 30.f
                               : P.Stage >= EVisStage::Identified ? 12.f
                               : P.Stage >= EVisStage::Glimpse ? 7.f : 3.f;
            const uint32 Period = FMath::Max(1u, uint32(60.f / RateHz));
            if ((Tick + A.Value) % Period != 0) continue;                    // staggered refresh
            const int32 Points = P.bEngaged ? 2 : 1;
            for (int32 k = 0; k < Points; ++k)
            {
                const uint8 Pt = uint8((P.NextPoint + k) % 8);
                const float Pri = StageWeight(P.Stage) * W.ThreatOf(A, P.Target) * (0.2f + P.AngularSize * 50.f)
                                * (W.InFocusCone(A, P.Target) ? 1.5f : 1.f) * W.PlayerRelevance(A);
                Wanted.Add({ A, uint16(i), Pt, P.bEngaged ? TNumericLimits<float>::Max() : Pri });
            }
            P.NextPoint = uint8((P.NextPoint + Points) % 8);
        }
    }
    // Deterministic top-N by priority; tie-break by observer then pair.
    Algo::Sort(Wanted, [](const FRayJob& X, const FRayJob& Y)
    {
        if (X.Priority != Y.Priority) return X.Priority > Y.Priority;
        if (X.Observer.Value != Y.Observer.Value) return X.Observer.Value < Y.Observer.Value;
        return X.PairIdx < Y.PairIdx;
    });
    Out.Append(Wanted.GetData(), FMath::Min(Budget, Wanted.Num()));
    Stats.Deferred += FMath::Max(0, Wanted.Num() - Budget);
}
```

```cpp
// AIPerception/Private/Vision/FoliageMarch.cpp
// Transmittance T = exp(-Σ σ·dl) through analytic foliage volumes stored in a per-tile grid (DDA walk).
float FFoliageField::Transmittance(const FVector3f& From, const FVector3f& To) const
{
    const FVector3f D = To - From;
    const float Len = D.Size();
    if (Len < KINDA_SMALL_NUMBER) return 1.f;
    const FVector3f Dir = D / Len;

    float OpticalDepth = 0.f;
    FGridDDA Walk(Grid, From, Dir, Len);                 // 3D-DDA over 2 m cells
    TArray<uint32, TInlineAllocator<32>> Seen;           // dedupe instances across cells
    while (Walk.Step())
    {
        for (uint32 Inst : Grid.Cell(Walk.Cell()).Instances)
        {
            if (Seen.Contains(Inst)) continue;
            Seen.Add(Inst);
            const FFoliageVolume& V = Volumes[Inst];     // capsule/ellipsoid + sigma baked from leaf cards
            float T0, T1;
            if (V.Intersect(From, Dir, T0, T1))
            {
                const float Dl = FMath::Clamp(T1, 0.f, Len) - FMath::Clamp(T0, 0.f, Len);
                OpticalDepth += V.Sigma * FMath::Max(Dl, 0.f);
                if (OpticalDepth > 6.f) return 0.f;       // T < 0.25%: early out
            }
        }
    }
    OpticalDepth += Hazards.OpticalDepth(From, To);      // smoke, gas, fog share the same model
    return FMath::Exp(-OpticalDepth);
}

// Called when a ray batch ticket completes: combine solid (Box3D) + soft occlusion per body point.
void FVisionSystem::OnRaysComplete(TConstArrayView<FRayJob> Jobs, TConstArrayView<FRayResult> Results, FTickIndex Now)
{
    for (int32 i = 0; i < Jobs.Num(); ++i)
    {
        const FRayJob& J = Jobs[i];
        FVisPair& P = Pairs[J.Observer.Value][J.PairIdx];
        const FVector3f Eye = Snap->Near.EyePos[RowOf(J.Observer)];
        const FVector3f Pt  = BodyPointOf(P.Target, J.Point);
        P.PointT[J.Point] = Results[i].bHit ? 0.f : Foliage.Transmittance(Eye, Pt);
        P.PointTestTick[J.Point] = Now;
        P.Visibility = ComputeVisibility(P, Now);
    }
}
```

---

## 11. Detection accumulator

Design: [../02-perception/vision-detection-stages.md](../02-perception/vision-detection-stages.md)

```cpp
// AIPerception/Private/Vision/Detection.cpp
struct FDetectionInputs
{
    float AngularSize, Visibility, Contrast, MotionSpeed, FovZoneGain, AttentionGain,
          Arousal, Skill, Fatigue, EquipmentGain;
    bool  bPeripheral, bFamiliar;
};

static constexpr float StageUp[5]   = { 0.f, 0.15f, 0.35f, 0.70f, 0.90f };
static constexpr float StageDown[5] = { 0.f, 0.08f, 0.25f, 0.55f, 0.80f };   // hysteresis
static constexpr float MinStageTime = 0.4f;

// Returns true when the stage changed (a percept is queued into the cognitive delay buffer).
bool UpdateDetection(FVisPair& P, const FDetectionInputs& In, float Dt)
{
    const float MotionN = FMath::Min(In.MotionSpeed / 3.f, 1.f);
    const float Motion  = In.bPeripheral ? 1.f + 4.f * MotionN : 1.f + MotionN;   // periphery = motion detector
    const float Gain = In.AngularSize * 40.f * In.Visibility * In.Contrast * Motion
                     * In.FovZoneGain * In.AttentionGain * (0.6f + 0.4f * In.Arousal)
                     * In.Skill * (1.f - 0.5f * In.Fatigue) * In.EquipmentGain
                     * (In.bFamiliar ? 2.5f : 1.f);

    if (In.Visibility > 0.05f) P.Accum = FMath::Min(P.Accum + Gain * Dt, 1.2f);
    else
    {
        const float Decay = P.Stage >= EVisStage::Identified ? 0.05f : 0.25f;   // known targets decay slowly
        P.Accum = FMath::Max(0.f, P.Accum - Decay * Dt);
    }

    P.TimeInStage += Dt;
    const int32 S = int32(P.Stage);
    if (S < 4 && P.Accum >= StageUp[S + 1]) { P.Stage = EVisStage(S + 1); P.TimeInStage = 0.f; return true; }
    if (S > 0 && P.Accum < StageDown[S] && P.TimeInStage >= MinStageTime) { P.Stage = EVisStage(S - 1); P.TimeInStage = 0.f; return true; }
    return false;
}
```

`Recognized` additionally requires the recognition distance for the target's outfit, which is what makes neutral/wary encounters at range possible.

---

## 12. Tracks and the navmesh particle filter

Design: [../03-memory-beliefs/tracks.md](../03-memory-beliefs/tracks.md), [../03-memory-beliefs/navmesh-particle-filter.md](../03-memory-beliefs/navmesh-particle-filter.md)

```cpp
// AIBeliefs/Public/Tracks/AITrack.h
enum class ETrackState : uint8 { Visible, Recent, Lost, Stale };

struct FBeliefParticle { uint32 Poly; FVector3f Pos; FVector3f Heading; float Weight; };

struct FTrack
{
    uint16      Id;
    ETrackState State;
    uint8       Kind;                 // Unknown, Human, Mutant, Vehicle, Area (swarm)
    FAIEntity   BelievedIdentity;     // only if recognized; may be wrong
    uint8       FactionGuess, FactionConfidence;
    FVector3f   Mean, Velocity;
    float       Sigma;
    float       Confidence, Threat;
    FSimTime    LastSeen, LastHeard, LastUpdate;
    uint16      Flags;                // AttackedMe, Wounded, Reloading, Fleeing, Pushing...
    uint16      ParticleBegin, ParticleCount;
    FProvenance Sources;              // original observer + tick + modality (anti echo chamber)
};
```

```cpp
// AIBeliefs/Private/Particles/NavParticleFilter.cpp
void FNavParticleFilter::Predict(FTrack& T, TArrayView<FBeliefParticle> Ps, float Dt, const FMotionPrior& Prior, FAIRng& Rng)
{
    const float Speed = Prior.SpeedFor(T);                       // slower if wounded, faster if fleeing
    for (FBeliefParticle& P : Ps)
    {
        // Continue heading, blended with behaviour prior (cover, away, flank arcs from player profile...).
        FVector3f Want = (P.Heading * Prior.Inertia + Prior.Bias(P.Pos, T) * (1.f - Prior.Inertia)).GetSafeNormal();
        Want = RotateYaw(Want, Rng.Gauss() * Prior.TurnNoiseRad);
        const float Step = Speed * Dt * (0.5f + Rng.Uniform());
        P.Pos = Nav.MoveAlongSurface(P.Poly, P.Pos, Want * Step, P.Poly);   // stays on walkable space
        P.Heading = Want;
    }
    T.Sigma = Spread(Ps);
}

void FNavParticleFilter::UpdateSound(TArrayView<FBeliefParticle> Ps, const FSoundPercept& S, const FVector3f& ListenerPos)
{
    for (FBeliefParticle& P : Ps)
    {
        const FVector3f To = P.Pos - ListenerPos;
        const float DAz  = FMath::FindDeltaAngleRadians(S.Azimuth, FMath::Atan2(To.Y, To.X));
        const float LogD = FMath::Loge(FMath::Max(To.Size2D(), 1.f)) - FMath::Loge(S.DistEstimate);
        P.Weight *= FMath::Exp(-0.5f * FMath::Square(DAz / S.AzimuthSigma))
                  * FMath::Exp(-0.5f * FMath::Square(LogD / S.DistLogSigma)) + 1e-4f;
    }
}

// Negative evidence: "we are looking there and nobody is there".
void FNavParticleFilter::ApplyViewshed(TArrayView<FBeliefParticle> Ps, const FSquadViewshed& V)
{
    for (FBeliefParticle& P : Ps)
        P.Weight *= 1.f - 0.95f * V.ObservedFraction(P.Pos);     // includes foliage concealment
}

bool FNavParticleFilter::Normalize(FTrack& T, TArrayView<FBeliefParticle> Ps, FSimTime Now, FAIRng& Rng)
{
    float Sum = 0.f; for (const FBeliefParticle& P : Ps) Sum += P.Weight;
    if (Sum < CollapseThreshold) { Reinject(T, Ps, Now, Rng); return false; }
    float SumSq = 0.f;
    for (FBeliefParticle& P : Ps) { P.Weight /= Sum; SumSq += P.Weight * P.Weight; }
    if (1.f / SumSq < Ps.Num() * 0.5f) SystematicResample(Ps, Rng);   // low effective sample size
    return true;
}

// "He must have gone somewhere we didn't consider": widen instead of staying falsely certain.
void FNavParticleFilter::Reinject(FTrack& T, TArrayView<FBeliefParticle> Ps, FSimTime Now, FAIRng& Rng)
{
    const float Radius = FMath::Max(T.Sigma * 2.f, float(Now - T.LastSeen) * MaxSpeedFor(T));
    for (FBeliefParticle& P : Ps)
    {
        P.Pos = Nav.RandomReachablePoint(T.Mean, Radius, Rng, P.Poly);
        P.Heading = RandomUnit2D(Rng);
        P.Weight = 1.f / Ps.Num();
    }
    T.Confidence *= 0.7f;
}
```

`ClusterModes(Ps, 4)` turns particles into at most four weighted modes: the `ThreatHypotheses` context for TQS, and the source of expected reappearance points.

---

## 13. Utility evaluation

Design: [../04-decision/utility/utility-ai.md](../04-decision/utility/utility-ai.md)

```cpp
// AIDecision/Public/Utility/AIUtilityCooked.h
struct FUtilityConsiderationCooked { uint32 InputCode; float InMin, InMax; uint16 Lut; uint16 DebugName; };

struct FUtilityOptionCooked
{
    uint16 OptionId;          // → HFSM child state / HTN method / job type / A-Life goal
    uint8  Bucket;
    float  Weight, UpperBound, InertiaBonus, MinDuration, Cooldown;
    uint32 EnterCode;         // 0 = none; hard constraints live here, never in weights
    uint16 FirstCons, NumCons;
    uint16 TargetGenerator;   // 0 = none
    uint16 FirstTargetCons, NumTargetCons;
};

struct FUtilityProfileCooked
{
    TArray<FUtilityOptionCooked> Options;       // sorted: bucket desc, UpperBound desc
    TArray<FUtilityConsiderationCooked> Cons;
    TArray<float> BucketThreshold;
    float SwitchMargin;
    uint8 SelectMode;                           // 0 Best, 1 WeightedRandomTopN
    TArray<uint8> Bytecode;
    TArray<FCurveLut64> Luts;
};

struct FUtilityChoice { uint16 OptionId = 0xFFFF; FTargetRef Target; float Score = 0.f; uint8 Bucket = 0; };
```

```cpp
// AIDecision/Private/Utility/UtilityEval.cpp
static float Compensate(float Raw, int32 N)
{
    if (N <= 1) return Raw;
    const float Mod = 1.f - 1.f / float(N);
    return Raw + (1.f - Raw) * Mod * Raw;
}

FUtilityChoice FUtilityEvaluator::Evaluate(const FUtilityProfileCooked& P, FDecisionCtx& C, const FUtilityChoice& Current)
{
    int32 OptIdx = 0;
    for (int32 Bucket = P.BucketThreshold.Num() - 1; Bucket >= 0; --Bucket)
    {
        FUtilityChoice Best;
        C.Candidates.Reset();
        for (; OptIdx < P.Options.Num() && P.Options[OptIdx].Bucket == Bucket; ++OptIdx)
        {
            const FUtilityOptionCooked& O = P.Options[OptIdx];
            const float MaxPossible = O.UpperBound * (Current.OptionId == O.OptionId ? 1.f + O.InertiaBonus : 1.f);
            if (MaxPossible < Best.Score) { OptIdx = EndOfBucket(P, Bucket); break; }   // pruning: can't win
            if (C.OnCooldown(O.OptionId)) continue;
            if (O.EnterCode && !FAIConditionVM::EvalBool(&P.Bytecode[O.EnterCode], C.Vm))
            { AI_TRACE(C, Focused, UtilityRejected, O.OptionId); continue; }

            auto ScoreOne = [&](const FTargetRef& T)
            {
                float Raw = 1.f;
                const int32 N = O.NumCons + (T.IsValid() ? O.NumTargetCons : 0);
                for (int32 k = 0; k < O.NumCons && Raw > 0.f; ++k)
                    Raw *= EvalCons(P, P.Cons[O.FirstCons + k], C, T);
                for (int32 k = 0; T.IsValid() && k < O.NumTargetCons && Raw > 0.f; ++k)
                    Raw *= EvalCons(P, P.Cons[O.FirstTargetCons + k], C, T);
                float S = Compensate(Raw, N) * O.Weight * C.PersonalityMul(O.OptionId) * C.Jitter(O.OptionId);
                if (Current.OptionId == O.OptionId && Current.Target == T) S *= 1.f + O.InertiaBonus;
                AI_TRACE(C, Focused, UtilityScore, O.OptionId, T, S);
                if (S > Best.Score) Best = { O.OptionId, T, S, uint8(Bucket) };
                C.Candidates.Add({ O.OptionId, T, S });
            };

            if (O.TargetGenerator) { for (const FTargetRef& T : C.Targets(O.TargetGenerator)) ScoreOne(T); }
            else { ScoreOne({}); }
        }
        if (Best.Score >= P.BucketThreshold[Bucket])
        {
            const FUtilityChoice Pick = P.SelectMode == 1 ? WeightedRandomTopN(C.Candidates, Best.Score, 0.9f, C.Rng) : Best;
            return ApplySwitchRules(Pick, Current, P.SwitchMargin, C);       // margin + min duration
        }
    }
    return IdleFallback(P);
}

float FUtilityEvaluator::EvalCons(const FUtilityProfileCooked& P, const FUtilityConsiderationCooked& K,
                                  FDecisionCtx& C, const FTargetRef& T)
{
    C.Vm.Target = T;
    const float X = FAIConditionVM::Eval(&P.Bytecode[K.InputCode], C.Vm);
    const float N = FMath::Clamp((X - K.InMin) / (K.InMax - K.InMin), 0.f, 1.f);
    const float V = P.Luts[K.Lut].Sample(N);
    AI_TRACE(C, Full, UtilityConsideration, K.DebugName, X, N, V);   // raw → normalized → curve
    return V;
}
```

---

## 14. HFSM runtime and verbs

Design: [../04-decision/hfsm/hfsm-runtime.md](../04-decision/hfsm/hfsm-runtime.md), [../04-decision/hfsm/verbs.md](../04-decision/hfsm/verbs.md)

```cpp
// AIDecision/Public/Hfsm/AIHfsmProgram.h
struct FHfsmState      { uint16 Parent, FirstChild, NumChildren, FirstTask, NumTasks, FirstTransition, NumTransitions;
                         uint16 UtilityProfile; uint32 EnterCode; uint8 Selection, Completion; uint16 Depth; uint32 MemOffset; };
struct FHfsmTransition { uint8 Trigger, Priority; uint32 EventMask, CondCode; uint16 Target, CooldownTicks; };
struct FHfsmTask       { uint16 VerbId, ParamSize; uint32 ParamOffset, MemOffset; };

struct FHfsmProgram
{
    uint32 VerbRegistryHash, BlackboardHash, AgentMemorySize;
    TArray<FHfsmState> States; TArray<FHfsmTransition> Transitions; TArray<FHfsmTask> Tasks;
    TArray<uint8> Params, Bytecode;
    TArray<FHfsmDebugEntry> Debug;        // state index → editor GUID + name (dev, mods)
};

// Verbs: the only native behaviour code.
enum class EVerbStatus : uint8 { Running, Succeeded, Failed };
enum class EExitReason : uint8 { Completed, Transition, Interrupted, Demoted };

struct FVerbCtx;
struct FVerbVTable
{
    const TCHAR* Name;
    uint16 MemSize, MemAlign;
    FParamLayout Layout;
    void        (*Enter)(FVerbCtx&, const void* P, void* M);
    EVerbStatus (*Tick) (FVerbCtx&, const void* P, void* M);
    void        (*Exit) (FVerbCtx&, const void* P, void* M, EExitReason);
};

class FVerbRegistry
{
public:
    static FVerbRegistry& Get() { static FVerbRegistry R; return R; }
    uint16 Register(const FVerbVTable& V) { Verbs.Add(V); return uint16(Verbs.Num() - 1); }
    const FVerbVTable& operator[](uint16 Id) const { return Verbs[Id]; }
    uint32 Hash() const;            // names + param layouts: cooked programs and mods must match
private:
    TArray<FVerbVTable> Verbs;
};

struct FVerbAutoReg { explicit FVerbAutoReg(const FVerbVTable& V) { FVerbRegistry::Get().Register(V); } };

#define AI_VERB(Name, ParamsT, MemT) \
    static FVerbAutoReg GVerbReg_##Name({ TEXT(#Name), uint16(sizeof(MemT)), uint16(alignof(MemT)), \
        ParamsT::StaticLayout(), &Name##_Enter, &Name##_Tick, &Name##_Exit })
```

```cpp
// AIDecision/Public/Hfsm/AIVerbCtx.h
struct FTicketWait { FAITicket Ticket; };

struct FVerbCtx
{
    FAgentIdx Agent;
    FAIEntity Entity;
    float Dt;
    FTickIndex Tick;
    const FWorldSnapshot& Snap;
    uint32 SnapRow;
    uint8* Blackboard;
    FAIPorts& Ports;
    FAITicketPool& Tickets;
    FAICommandBuffer& Cmds;
    FReservationTable& Reservations;
    FAITrace& Trace;
    FTicketWait* Wait;                 // set to sleep the agent until the ticket is ready
    uint32* SeqCounter;

    template<class T> T Read(const FAIParamCooked<T>& P) const;
    void   WaitOn(FAITicket T) { Wait->Ticket = T; }
    uint32 NextSeq() { return ++*SeqCounter; }
    FVector3f MyPos() const   { return Snap.Near.Pos[SnapRow]; }
    float     MySpeed() const { return Snap.Near.Vel[SnapRow].Size(); }
    FVMContext& Vm();
};
```

### Example verb: MoveToTacticalPoint

```cpp
// AIDecision/Private/Verbs/Verb_MoveToTacticalPoint.cpp
struct FMoveTP_Params
{
    uint16 QueryId; uint8 Gait, Stance, CostProfile, ArrivePose;
    FAIParamCooked<float> AcceptRadius;
    static FParamLayout StaticLayout();
};

struct FMoveTP_Mem
{
    enum class EPhase : uint8 { Query, Path, Moving } Phase;
    FAITicket Ticket;
    FVector3f Goal;
    FReservation Res;
    float StuckTime;
    uint32 IntentId;
};

static void MoveToTacticalPoint_Enter(FVerbCtx& C, const void* P_, void* M_)
{
    const auto& P = *static_cast<const FMoveTP_Params*>(P_);
    auto& M = *static_cast<FMoveTP_Mem*>(M_);
    M = {};
    M.Ticket = C.Ports.Tactical->Submit(C.Agent, P.QueryId, C.Blackboard, /*priority*/ 1);
    M.Phase = FMoveTP_Mem::EPhase::Query;
    C.WaitOn(M.Ticket);
}

static EVerbStatus MoveToTacticalPoint_Tick(FVerbCtx& C, const void* P_, void* M_)
{
    const auto& P = *static_cast<const FMoveTP_Params*>(P_);
    auto& M = *static_cast<FMoveTP_Mem*>(M_);
    switch (M.Phase)
    {
    case FMoveTP_Mem::EPhase::Query:
    {
        if (!C.Tickets.IsReady(M.Ticket)) return EVerbStatus::Running;
        for (const FTqsResult& R : C.Tickets.Results<FTqsResult>(M.Ticket))
        {
            if (C.Reservations.TryClaim(R.PointId, C.Agent, C.Tick, /*lease*/ 120, M.Res)) { M.Goal = R.Pos; break; }
        }
        C.Tickets.Release(M.Ticket); M.Ticket = {};
        if (!M.Res.IsValid()) { AI_TRACE(C, Summary, VerbFailed, TEXT("no reservable point")); return EVerbStatus::Failed; }

        M.Ticket = C.Ports.Nav->FindPath({ C.Entity, C.MyPos(), M.Goal, /*Human*/ 0, P.CostProfile, 0 });
        M.Phase = FMoveTP_Mem::EPhase::Path;
        C.WaitOn(M.Ticket);
        return EVerbStatus::Running;
    }
    case FMoveTP_Mem::EPhase::Path:
    {
        if (!C.Tickets.IsReady(M.Ticket)) return EVerbStatus::Running;
        const FPathResult Path = C.Tickets.Results<FPathResult>(M.Ticket)[0];
        C.Tickets.Release(M.Ticket); M.Ticket = {};
        if (!Path.bFound) return EVerbStatus::Failed;
        M.IntentId = C.NextSeq();
        C.Cmds.Push(C.Entity, EAICommand::SetMoveIntent, M.IntentId, M.IntentId,
                    FMoveIntentCmd{ Path.PathHandle, P.Gait, P.Stance, P.ArrivePose });
        M.Phase = FMoveTP_Mem::EPhase::Moving;
        return EVerbStatus::Running;
    }
    case FMoveTP_Mem::EPhase::Moving:
    {
        C.Reservations.Renew(M.Res, C.Tick, 120);
        const uint16 Flags = C.Snap.Near.Flags[C.SnapRow];
        const bool bMine = C.Snap.Near.LastIntentId[C.SnapRow] == M.IntentId;   // completion matching
        if (bMine && (Flags & SnapFlag_Arrived))     return EVerbStatus::Succeeded;
        if (bMine && (Flags & SnapFlag_PathBlocked)) return EVerbStatus::Failed;
        M.StuckTime = C.MySpeed() < 0.2f ? M.StuckTime + C.Dt : 0.f;
        return M.StuckTime > 2.f ? EVerbStatus::Failed : EVerbStatus::Running;
    }
    }
    return EVerbStatus::Failed;
}

static void MoveToTacticalPoint_Exit(FVerbCtx& C, const void*, void* M_, EExitReason Reason)
{
    auto& M = *static_cast<FMoveTP_Mem*>(M_);
    C.Tickets.Release(M.Ticket);              // a late result is dropped by the generation check
    C.Reservations.Release(M.Res);
    if (Reason != EExitReason::Completed)
        C.Cmds.Push(C.Entity, EAICommand::StopMove, M.IntentId, C.NextSeq(), FEmptyCmd{});
}

AI_VERB(MoveToTacticalPoint, FMoveTP_Params, FMoveTP_Mem);
```

### Tick loop

```cpp
// AIDecision/Private/Hfsm/HfsmRuntime.cpp
void FHfsmRuntime::TickGroup(const FHfsmProgram& Prog, TArrayView<const FAgentIdx> Agents, FTickEnv& Env)
{
    for (FAgentIdx A : Agents)
    {
        FHfsmAgent& S = Agent(A);
        FVerbCtx C = Env.MakeCtx(A, S);

        // Sleeping on a ticket with no events: near-zero cost.
        if (S.Wait.Ticket.IsValid() && !Env.Tickets.IsReady(S.Wait.Ticket) && S.PendingEvents == 0) continue;
        S.Wait = {};

        // 1) Highest-priority transition along the active path; ties → shallower state wins.
        const FHfsmTransition* Best = nullptr; int32 BestDepth = 0;
        for (int32 d = 0; d < S.Depth; ++d)
        {
            const FHfsmState& St = Prog.States[S.Path[d]];
            for (int32 t = 0; t < St.NumTransitions; ++t)
            {
                const FHfsmTransition& T = Prog.Transitions[St.FirstTransition + t];
                if (!TriggerMatches(T, S, d) || S.OnCooldown(T, Env.Tick)) continue;
                if (T.CondCode && !FAIConditionVM::EvalBool(&Prog.Bytecode[T.CondCode], C.Vm())) continue;
                if (!Best || T.Priority > Best->Priority) { Best = &T; BestDepth = d; }
            }
        }
        S.PendingEvents = 0; S.Completion = 0;

        // 2) Exit to the common ancestor (leaf → up), enter the target (root → down, with selection).
        if (Best)
        {
            const uint16 Target = ResolveTarget(Prog, *Best, S, BestDepth);
            const int32 Common = CommonAncestorDepth(Prog, S, Target);
            ExitTo(Prog, S, C, Common, EExitReason::Transition);
            EnterAndSelect(Prog, S, C, Target);           // utility parent → FUtilityEvaluator picks a child
            S.StartCooldown(*Best, Env.Tick);
            AI_TRACE(C, Summary, Transition, uint16(Best - Prog.Transitions.GetData()), Target);
        }

        // 3) Tick tasks on every active state, parent first.
        for (int32 d = 0; d < S.Depth; ++d)
        {
            const FHfsmState& St = Prog.States[S.Path[d]];
            bool bAll = St.NumTasks > 0, bAny = false, bFail = false;
            for (int32 t = 0; t < St.NumTasks; ++t)
            {
                if (S.TaskDone(d, t)) { bAny = true; continue; }
                const FHfsmTask& Tk = Prog.Tasks[St.FirstTask + t];
                const EVerbStatus R = FVerbRegistry::Get()[Tk.VerbId].Tick(C, &Prog.Params[Tk.ParamOffset], S.Mem(St, Tk));
                if (R == EVerbStatus::Running) { bAll = false; continue; }
                S.MarkTaskDone(d, t); bAny = true; bFail |= R == EVerbStatus::Failed;
            }
            if (bFail) S.Completion |= FailedBit(d);
            else if (St.Completion == 1 ? bAll : bAny) S.Completion |= SucceededBit(d);
        }
    }
}
```

---

## 15. StateTree cooker (editor)

Design: [../04-decision/hfsm/statetree-authoring.md](../04-decision/hfsm/statetree-authoring.md), [../14-tools/cooker-and-binary-formats.md](../14-tools/cooker-and-binary-formats.md)

Designers author in the stock StateTree editor with a restricted schema. The cooker reads editor data and emits `FHfsmProgram`. **StateTree editor internals change between engine versions**: keep this file small and covered by reference-asset tests.

```cpp
// AIEditor/Public/StateTree/AIHfsmSchema.h
UCLASS()
class UAIHfsmSchema : public UStateTreeSchema
{
    GENERATED_BODY()
public:
    virtual bool IsStructAllowed(const UScriptStruct* S) const override
    {
        return S->IsChildOf(FAITaskDesc::StaticStruct())
            || S->IsChildOf(FAIConditionDesc::StaticStruct())
            || S->IsChildOf(FAIConsiderationDesc::StaticStruct());
    }
    virtual bool IsClassAllowed(const UClass*) const override { return false; }        // no Blueprint tasks
    virtual bool IsExternalItemAllowed(const UStruct&) const override { return false; }

    UPROPERTY(EditAnywhere) TObjectPtr<UAIBlackboardLayout> Blackboard;
};

// Task descriptors carry parameters only; the verb is native code.
USTRUCT(meta = (Hidden))
struct FAITaskDesc : public FStateTreeTaskCommonBase
{
    GENERATED_BODY()
    virtual FName GetVerb() const PURE_VIRTUAL(FAITaskDesc::GetVerb, return NAME_None;);
};

USTRUCT(meta = (DisplayName = "Move To Tactical Point"))
struct FAITask_MoveToTacticalPoint : public FAITaskDesc
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere) TObjectPtr<UAITacticalQuery> Query;
    UPROPERTY(EditAnywhere) EAIGait Gait = EAIGait::Run;
    UPROPERTY(EditAnywhere) EAIStance Stance = EAIStance::Crouch;
    UPROPERTY(EditAnywhere) EAIPathCostProfile CostProfile = EAIPathCostProfile::MinExposure;
    UPROPERTY(EditAnywhere) FAIParamFloat AcceptRadius;
    virtual FName GetVerb() const override { return TEXT("MoveToTacticalPoint"); }
};
```

```cpp
// AIEditor/Private/StateTree/HfsmCooker.cpp
bool FHfsmCooker::Cook(const UStateTree& Tree, FHfsmProgram& Out, FCookLog& Log)
{
    const UStateTreeEditorData* Ed = CastChecked<UStateTreeEditorData>(Tree.EditorData);
    const UAIHfsmSchema* Schema = CastChecked<UAIHfsmSchema>(Ed->Schema);
    Layout = CookLayout(*Schema->Blackboard, Log);

    // 1) Flatten: BFS per parent so children are contiguous.
    TArray<const UStateTreeState*> Order;
    TMap<FGuid, uint16> Index;
    FlattenBFS(Ed->SubTrees, Order, Index);

    // 2) States + tasks + enter conditions + considerations.
    TArray<uint32> LocalMem; LocalMem.SetNumZeroed(Order.Num());
    for (int32 i = 0; i < Order.Num(); ++i)
    {
        const UStateTreeState& S = *Order[i];
        FHfsmState& D = Out.States.AddDefaulted_GetRef();
        D.Parent = S.Parent ? Index[S.Parent->ID] : 0xFFFF;
        D.Selection = MapSelection(S.SelectionBehavior);
        D.EnterCode = CompileConditions(S.EnterConditions, Out.Bytecode, Log);
        D.FirstTask = uint16(Out.Tasks.Num());
        for (const FStateTreeEditorNode& N : S.Tasks)
            if (!EmitTask(N, Out, LocalMem[i], Log)) return false;
        D.NumTasks = uint16(Out.Tasks.Num() - D.FirstTask);
        Out.Debug.Add({ S.ID, Out.AddDebugName(S.Name) });
    }
    FixupChildren(Out);

    // 3) Transitions (targets known now).
    for (int32 i = 0; i < Order.Num(); ++i)
    {
        Out.States[i].FirstTransition = uint16(Out.Transitions.Num());
        for (const FStateTreeTransition& T : Order[i]->Transitions) EmitTransition(T, Index, Out, Log);
        Out.States[i].NumTransitions = uint16(Out.Transitions.Num() - Out.States[i].FirstTransition);
    }

    // 4) Memory: a child starts after its parent; siblings overlap (only one path active).
    AssignMemoryOffsets(Out, LocalMem);
    Out.AgentMemorySize = MaxPathMemory(Out);
    Out.VerbRegistryHash = FVerbRegistry::Get().Hash();
    Out.BlackboardHash = Layout.LayoutHash;

    return Validate(Out, Log);     // unreachable states, uncooled cycles, empty leaves, memory budget
}

bool FHfsmCooker::EmitTask(const FStateTreeEditorNode& N, FHfsmProgram& Out, uint32& Mem, FCookLog& Log)
{
    const FAITaskDesc* Desc = N.Node.GetPtr<FAITaskDesc>();
    const FVerbInfo* Verb = Verbs.Find(Desc->GetVerb());
    if (!Verb) { Log.Error(N.ID, TEXT("Unknown verb %s"), *Desc->GetVerb().ToString()); return false; }

    FParamWriter W(Out.Params, Verb->Layout);
    for (const FVerbParamField& F : Verb->Layout.Fields)
    {
        const FProperty* Prop = N.Node.GetScriptStruct()->FindPropertyByName(F.Name);
        if (!Prop) { Log.Error(N.ID, TEXT("Missing param %s"), *F.Name.ToString()); return false; }
        const void* Src = Prop->ContainerPtrToValuePtr<void>(N.Node.GetMemory());
        if (!WriteField(W, F, Prop, Src, Layout, Log)) return false;     // FAIParam* → {source, offset|literal}
    }
    FHfsmTask& T = Out.Tasks.AddDefaulted_GetRef();
    T.VerbId = Verb->Id; T.ParamOffset = W.Begin(); T.ParamSize = uint16(W.Size());
    T.MemOffset = Align(Mem, Verb->MemAlign);
    Mem = T.MemOffset + Verb->MemSize;
    return true;
}
```

---

## 16. Squad HTN planner

Design: [../04-decision/htn/squad-htn.md](../04-decision/htn/squad-htn.md)

```cpp
// AIDecision/Public/Htn/AIHtnCooked.h
struct FSquadWorldState
{
    uint64 Flags;               // EnemyKnown, EnemyInBuilding, FlankRouteExists, HaveSmoke, MemberDown...
    float  Values[32];          // Outnumber, Morale, ThreatDistance, FireSuperiority...
};

struct FHtnCompound  { uint16 FirstMethod, NumMethods; };
struct FHtnMethod    { uint32 PreCode; uint16 FirstSubtask, NumSubtasks; uint16 FirstCons, NumCons;
                       uint16 MinDurationTicks, CooldownTicks; uint8 Priority; };
struct FHtnSubtask   { uint8 bCompound; uint16 Index; };
struct FHtnPrimitive { uint16 OperatorId; uint32 ParamOffset; uint32 PreCode, EffectCode, InvariantCode; };

struct FHtnDomain
{
    TArray<FHtnCompound> Compounds; TArray<FHtnMethod> Methods;
    TArray<FHtnSubtask> Subtasks;   TArray<FHtnPrimitive> Primitives;
    TArray<uint8> Bytecode, Params;
    uint16 Root; uint16 DecompositionBudget = 256; uint8 MaxDepth = 16;
};

struct FHtnPlan
{
    TArray<uint16, TInlineAllocator<32>> Steps;          // primitive indices
    TArray<uint8,  TInlineAllocator<16>> MethodTrace;    // method index chosen at each compound
    bool bValid = false;
};
```

```cpp
// AIDecision/Private/Htn/HtnPlanner.cpp
// Iterative DFS with backtracking; copy-on-push world state; returns plan + method trace.
FHtnPlan FHtnPlanner::Plan(const FHtnDomain& D, const FSquadWorldState& Start, FHtnCtx& C)
{
    struct FFrame
    {
        FSquadWorldState WS;
        TArray<FHtnSubtask, TInlineAllocator<32>> Agenda;   // remaining tasks (front = next)
        int32 PlanLen, TraceLen;
        uint16 Compound; uint8 NextMethod;
    };

    FHtnPlan Plan;
    TArray<FFrame, TInlineAllocator<16>> Stack;
    FSquadWorldState WS = Start;
    TArray<FHtnSubtask, TInlineAllocator<32>> Agenda = { { 1, D.Root } };
    int32 Steps = 0;

    while (Agenda.Num() > 0)
    {
        if (++Steps > D.DecompositionBudget || Stack.Num() > D.MaxDepth) { C.Trace.HtnBudget(Steps); break; }
        const FHtnSubtask Task = Agenda[0]; Agenda.RemoveAt(0);

        if (!Task.bCompound)
        {
            const FHtnPrimitive& P = D.Primitives[Task.Index];
            if (P.PreCode && !EvalWS(D, P.PreCode, WS, C)) { if (!Backtrack(Stack, WS, Agenda, Plan, D, C)) break; continue; }
            ApplyEffects(D, P.EffectCode, WS);
            Plan.Steps.Add(Task.Index);
            continue;
        }

        // Compound: choose among valid methods (priority order, utility among equal priority).
        FFrame F{ WS, Agenda, Plan.Steps.Num(), Plan.MethodTrace.Num(), Task.Index, 0 };
        if (!TryNextMethod(D, F, WS, Agenda, Plan, C)) { if (!Backtrack(Stack, WS, Agenda, Plan, D, C)) break; continue; }
        Stack.Add(MoveTemp(F));
    }
    Plan.bValid = Agenda.Num() == 0 && Steps <= D.DecompositionBudget;
    return Plan;
}

bool FHtnPlanner::TryNextMethod(const FHtnDomain& D, FFrame& F, FSquadWorldState& WS,
                                TArray<FHtnSubtask, TInlineAllocator<32>>& Agenda, FHtnPlan& Plan, FHtnCtx& C)
{
    const FHtnCompound& Cp = D.Compounds[F.Compound];
    TArray<TPair<float, uint8>, TInlineAllocator<8>> Ranked;
    for (uint8 m = 0; m < Cp.NumMethods; ++m)
    {
        const FHtnMethod& M = D.Methods[Cp.FirstMethod + m];
        if (C.MethodOnCooldown(Cp.FirstMethod + m)) continue;
        if (M.PreCode && !EvalWS(D, M.PreCode, F.WS, C)) { C.Trace.MethodRejected(Cp.FirstMethod + m); continue; }
        const float Score = M.Priority * 10.f + MethodUtility(D, M, F.WS, C);    // doctrine-weighted
        Ranked.Add({ Score, m });
    }
    Ranked.Sort([](const auto& A, const auto& B) { return A.Key > B.Key; });
    if (F.NextMethod >= Ranked.Num()) return false;

    const uint8 m = Ranked[F.NextMethod++].Value;
    const FHtnMethod& M = D.Methods[Cp.FirstMethod + m];
    Plan.MethodTrace.Add(m);
    WS = F.WS;
    for (int32 k = M.NumSubtasks - 1; k >= 0; --k) Agenda.Insert(D.Subtasks[M.FirstSubtask + k], 0);
    return true;
}

// Commitment: switch only if the new plan's method trace is lexicographically higher priority,
// or the current plan became invalid (invariant broken / step failed).
bool ShouldReplace(const FHtnPlan& Current, const FHtnPlan& Candidate, bool bCurrentValid)
{
    if (!bCurrentValid) return Candidate.bValid;
    for (int32 i = 0; i < FMath::Min(Current.MethodTrace.Num(), Candidate.MethodTrace.Num()); ++i)
        if (Candidate.MethodTrace[i] != Current.MethodTrace[i]) return Candidate.MethodTrace[i] < Current.MethodTrace[i];
    return false;
}
```

### Example operator: PostJob

```cpp
// AIDecision/Private/Htn/Operators/Op_PostJob.cpp
struct FOpPostJobParams { uint16 JobType; uint8 Element, MaxClaimants; uint16 TargetKey; float TimeoutSec; };

EOpStatus Op_PostJob_Start(FSquadOpCtx& C, const FOpPostJobParams& P, FOpMem& M)
{
    const FJobTarget Target = C.SquadBlackboard.ReadTarget(P.TargetKey);
    M.JobId = C.JobBoard.Post({ P.JobType, C.Squad, P.Element, Target, P.MaxClaimants, C.Now + P.TimeoutSec });
    return EOpStatus::Succeeded;          // non-blocking: orders are issued, WaitUntil operators sync
}

EOpStatus Op_WaitUntil_Update(FSquadOpCtx& C, const FOpWaitParams& P, FOpMem& M)
{
    if (EvalWS(C.Domain, P.CondCode, C.WorldState, C.Htn)) return EOpStatus::Succeeded;
    return C.Now - M.StartTime > P.TimeoutSec ? EOpStatus::Failed : EOpStatus::Running;
}
```

---

## 17. Job board allocator

Design: [../05-squads-factions/job-board-and-claims.md](../05-squads-factions/job-board-and-claims.md)

One single-writer allocator per squad (or POI for daily-life duties). Members **bid** with utility; the allocator assigns greedily with lease-based claims. The same code serves combat jobs and duty rosters.

```cpp
// AIDecision/Public/Jobs/AIJobBoard.h
struct FJob
{
    uint32 Id; uint16 Type; FSquadIdx Squad; uint8 Element, MaxClaimants, Claimed;
    FJobTarget Target; FSimTime Deadline; uint8 Urgency;
    TArray<FAgentIdx, TInlineAllocator<4>> Claimants;
    TArray<FSimTime, TInlineAllocator<4>> LeaseUntil;
};

struct FJobBid { FAgentIdx Agent; uint32 JobId; float Score; };

class FJobBoard
{
public:
    uint32 Post(const FJobSpec& Spec);
    void   Cancel(uint32 JobId);
    void   Heartbeat(uint32 JobId, FAgentIdx Agent, FSimTime Until);    // claimant renews lease
    void   Refuse(uint32 JobId, FAgentIdx Agent);                       // morale: "I'm not doing that!"
    void   Allocate(TArrayView<FJobBid> Bids, FSimTime Now, TArray<FJobAssignment>& Out);
private:
    TSparseArray<FJob> Jobs;
    TMap<uint64, FSimTime> RefusedUntil;                                // (job, agent) → no rebid window
};
```

```cpp
// AIDecision/Private/Jobs/AIJobBoard.cpp
void FJobBoard::Allocate(TArrayView<FJobBid> Bids, FSimTime Now, TArray<FJobAssignment>& Out)
{
    // 1) Expire leases (dead/pinned claimants) → job goes back to the board.
    for (FJob& J : Jobs)
        for (int32 i = J.Claimants.Num() - 1; i >= 0; --i)
            if (J.LeaseUntil[i] < Now) { J.Claimants.RemoveAt(i); J.LeaseUntil.RemoveAt(i); J.Claimed--; }

    // 2) Greedy best match: highest (urgency, score) first; deterministic tie-break.
    Algo::Sort(Bids, [&](const FJobBid& A, const FJobBid& B)
    {
        const uint8 UA = Jobs[A.JobId].Urgency, UB = Jobs[B.JobId].Urgency;
        if (UA != UB) return UA > UB;
        if (A.Score != B.Score) return A.Score > B.Score;
        return A.Agent.Value != B.Agent.Value ? A.Agent.Value < B.Agent.Value : A.JobId < B.JobId;
    });

    TSet<uint32> Busy;                                   // one job per agent per allocation
    for (const FJobBid& B : Bids)
    {
        FJob& J = Jobs[B.JobId];
        if (Busy.Contains(B.Agent.Value) || J.Claimed >= J.MaxClaimants) continue;
        if (const FSimTime* R = RefusedUntil.Find(Key(B.JobId, B.Agent)); R && *R > Now) continue;
        J.Claimants.Add(B.Agent); J.LeaseUntil.Add(Now + 3.0); J.Claimed++;
        Busy.Add(B.Agent.Value);
        Out.Add({ B.Agent, J.Id, J.Type, J.Target });
    }
}
```

The "two medics" bug is impossible by construction: a `Heal(X)` job has `MaxClaimants = 1`, and a claimant that stops heartbeating (pinned, dead) loses it automatically.

---

## 18. TQS pipeline

Design: [../06-spatial-reasoning/tqs/tqs-overview.md](../06-spatial-reasoning/tqs/tqs-overview.md)

```cpp
// AITQS/Public/AITqs.h
struct FTqsCandidates                    // SoA, pooled, capped at 256
{
    int32 Count = 0;
    FVector3f Pos[256]; FVector3f Normal[256];
    uint32 NavPoly[256]; uint32 RefId[256];
    uint16 CoverMask[256]; uint16 Flags[256];
    float  Score[256]; float MaxRemaining[256];
    uint8  Alive[256];
};

enum class ETqsCost : uint8 { Cheap, Nav, Ray };

struct FTqsTestCooked
{
    uint16 TestId; uint8 Purpose /*Filter|Score|Both*/, Cost, ContextAggregate;
    uint16 ContextId; float RangeMin, RangeMax, Weight, FilterMin, FilterMax;
    uint16 Lut; uint32 ParamOffset;
};

struct FTqsQueryCooked
{
    TArray<FTqsGeneratorCooked> Generators;
    TArray<FTqsTestCooked> Tests;          // sorted by cost class by the cooker
    uint16 TopK, MaxResults; uint8 SelectMode; float MinSpacing;
};

struct FTqsResult { FVector3f Pos; uint32 PointId; float Score; };

class IAITacticalQuery
{
public:
    virtual ~IAITacticalQuery() = default;
    virtual FAITicket Submit(FAgentIdx Agent, uint16 QueryId, const uint8* Blackboard, uint8 Priority) = 0;
};
```

```cpp
// AITQS/Private/TqsService.cpp
// A query is a small state machine advanced by the service each tick.
void FTqsService::Advance(FTqsRun& R)
{
    const FTqsQueryCooked& Q = *R.Query;
    switch (R.Stage)
    {
    case ETqsStage::Generate:
        ResolveContexts(R);                                     // beliefs → contexts (never truth)
        for (const FTqsGeneratorCooked& G : Q.Generators) Generators[G.Id](R.Ctx, G, R.Cand);
        R.Stage = ETqsStage::Cheap;
        [[fallthrough]];
    case ETqsStage::Cheap:
        RunTests(R, ETqsCost::Cheap);
        PruneByUpperBound(R);                                   // can't reach top K → dead
        if (HasTests(Q, ETqsCost::Nav)) { R.NavTicket = SubmitDijkstra(R); R.Stage = ETqsStage::WaitNav; return; }
        R.Stage = ETqsStage::Rays; break;
    case ETqsStage::WaitNav:
        if (!Tickets.IsReady(R.NavTicket)) return;
        R.Dijkstra = Tickets.Results<FDijkstraCell>(R.NavTicket);
        RunTests(R, ETqsCost::Nav);
        Tickets.Release(R.NavTicket);
        PruneByUpperBound(R);
        R.Stage = ETqsStage::Rays; break;
    case ETqsStage::Rays:
        if (!HasTests(Q, ETqsCost::Ray)) { R.Stage = ETqsStage::Select; break; }
        R.RayTicket = SubmitTopKRays(R, Q.TopK);                // merged into the global physics batch
        R.Stage = ETqsStage::WaitRays; return;
    case ETqsStage::WaitRays:
        if (!Tickets.IsReady(R.RayTicket)) return;
        RunRayTests(R, Tickets.Results<FRayResult>(R.RayTicket));
        Tickets.Release(R.RayTicket);
        R.Stage = ETqsStage::Select; break;
    case ETqsStage::Select:
    {
        TArray<FTqsResult, TInlineAllocator<16>> Out;
        Select(R, Q.SelectMode, Q.MaxResults, Q.MinSpacing, Out);   // Best / TopN / WeightedRandom / DistinctSpaced
        Tickets.Complete(R.Result, Out.GetData(), Out.Num() * sizeof(FTqsResult));
        R.Stage = ETqsStage::Done; break;
    }
    default: break;
    }
}
```

### A cheap test over SoA: `CoversFrom(ThreatHypotheses)`

```cpp
// AITQS/Private/Tests/Test_CoversFrom.cpp
// Weighted by hypothesis probability: how protected is each candidate from where the enemy probably is?
void Test_CoversFrom(const FTqsCtx& C, const void* /*Params*/, FTqsCandidates& Cand, float* OutRaw)
{
    const FThreatModes& Modes = C.ThreatHypotheses();         // ≤ 4 weighted modes from the particle filter
    for (int32 i = 0; i < Cand.Count; ++i)
    {
        if (!Cand.Alive[i]) continue;
        float Covered = 0.f;
        for (int32 m = 0; m < Modes.Num; ++m)
        {
            const FVector3f To = Modes.Pos[m] - Cand.Pos[i];
            const uint8 Bucket = uint8(FMath::RoundToInt((FMath::Atan2(To.Y, To.X) + PI) / (2.f * PI) * 16.f) & 15);
            const bool bMask = (Cand.CoverMask[i] >> Bucket) & 1;
            const bool bTerrain = C.Terrain.IsBelowHorizon(Cand.Pos[i] + FVector3f(0, 0, 0.9f), Modes.Pos[m]);
            Covered += Modes.Weight[m] * ((bMask || bTerrain) ? 1.f : 0.f);
        }
        OutRaw[i] = Covered;
    }
}
```

### Scoring a `DeadGroundCorridor` route

```cpp
// AITQS/Private/Generators/Gen_DeadGroundCorridor.cpp
// Exposure-aware search on the coarse grid using the estimated enemy viewshed as cost.
float CorridorExposure(const FEnemyViewshed& V, TConstArrayView<FIntPoint> Cells, float CellSize)
{
    float Exposed = 0.f;
    for (const FIntPoint& Cell : Cells)
        Exposed += V.Visibility(Cell) * (1.f - V.Concealment(Cell)) * CellSize;   // metres visible to the enemy
    return Exposed;
}

void Gen_DeadGroundCorridor(const FTqsCtx& C, const FTqsGeneratorCooked& G, FTqsCandidates& Out)
{
    const FEnemyViewshed& V = C.Squad().EnemyViewshed();
    const float FlankBearing = C.ThreatBearing() + (G.Param<int8>("Side") > 0 ? HALF_PI : -HALF_PI);
    TArray<FIntPoint> Path;
    if (!V.Grid.AStar(C.QuerierCell(), V.Grid.CellAlongBearing(C.ThreatCenter(), FlankBearing, G.Param<float>("Radius")),
                      [&](FIntPoint Cell) { return 1.f + 20.f * V.Visibility(Cell) * (1.f - V.Concealment(Cell)); }, Path))
        return;
    for (int32 i = 0; i < Path.Num() && Out.Count < 256; i += 4)             // waypoint every ~8–16 m
    {
        const int32 k = Out.Count++;
        Out.Pos[k] = V.Grid.CellCenter(Path[i]); Out.Alive[k] = 1; Out.Score[k] = 0.f;
        Out.RefId[k] = i;                                                   // order along the corridor
    }
    Out.Flags[0] |= TqsFlag_CorridorStart;
}
```

---

## 19. Aim controller

Design: [../07-combat/aim-model.md](../07-combat/aim-model.md)

```cpp
// AIDecision/Public/Combat/AIAim.h
struct FAimSkill
{
    float ReactionMs, FlickSpeedDegS, AcquireTau, ErrorFloorDeg, TrackingPenalty;
    float LeadAccuracy, RangeEstLogSigma, RecoilControl, RecoilReactMs, FlinchResist, HeadPreference;
};

struct FAimState
{
    FVector2f Aim;            // yaw, pitch (rad)
    FVector2f AimVel;
    FVector2f Wander;         // Ornstein–Uhlenbeck state
    float     TimeOnTarget = 0.f;
    float     AcquireError0 = 0.f;
    uint16    TargetTrack = 0;
    uint8     PointIdx = 1;   // chest
    float     SelfErrorEstimate = 0.f;
};

struct FAimInputs
{
    FVector3f EyePos, PerceivedPoint, TrackVelocity;
    float     EstimatedDistance, TimeOfFlight, BulletDropAtEstimate;
    float     TargetAngularSpeed, WanderTau;
    float     StanceMul, SupportMul, WeaponMul, FatigueMul, WoundMul, StressMul;
    FVector2f RecoilOffset; float RecoilCompReady;
    FVector2f FlinchJerk;
};
```

```cpp
// AIDecision/Private/Combat/AIAim.cpp
void UpdateAim(FAimState& S, const FAimSkill& K, const FAimInputs& In, float Dt, FAIRng& Rng, FAICommandBuffer& Cmds, FAIEntity Self)
{
    // Desired sight line from beliefs: perceived point + lead + holdover (with skill errors baked into inputs).
    const FVector3f Lead = In.TrackVelocity * In.TimeOfFlight * K.LeadAccuracy;
    const FVector3f Hold = FVector3f(0, 0, In.BulletDropAtEstimate);
    const FVector2f Desired = DirToYawPitch(In.PerceivedPoint + Lead + Hold - In.EyePos);

    // Critically damped approach, speed-limited (flicks overshoot less with skill).
    const float Omega = 2.f / FMath::Max(K.AcquireTau, 0.05f);
    const FVector2f Err = WrapAngles(Desired - S.Aim);
    FVector2f Acc = Err * (Omega * Omega) - S.AimVel * (2.f * Omega);
    S.AimVel += Acc * Dt;
    S.AimVel = S.AimVel.GetClampedToMaxSize(FMath::DegreesToRadians(K.FlickSpeedDegS));
    S.Aim += S.AimVel * Dt;

    // Error envelope: convergence + floor + tracking.
    const float Floor = FMath::DegreesToRadians(K.ErrorFloorDeg)
                      * In.StanceMul * In.SupportMul * In.WeaponMul * In.FatigueMul * In.WoundMul * In.StressMul;
    const float Track = K.TrackingPenalty * In.TargetAngularSpeed;
    const float Conv  = S.AcquireError0 * FMath::Exp(-S.TimeOnTarget / K.AcquireTau);
    const float Sigma = Floor + Track + Conv;

    // Ornstein–Uhlenbeck wander: smooth, correlated human wobble (σ stationary = Sigma).
    const float Theta = 1.f / FMath::Max(In.WanderTau, 0.05f);
    S.Wander += -S.Wander * (Theta * Dt) + Rng.Gauss2() * (Sigma * FMath::Sqrt(2.f * Theta * Dt));

    // Recoil from the weapon system (same pattern as the player), partially compensated after a delay.
    const FVector2f Recoil = In.RecoilOffset * (1.f - K.RecoilControl * In.RecoilCompReady);
    const FVector2f Flinch = In.FlinchJerk * (1.f - K.FlinchResist);

    S.TimeOnTarget += Dt;
    S.SelfErrorEstimate = Sigma;
    Cmds.Push(Self, EAICommand::SetAimIntent, 0, 0, FAimCmd{ S.Aim + S.Wander + Recoil + Flinch });
}

// Called when the target or point changes: acquisition starts from the swing size (Fitts-like).
void BeginAcquisition(FAimState& S, const FVector2f& NewDesired, float TargetAngularSize)
{
    const float Swing = WrapAngles(NewDesired - S.Aim).Size();
    S.AcquireError0 = Swing * 0.25f + 0.5f * FMath::Max(Swing - TargetAngularSize, 0.f) * 0.1f;
    S.TimeOnTarget = 0.f;
}

// Trigger discipline: fire when own error fits the target, relaxed by urgency.
bool ShouldFire(const FAimState& S, float TargetAngularSize, float Discipline, float Urgency, bool bCanFire)
{
    if (!bCanFire) return false;
    const float Acceptable = TargetAngularSize * Discipline * (1.f + 2.f * Urgency);
    return S.SelfErrorEstimate <= Acceptable;
}
```

**Fairness hook:** `PerceivedPoint` comes from a VisPair body point tested within ~150 ms with `T > 0.3`. If none qualifies, the caller switches to suppressive fire at a hypothesis mode, never aimed fire.

---

## 20. Hazard framework

Design: [../02-perception/environment-awareness.md](../12-environment/environment-overview.md)

```cpp
// AIPerception/Public/Hazards/AIHazards.h
enum class EHazardClass : uint8 { Impending, DynamicArea, StaticArea, Moving, Regional, Ambient };
enum class EUrgency : uint8 { Modifier, Strategic, Tactical, High, Critical };

struct FHazardDefCooked
{
    uint16 TypeId; EHazardClass Class; EUrgency Urgency;
    float LethalRadius, HarmRadius;
    float FuseMean, FuseSigma;              // impending hazards
    float SpreadRate; uint8 DriftModel;     // fire / gas
    uint32 CounterMask;                     // HardCover, Prone, GasMask, RadSuit, Water...
    uint16 FirstSignature, NumSignatures;
    uint16 ResponseSet;
};

struct FHazardInstance
{
    uint32 Id; uint16 TypeId; FVector3f Pos, Vel; FSimTime Start; float Intensity; FAIEntity Owner;
};

struct FHazardTrack                          // belief about a hazard (may be wrong)
{
    uint32 HazardHint; uint16 BelievedType;
    FVector3f PredictedCenter; float PositionSigma;
    float TimeToEffect, TimeSigma, PredictedRadius, Confidence;
    uint8 Level;                             // Suspected, Known, Imminent
};
```

```cpp
// AIDecision/Private/Hazards/HazardResponse.cpp
// The key ratio: time until the hazard bites vs time I need to get out of it.
struct FHazardAssessment { float TimeToEffect, TimeToEscape, Ratio; bool bEscapeAvailable; };

FHazardAssessment Assess(const FHazardTrack& H, const FHazardDefCooked& D, const FVerbCtx& C, const FSkillProfile& Skill)
{
    FHazardAssessment A;
    // Skill-dependent estimate: veterans read fuses better; cooked grenades beat the estimate.
    A.TimeToEffect = FMath::Max(0.f, H.TimeToEffect - Skill.FuseBias);
    const float DistToSafe = FMath::Max(0.f, H.PredictedRadius + H.PositionSigma - FVector3f::Dist(C.MyPos(), H.PredictedCenter));
    A.TimeToEscape = Skill.ReactionLatency + DistToSafe / C.SprintSpeed();
    A.Ratio = A.TimeToEscape > 0.f ? A.TimeToEffect / A.TimeToEscape : 99.f;
    A.bEscapeAvailable = A.Ratio > 1.f;
    return A;
}

// Emergency bucket option generator: one option per imminent hazard track.
void GenerateHazardOptions(const FHazardTrack& H, const FHazardDefCooked& D, const FHazardAssessment& A,
                           const FMoraleState& Mo, const FSkillProfile& Skill, TArray<FEmergencyOption>& Out)
{
    if (D.Class == EHazardClass::Impending)
    {
        if (A.bEscapeAvailable) Out.Add({ EEmergency::EscapeHazard, 0.9f });
        else                    Out.Add({ EEmergency::DiveProne, 0.8f });
        const bool bThrowBack = Skill.Grenades > 0.7f && Mo.Bravery > 0.6f && A.TimeToEffect > 1.8f
                             && FVector3f::Dist2D(H.PredictedCenter, Skill.SelfPos) < 2.f;
        if (bThrowBack) Out.Add({ EEmergency::ThrowBack, 0.6f + 0.2f * Skill.Grenades });
    }
    else if (D.Class == EHazardClass::DynamicArea)
    {
        Out.Add({ EEmergency::ExitArea, A.Ratio < 1.5f ? 0.95f : 0.6f });
    }
}

// Escape verb: top-priority TQS query; fallback if the budget is blown.
static void EscapeHazard_Enter(FVerbCtx& C, const void* P_, void* M_)
{
    auto& M = *static_cast<FEscapeMem*>(M_);
    M.Ticket = C.Ports.Tactical->Submit(C.Agent, TqsQuery_HazardEscape, C.Blackboard, /*priority*/ 255);
    M.Deadline = C.Tick + 2;                                   // must answer within 2 AI ticks
}

static EVerbStatus EscapeHazard_Tick(FVerbCtx& C, const void* P_, void* M_)
{
    auto& M = *static_cast<FEscapeMem*>(M_);
    if (!M.bMoving)
    {
        FVector3f Goal;
        if (C.Tickets.IsReady(M.Ticket)) Goal = C.Tickets.Results<FTqsResult>(M.Ticket)[0].Pos;
        else if (C.Tick >= M.Deadline)   Goal = C.MyPos() + (C.MyPos() - M.HazardPos).GetSafeNormal2D() * 6.f;  // fallback
        else return EVerbStatus::Running;
        C.Cmds.Push(C.Entity, EAICommand::SetMoveIntent, C.NextSeq(), C.NextSeq(),
                    FMoveDirectCmd{ Goal, EGait::Sprint, EStance::Stand, /*dive at end*/ true });
        M.bMoving = true;
    }
    return C.Snap.Near.Flags[C.SnapRow] & SnapFlag_Arrived ? EVerbStatus::Succeeded : EVerbStatus::Running;
}
```

---

## 21. Morale and contagion

Design: [../04-decision/morale-psychology.md](../10-psychology/morale-model.md)

```cpp
// AIDecision/Public/Morale/AIMorale.h
enum class EMoraleState : uint8 { Steady, Shaken, Pinned, Wavering, Broken };
enum class EBreakdown : uint8 { None, Rout, Surrender, Panic, Berserk, PlayDead };

struct FPsycheTraits { float Bravery, Discipline, Experience, Fanaticism, Temperament, Loyalty, Deceit, Cruelty, Greed; };

struct FMoraleEvent { float Delta; float HalfLife; FSimTime Time; };

struct FPsyche
{
    float Morale = 0.7f, Stress = 0.f, Fear = 0.f, Anger = 0.f, Pain = 0.f;
    EMoraleState State = EMoraleState::Steady;
    EBreakdown Breakdown = EBreakdown::None;
    float TimeInState = 0.f;
    TArray<FMoraleEvent, TInlineAllocator<8>> Events;
};
```

```cpp
// AIDecision/Private/Morale/AIMorale.cpp
void UpdateMorale(FPsyche& P, const FPsycheTraits& T, const FMoraleInputs& In, FSimTime Now, float Dt)
{
    float EventSum = 0.f;
    for (int32 i = P.Events.Num() - 1; i >= 0; --i)
    {
        const FMoraleEvent& E = P.Events[i];
        const float W = FMath::Exp2(-float(Now - E.Time) / E.HalfLife);
        if (W < 0.02f) { P.Events.RemoveAtSwap(i); continue; }
        EventSum += E.Delta * W;
    }
    const float Baseline = 0.4f + 0.4f * T.Bravery + 0.2f * T.Experience + In.LongTermModifier;
    const float Continuous = 0.08f * In.Cohesion + 0.1f * In.LeaderSteadyNear - 0.1f * In.Exposure
                           - 0.15f * (1.f - In.GearConfidence) + In.SubstanceMod;
    P.Morale = FMath::Clamp(Baseline + EventSum + Continuous + In.SquadPull * (In.SquadMorale - P.Morale), 0.f, 1.f);

    // States with hysteresis + minimum time.
    P.TimeInState += Dt;
    const EMoraleState Next = ClassifyMorale(P.Morale, In.Suppression, P.State);
    if (Next != P.State && P.TimeInState > 1.5f) { P.State = Next; P.TimeInState = 0.f; }
    if (P.State == EMoraleState::Broken && P.Breakdown == EBreakdown::None) P.Breakdown = ChooseBreakdown(P, T, In);
}

EBreakdown ChooseBreakdown(const FPsyche& P, const FPsycheTraits& T, const FMoraleInputs& In)
{
    if (T.Fanaticism > 0.9f) return P.Anger > 0.3f ? EBreakdown::Berserk : EBreakdown::None;   // zealots don't break
    float W[6] = {};
    W[int(EBreakdown::Rout)]      = (1.f - T.Discipline) * (In.bEscapeRoute ? 1.f : 0.1f);
    W[int(EBreakdown::Surrender)] = (1.f - T.Fanaticism) * (In.bEscapeRoute ? 0.3f : 1.f)
                                  * In.BeliefEnemyTakesPrisoners * (In.EnemyClose ? 1.f : 0.2f);
    W[int(EBreakdown::Panic)]     = T.Temperament * (1.f - T.Experience);
    W[int(EBreakdown::Berserk)]   = T.Temperament * P.Anger * (In.bStims ? 2.f : 1.f);
    W[int(EBreakdown::PlayDead)]  = T.Deceit * (In.bDowned ? 1.f : 0.f) * (In.EnemyClose ? 1.f : 0.3f);
    return EBreakdown(ArgMaxWithSeededTieBreak(W, 6));
}

// Contagion: a routing/panicking member is a perceived stimulus for nearby squadmates.
void ApplyContagion(TArrayView<FPsyche> Squad, TArrayView<const FPsycheTraits> Traits, const FSquadPerceptionView& View, FSimTime Now)
{
    for (int32 i = 0; i < Squad.Num(); ++i)
    {
        if (Squad[i].Breakdown != EBreakdown::Rout && Squad[i].Breakdown != EBreakdown::Panic) continue;
        for (int32 j = 0; j < Squad.Num(); ++j)
        {
            if (i == j || !View.Perceives(j, i)) continue;     // seen running or heard "Run!"
            const float Hit = -0.25f * (1.f - Traits[j].Discipline) * View.Proximity(j, i);
            Squad[j].Events.Add({ Hit, 8.f, Now });
        }
    }
}
```

---

## 22. Creature drives and courage

Design: [../11-creatures/creature-brain.md](../11-creatures/drives-and-courage.md)

```cpp
// AIDecision/Public/Creatures/AICreatureDrives.h
struct FCreatureDrives { float Hunger, Fatigue, Fear, Aggression, Curiosity, PackBond, Pain; };

struct FSpeciesPsycheCooked
{
    float BaseBoldness, HungerBoldness, TerritoryBonus, AlphaBonus, PackSizeBonus;
    float FearDecayPerSec, HungerRatePerHour, FatigueRatePerHour;
    float IntimidationSensitivity[8];          // fire, flare, gunfire, shout, group size...
};

enum class EFightFlight : uint8 { Attack, Test, Flee, Freeze };
```

```cpp
// AIDecision/Private/Creatures/AICreatureDrives.cpp
float ThreatEstimate(TConstArrayView<FTrack> Tracks, const FSpeciesKnowledge& K)
{
    float Threat = 0.f;
    for (const FTrack& T : Tracks)
    {
        if (!K.IsThreatOrRival(T)) continue;
        Threat += K.SizeFactor(T) * (T.Flags & TrackFlag_HasFire ? 2.f : 1.f)
                * (T.Flags & TrackFlag_ArmedHuman ? K.ArmedHumanFear : 1.f)
                * (T.Flags & TrackFlag_DamagedUs ? 1.5f : 1.f)
                * FMath::Clamp(1.f - T.Distance / 60.f, 0.2f, 1.f);
    }
    return Threat;
}

EFightFlight DecideFightFlight(const FCreatureDrives& D, const FSpeciesPsycheCooked& S, const FCreatureSituation& Sit)
{
    float Courage = S.BaseBoldness * Sit.IndividualBoldness
                  * (1.f + S.PackSizeBonus * Sit.PackSize + (Sit.bAlphaPresent ? S.AlphaBonus : 0.f)
                         + S.HungerBoldness * D.Hunger + (Sit.bNearLair ? S.TerritoryBonus : 0.f))
                  * (1.f - D.Pain) * Sit.Health;
    if (!Sit.bEscapeRoute) Courage *= 2.f;                         // cornered animals fight
    const float Threat = Sit.Threat * (1.f + D.Fear);

    if (Courage > Threat * 1.3f) return EFightFlight::Attack;
    if (Courage > Threat * 0.8f) return EFightFlight::Test;        // circle, display, feint lunges
    return Sit.bPreySpecies && !Sit.bNoticed ? EFightFlight::Freeze : EFightFlight::Flee;
}

// Intimidation stimuli raise Fear by species sensitivity; starving animals resist.
void ApplyIntimidation(FCreatureDrives& D, const FSpeciesPsycheCooked& S, EIntimidation Kind, float Strength)
{
    const float Resist = 1.f - 0.6f * D.Hunger;
    D.Fear = FMath::Clamp(D.Fear + Strength * S.IntimidationSensitivity[int(Kind)] * Resist, 0.f, 1.f);
}
```

The resulting `EFightFlight` and drives are blackboard facts; the creature utility profile turns them into options (Hunt, Test, Flee, Eat, Rest), and the pack HTN coordinates roles and attack tokens.

---

## 23. Smell puffs and wind

Design: [../02-perception/smell-and-wind.md](../02-perception/smell-and-wind.md)

```cpp
// AIPerception/Public/Smell/AISmell.h
struct FScentPuff
{
    FVector3f Pos; float Radius; float Strength;   // strength decays, radius grows (diffusion)
    FSimTime Born; uint8 ScentType;                // body, blood, food, bait, corpse, gas...
    FAIEntity SourceTruth;
};

struct FTrailStamp { uint32 Poly; FSimTime Time; float Strength; uint8 ScentType; FAIEntity SourceTruth; };

class FWindField
{
public:
    FVector3f At(const FVector3f& P) const   // global wind × regional terrain modifier; zero indoors
    {
        if (Rooms.IsIndoors(P)) return FVector3f::ZeroVector;
        return GlobalWind * Terrain.WindModifier(P);
    }
    FVector3f GlobalWind;
private:
    const FRoomIndex& Rooms; const FTerrainData& Terrain;
};
```

```cpp
// AIPerception/Private/Smell/AISmell.cpp
void FSmellSystem::EmitTick(const FWorldSnapshot& S, FSimTime Now)
{
    for (const FScentEmitter& E : Emitters)                       // player, wounded, bait, corpses...
    {
        if (Now - E.LastPuff < E.Interval) continue;              // ~0.5–1 s
        Puffs.Add({ E.Pos, 0.5f, E.Strength * (E.bBleeding ? 3.f : 1.f), Now, E.Type, E.Entity });
        Trails.Stamp(Nav.NearestPoly(E.Pos), Now, E.Strength, E.Type, E.Entity);
        E.LastPuff = Now;
    }
}

void FSmellSystem::Advect(float Dt, float RainWash)
{
    for (int32 i = Puffs.Num() - 1; i >= 0; --i)
    {
        FScentPuff& P = Puffs[i];
        P.Pos += Wind.At(P.Pos) * Dt;
        P.Radius += Diffusion * Dt;
        P.Strength *= FMath::Exp(-(Decay + RainWash) * Dt);
        if (P.Strength < 0.01f) Puffs.RemoveAtSwap(i);
    }
    PuffGrid.Rebuild(Puffs);                                      // spatial hash for sampling
}

// Nose sample: concentration + direction = UPWIND (real animals cast and surge toward the source).
bool FSmellSystem::Sample(const FVector3f& Nose, float Threshold, FSmellPercept& Out) const
{
    float Conc = 0.f; FVector3f Weighted = FVector3f::ZeroVector;
    PuffGrid.ForEachNear(Nose, 30.f, [&](const FScentPuff& P)
    {
        const float D2 = FVector3f::DistSquared(Nose, P.Pos);
        const float C = P.Strength * FMath::Exp(-D2 / (2.f * P.Radius * P.Radius));
        Conc += C; Weighted += P.Pos * C;
    });
    if (Conc < Threshold) return false;
    const FVector3f Wind = this->Wind.At(Nose);
    Out.Concentration = Conc;
    Out.Direction = Wind.IsNearlyZero() ? (Weighted / Conc - Nose).GetSafeNormal() : -Wind.GetSafeNormal();
    return true;
}

// Trackers follow ground trails toward fresher stamps.
bool FSmellSystem::TrailDirection(uint32 Poly, FSimTime Now, FVector3f& OutDir) const
{
    const FTrailStamp* Here = Trails.Best(Poly);
    if (!Here || Now - Here->Time > TrailLifetime) return false;
    const FTrailStamp* Fresher = Trails.FresherNeighbour(Poly, Here->Time);
    if (!Fresher) return false;
    OutDir = (Nav.PolyCenter(Fresher->Poly) - Nav.PolyCenter(Poly)).GetSafeNormal();
    return true;
}
```

---

## 24. A-Life discrete events and statistical combat

Design: [../09-alife-lod/discrete-event-simulation.md](../09-alife-lod/discrete-event-simulation.md), [../09-alife-lod/encounters-and-statistical-combat.md](../09-alife-lod/encounters-and-statistical-combat.md)

```cpp
// AIALife/Public/AIALifeSim.h
enum class ESimEvent : uint8 { ArriveNode, ActivityEnd, NeedThreshold, EncounterCheck, CombatRound, WorldEvent };

struct FSimEventRec
{
    FSimTime Time; ESimEvent Type; uint32 Squad; uint32 Payload; uint64 Seq;   // Seq: deterministic tie-break
    bool operator<(const FSimEventRec& O) const { return Time != O.Time ? Time > O.Time : Seq > O.Seq; }  // min-heap
};

struct FGraphPosition { uint32 Node; uint32 Edge; float Progress; FSimTime Stamp; float Speed; };

struct FSquadRecord
{
    uint32 Id; uint64 Seed; uint16 Faction;
    TArray<uint32, TInlineAllocator<8>> Members;
    FSquadIntent Intent;              // goal, plan step, target POI/slot, route
    FGraphPosition Pos;               // position is a function of time
    float Morale, Cohesion;
    ESimTier Tier;
};
```

```cpp
// AIALife/Private/AIALifeSim.cpp
void FALifeSim::Advance(FSimTime Now, double BudgetMs)
{
    const double Start = FPlatformTime::Seconds();
    while (Queue.Num() > 0 && Queue.HeapTop().Time <= Now)
    {
        if ((FPlatformTime::Seconds() - Start) * 1000.0 > BudgetMs) { Stats.Deferred++; break; }  // exact catch-up later
        FSimEventRec E; Queue.HeapPop(E);
        FSquadRecord& S = Squads[E.Squad];
        if (S.Tier != ESimTier::VeryFar) continue;              // owned by far/near tier now
        switch (E.Type)
        {
        case ESimEvent::ArriveNode:     OnArrive(S, E.Time); break;
        case ESimEvent::ActivityEnd:    OnActivityEnd(S, E.Time); break;
        case ESimEvent::NeedThreshold:  Replan(S, E.Time); break;
        case ESimEvent::EncounterCheck: ResolveEncounters(S, E.Time); break;
        case ESimEvent::CombatRound:    StepCombat(Fights[E.Payload], E.Time); break;
        case ESimEvent::WorldEvent:     OnWorldEvent(S, E.Payload, E.Time); break;
        }
    }
}

void FALifeSim::Schedule(uint32 Squad, ESimEvent Type, FSimTime Time, uint32 Payload)
{
    Queue.HeapPush({ Time, Type, Squad, Payload, NextSeq++ });
}

// Position as a function of time: no ticking required to know where a squad is.
FVector3f FALifeSim::PositionAt(const FSquadRecord& S, FSimTime T) const
{
    if (S.Pos.Edge == INDEX_NONE) return Graph.NodePos(S.Pos.Node);
    const float Len = Graph.EdgeLength(S.Pos.Edge);
    const float P = FMath::Clamp(S.Pos.Progress + float(T - S.Pos.Stamp) * S.Pos.Speed / Len, 0.f, 1.f);
    return Graph.EdgePoint(S.Pos.Edge, P);
}
```

```cpp
// AIALife/Private/StatisticalCombat.cpp
// Lanchester-style rounds (~5 s), seeded; coefficients calibrated against near-tier arenas.
void FALifeSim::StepCombat(FStatFight& F, FSimTime Now)
{
    FAIRng Rng; Rng.Seed(F.Seed, uint64(Now * 10.0));
    for (int32 s = 0; s < 2; ++s)
    {
        FStatSide& A = F.Side[s]; FStatSide& B = F.Side[1 - s];
        if (A.Alive() == 0 || B.Alive() == 0 || A.bRetreating) continue;
        const float Firepower = A.SumWeaponValue() * A.AmmoFactor() * Calib.SkillAccuracy(A.AvgSkill, F.Range) * A.HealthFactor();
        const float Surprise  = (F.Round < 2 && F.Ambusher == s) ? Calib.SurpriseMul : 1.f;
        const float ExpectedHits = Firepower * Surprise * B.Exposure(F.Terrain) * Calib.RangeFactor(F.Range) * Calib.Scale;

        // Sample hits → wounds/kills by armor vs weapon class.
        const int32 Hits = SamplePoisson(ExpectedHits, Rng);
        for (int32 h = 0; h < Hits && B.Alive() > 0; ++h)
        {
            FStatMember& V = B.RandomAlive(Rng);
            if (Rng.Uniform() < Calib.KillChance(A.WeaponClass, V.ArmorClass)) { V.bDead = true; B.Morale -= 0.15f; }
            else { V.Health -= 0.35f; B.Morale -= 0.05f; }
        }
        A.ConsumeAmmo(Calib.AmmoPerRound);
    }
    F.Round++;
    for (FStatSide& S : F.Side)
        if (S.Morale < S.BreakThreshold) { S.bRetreating = true; S.bMaySurrender = S.FactionAcceptsSurrender(); }

    if (F.IsOver()) FinishFight(F, Now);                           // corpses, prisoners, episodes, region event
    else Schedule(F.SquadA, ESimEvent::CombatRound, Now + 5.0, F.Id);
}
```

---

## 25. Tier promotion with invisible placement

Design: [../09-alife-lod/tier-transitions.md](../09-alife-lod/tier-transitions.md)

```cpp
// AIALife/Private/TierTransitions.cpp
enum class EPromoteResult : uint8 { Done, RetryLater, Failed };

EPromoteResult FTierManager::PromoteSquad(FSquadRecord& S, FSimTime Now, FPromotionCtx& C)
{
    // 1) Catch up: position and activity as a function of time.
    Sim.CatchUp(S, Now);
    const FVector3f Area = Sim.PositionAt(S, Now);

    // 2) Placement per member: TQS "MaterializePoint" (ticketed, top priority).
    if (!S.PlacementTicket.IsValid())
    {
        S.PlacementTicket = C.Tqs.SubmitPlacement(S.Id, Area, S.Members.Num(), S.Intent.ActivitySlot, /*NotVisibleToPlayers*/ true);
        return EPromoteResult::RetryLater;
    }
    if (!C.Tickets.IsReady(S.PlacementTicket)) return EPromoteResult::RetryLater;
    const auto Points = C.Tickets.Results<FTqsResult>(S.PlacementTicket);
    C.Tickets.Release(S.PlacementTicket); S.PlacementTicket = {};
    if (Points.Num() < S.Members.Num())
    {
        S.PromotionRetries++;
        return S.PromotionRetries > 30 ? EPromoteResult::Failed : EPromoteResult::RetryLater;  // never pop in view
    }

    // 3) Body + mind per member.
    for (int32 i = 0; i < S.Members.Num(); ++i)
    {
        FAgentRecord& R = Records[S.Members[i]];
        EnsureConcreteInventory(R);                                 // generated once from seed, then saved
        const FAIEntity E = C.Ecs.SpawnBody(R, Points[i].Pos, ESimTier::Near);
        const FAgentIdx A = C.Brains.Allocate(E, R);
        C.Beliefs.InflateFromSummary(A, R.Memory, /*sigmaScale*/ 3.f);  // fuzzy tracks, not omniscient
        C.Hfsm.EnterFromIntent(A, S.Intent);                        // Travel → MoveAlong; slot → activity subtree
        C.Presentation.StartAtRandomPhase(E, R.Seed);               // mid-activity, never a visible pop
    }
    S.Tier = ESimTier::Near;
    AI_TRACE_GLOBAL(Summary, Promotion, S.Id, Area);
    return EPromoteResult::Done;
}

// Relevance + hysteresis + per-frame cap decide who gets promoted.
void FTierManager::Update(FSimTime Now, const FPlayerSet& Players)
{
    int32 PromotionsThisFrame = 0;
    for (FSquadRecord& S : Sim.SquadsSortedByRelevance(Players))
    {
        const float Rel = Relevance(S, Players);                    // distance, optics, audibility, engaged
        if (S.Tier == ESimTier::VeryFar && Rel > PromoteFar && PromotionsThisFrame < MaxPromotionsPerFrame)
            { if (ToFar(S, Now)) PromotionsThisFrame++; }
        else if (S.Tier == ESimTier::Far && Rel > PromoteNear && NearCount() + S.Members.Num() <= NearCap
                 && PromotionsThisFrame < MaxPromotionsPerFrame)
            { if (PromoteSquad(S, Now, Ctx) == EPromoteResult::Done) PromotionsThisFrame++; }
        else if (S.Tier == ESimTier::Near && Rel < DemoteNear && !S.bPinned && S.TimeInTier > MinTimeInTier)
            Demote(S, Now);                                         // compress beliefs, map HFSM state → intent
    }
}
```

---

## 26. Daily life: assignment and scenes

Design: [../04-decision/daily-life/activities.md](../13-daily-life/activities-and-smart-objects.md)

```cpp
// AIDecision/Private/DailyLife/DutyManager.cpp
// Posts the roster's requirements for the current time window as POI jobs (same job board as combat).
void FDutyManager::Update(FPoiRuntime& Poi, FSimTime Now)
{
    const FDutyRosterCooked& R = *Poi.Roster;
    const int32 Hour = HourOfDay(Now);
    for (const FDutyRequirement& D : R.Duties)
    {
        const int32 Required = D.CountByHour[Hour];
        int32 Active = Poi.Board.CountActive(D.ActivityId) + Poi.Board.CountOpen(D.ActivityId);
        for (; Active < Required; ++Active)
            Poi.Board.Post({ D.ActivityId, Poi.Squad, 0, D.SlotTarget, /*max*/ 1, Now + D.ShiftLength, /*urgency*/ 3 });
    }
    // Shift change: post the replacement BEFORE the current shift ends (handover scene).
    for (FJob& J : Poi.Board.ActiveDuties())
        if (J.Deadline - Now < R.HandoverLead && !J.bReplacementPosted)
        {
            Poi.Board.Post({ J.Type, Poi.Squad, 0, J.Target, 1, J.Deadline + Poi.Roster->ShiftOf(J.Type), 3 });
            J.bReplacementPosted = true;
        }
}
```

```cpp
// AIDecision/Private/DailyLife/SceneCoordinator.cpp
// A smart object (campfire) hosts multi-role scenes: guitar + listeners, cards, story.
struct FSceneRuntime
{
    uint16 ActivityId; uint32 HostObject; FSimTime StartTime, EndTime;
    TArray<TPair<uint8 /*role*/, FAgentIdx>, TInlineAllocator<8>> Participants;
    float Clock = 0.f; uint8 Beat = 0; bool bStarted = false;
};

void FSceneCoordinator::Tick(FSceneRuntime& S, float Dt, FSceneCtx& C)
{
    const FActivityDefCooked& A = C.Activity(S.ActivityId);
    if (!S.bStarted)
    {
        if (HasMinRoles(S, A)) { S.bStarted = true; S.StartTime = C.Now; S.EndTime = C.Now + C.Rng.Range(A.Duration); Broadcast(S, ESceneEvent::Start, C); }
        else if (C.Now - S.StartTime > A.FormTimeout) { Dissolve(S, C); }
        return;
    }
    S.Clock += Dt;
    if (S.Clock >= A.BeatInterval) { S.Clock = 0.f; Broadcast(S, ESceneEvent(uint8(ESceneEvent::Beat0) + (S.Beat++ % 4)), C); }
    if (C.Now >= S.EndTime || !HasMinRoles(S, A)) { Broadcast(S, ESceneEvent::End, C); Dissolve(S, C); }
}

// Utility consideration used by free agents: "a joinable scene with my friends is nearby".
float Consider_SceneJoinable(const FDecisionCtx& C, const FTargetRef& T)
{
    const FSceneRuntime* S = C.Scenes.Find(T.SceneId);
    if (!S || !C.Scenes.HasFreeRole(*S)) return 0.f;
    const float Friends = C.Relations.FriendsAmong(C.Agent, S->Participants);
    return FMath::Clamp(0.4f + 0.2f * Friends, 0.f, 1.f);
}

void FSceneCoordinator::Broadcast(FSceneRuntime& S, ESceneEvent Ev, FSceneCtx& C)
{
    for (const auto& P : S.Participants) C.Hfsm.RaiseEvent(P.Value, ToAIEvent(Ev));   // role subtrees sync on events
}
```

---

## 27. Learning tendencies

Design: [../04-decision/learning-adaptation.md](../03-memory-beliefs/learning-and-adaptation.md)

```cpp
// AIBeliefs/Public/Learning/AILearning.h
struct FTendencyBeta
{
    float Alpha = 1.f, Beta = 1.f;               // uniform prior
    float Mean() const { return Alpha / (Alpha + Beta); }
    float Confidence() const { return 1.f - 1.f / (1.f + (Alpha + Beta - 2.f) / 5.f); }   // ~0 at prior

    void Decay(float Dt, float HalfLife)
    {
        const float K = FMath::Exp2(-Dt / HalfLife);
        Alpha = 1.f + (Alpha - 1.f) * K; Beta = 1.f + (Beta - 1.f) * K;
    }
    // Contradicting evidence forgets the opposite side faster → style changes are detected quickly.
    void Observe(bool bTrue, float Weight = 1.f, float Forget = 0.15f)
    {
        if (bTrue) { Alpha += Weight; Beta = 1.f + (Beta - 1.f) * (1.f - Forget); }
        else       { Beta  += Weight; Alpha = 1.f + (Alpha - 1.f) * (1.f - Forget); }
    }
};

struct FPlayerProfile                         // per player (or descriptor) per scope
{
    FTendencyBeta PeekLeft, Camper, Sniper, ElevatedPos, UsesExplosives, NightActive, UsesDecoys;
    FDecayedHistogram<8> EngagementRange;
    FSparseEdgeWeights Routes;
    FSimTime LastUpdate;
};
```

```cpp
// AIBeliefs/Private/Learning/AdaptationHooks.cpp
// Bounded modifier: [-Cap, +Cap] scaled by confidence, only above a confidence threshold.
float HookModifier(const FTendencyBeta& T, float Cap, float MinConfidence = 0.35f)
{
    const float C = T.Confidence();
    if (C < MinConfidence) return 0.f;
    return FMath::Clamp((T.Mean() - 0.5f) * 2.f, -1.f, 1.f) * Cap * C;
}

// Example: expected-reappearance / held-angle weights for the left side.
void ApplyPeekBias(const FPlayerProfile& Fight, const FPlayerProfile& Faction, FHoldAngleWeights& W, FAdaptBudget& Budget)
{
    const float FromFight   = HookModifier(Fight.PeekLeft, 0.30f);
    const float FromFaction = HookModifier(Faction.PeekLeft, 0.15f);
    const float Mod = Budget.Spend(FromFight + FromFaction);           // total adaptation budget per squad
    W.Left  *= 1.f + Mod;
    W.Right *= 1.f - Mod * 0.5f;                                       // never ignored: cap guarantees coverage
}

struct FAdaptBudget
{
    float Remaining = 0.6f;                                            // sum of |modifiers| per squad
    float Spend(float Want) { const float Got = FMath::Sign(Want) * FMath::Min(FMath::Abs(Want), Remaining); Remaining -= FMath::Abs(Got); return Got; }
};
```

Observations feeding these profiles come only from perceived events (`FProvenance` required). The faction scope is updated only when a witness report arrives.

---

## 28. Trace macros and ring buffer

Design: [../14-tools/debugging/trace-system.md](../14-tools/debugging/trace-system.md)

```cpp
// AICore/Public/Trace/AITrace.h
enum class ETraceLevel : uint8 { Off, Summary, Focused, Full };

enum class ETraceType : uint8
{
    Perception, BeliefUpdate, UtilityScore, UtilityRejected, UtilityConsideration, Transition, VerbStatus,
    VerbFailed, TicketSubmit, TicketDone, PlanBuilt, MethodRejected, JobPosted, JobClaim, Reservation,
    TqsCandidate, CommandEmitted, Promotion, HtnBudget, Anomaly
};

struct FTraceHeader { uint32 Tick; uint32 Owner; ETraceType Type; uint8 Level; uint16 Size; };

class FTraceRing                              // single writer (AI thread or owning worker), lock-free reader copy
{
public:
    explicit FTraceRing(uint32 Bytes) { Buffer.SetNumUninitialized(Bytes); }
    template<class... TArgs>
    void Write(FTickIndex Tick, uint32 Owner, ETraceType Type, ETraceLevel Lvl, const TArgs&... Args)
    {
        uint8 Tmp[256]; uint16 Size = 0;
        (Pack(Tmp, Size, Args), ...);                       // POD-pack arguments
        const FTraceHeader H{ Tick, Owner, Type, uint8(Lvl), Size };
        Push(&H, sizeof(H)); Push(Tmp, Size);
        WriteCursor.store(Head, std::memory_order_release);
    }
private:
    void Push(const void* D, uint32 N) { for (uint32 i = 0; i < N; ++i) Buffer[(Head + i) % Buffer.Num()] = static_cast<const uint8*>(D)[i]; Head = (Head + N) % Buffer.Num(); }
    TArray<uint8> Buffer; uint32 Head = 0; std::atomic<uint32> WriteCursor { 0 };
};

class FAITrace
{
public:
    bool Wants(ETraceLevel L, uint32 Owner) const
    {
        return L <= GlobalLevel || (FocusedOwners.Contains(Owner) && L <= ETraceLevel::Full);
    }
    FTraceRing& RingFor(uint32 Owner);
    ETraceLevel GlobalLevel = ETraceLevel::Summary;
    TSet<uint32> FocusedOwners;                 // set from the debugger (click an agent)
};

#if AI_TRACE_ENABLED
    #define AI_TRACE(Ctx, Lvl, Type, ...) \
        do { if ((Ctx).Trace.Wants(ETraceLevel::Lvl, (Ctx).Agent.Value)) \
                 (Ctx).Trace.RingFor((Ctx).Agent.Value).Write((Ctx).Tick, (Ctx).Agent.Value, ETraceType::Type, ETraceLevel::Lvl, ##__VA_ARGS__); } while (0)
    #define AI_TRACE_GLOBAL(Lvl, Type, ...) /* same, owner = 0 (global ring) */
#else
    #define AI_TRACE(...)        do {} while (0)
    #define AI_TRACE_GLOBAL(...) do {} while (0)
#endif
```

The recorder copies rings for the last 60 s into an `.aitrace` file on demand (bug hotkey) together with the recorded snapshots and ticket results needed for deterministic replay.

---

## 29. Tests: scenarios, properties, mock ports

Design: [../15-testing-quality/scenario-dsl.md](../15-testing-quality/scenario-dsl.md), [../15-testing-quality/property-and-fuzz-tests.md](../15-testing-quality/property-and-fuzz-tests.md), [../15-testing-quality/headless-sim-and-mock-ports.md](../15-testing-quality/headless-sim-and-mock-ports.md)

### Mock ports

```cpp
// AITests/Private/Mocks/MockPorts.h
class FMockPhysics final : public IAIPhysicsQuery
{
public:
    int32 LatencyTicks = 1;
    TFunction<FRayResult(const FRayRequest&)> RayFn = [](const FRayRequest&) { return FRayResult{}; };   // default: clear

    virtual FAITicket SubmitRays(FAgentIdx A, TConstArrayView<FRayRequest> Rays) override
    {
        const FAITicket T = Tickets->Alloc(A);
        Pending.Add({ T, TArray<FRayRequest>(Rays.GetData(), Rays.Num()), Now + LatencyTicks });
        return T;
    }
    virtual FAITicket SubmitSweep(FAgentIdx, const FVector3f&, const FVector3f&, float, uint16) override { return {}; }

    void Tick(FTickIndex Tick)
    {
        Now = Tick;
        for (int32 i = Pending.Num() - 1; i >= 0; --i)
        {
            if (Pending[i].Due > Tick) continue;
            TArray<FRayResult> Out; for (const FRayRequest& R : Pending[i].Rays) Out.Add(RayFn(R));
            Tickets->Complete(Pending[i].Ticket, Out.GetData(), Out.Num() * sizeof(FRayResult));
            Pending.RemoveAtSwap(i);
        }
    }
    FAITicketPool* Tickets = nullptr;
private:
    struct FP { FAITicket Ticket; TArray<FRayRequest> Rays; FTickIndex Due; };
    TArray<FP> Pending; FTickIndex Now = 0;
};
```

### Property test

```cpp
// AITests/Private/Properties/ReservationProperties.cpp
AI_PROPERTY_TEST(Reservations_NeverDoubleClaimed, 500 /*cases*/)
{
    FRandomOps Ops = Gen.ReservationOps(/*resources*/ 32, /*agents*/ 64, /*ops*/ 2000);
    FReservationTable Table(32);
    RunConcurrently(Ops, Table, /*threads*/ 8);                          // claim/renew/release/expire
    for (uint32 R = 0; R < 32; ++R) AI_CHECK(Table.OwnerCount(R) <= 1);
    AI_CHECK(Table.LeakedClaims(Ops.AliveOwners()) == 0);
}

AI_PROPERTY_TEST(Hfsm_ExitBalancesEnter, 300)
{
    const FHfsmProgram P = Gen.RandomProgram(/*states*/ 40, /*verbs*/ MockVerbs());
    FHfsmHarness H(P, MockPorts());
    H.Run(Gen.RandomEventStream(5000));
    AI_CHECK(H.EnterCount() == H.ExitCount() + H.ActiveTaskCount());
    AI_CHECK(H.OpenTickets() == 0);
}
```

### Scenario test

```cpp
// AITests/Private/Scenarios/Scenario_TwoMedics.cpp
AI_SCENARIO(TwoMedics_OnlyOneHeals, Seeds(64))
{
    FScenarioWorld W = Fixture::OpenField(Seed);
    const FSquadHandle Sq = W.SpawnSquad(TEXT("Military.Default"), 4, FVector3f::ZeroVector);
    W.ApplyWound(Sq[2], EWound::HeavyBleed);
    W.RunFor(10.0);

    EXPECT_ALWAYS(W, W.ClaimCount(EJobType::Heal, Sq[2]) <= 1);
    EXPECT_WITHIN(W, 4.0, W.IsBeingTreated(Sq[2]));
}

AI_SCENARIO(OpenGround_NoCrossingWithoutSmokeOrSuperiority, Seeds(128), WorldGenSeeds(16))
{
    FScenarioWorld W = Fixture::GeneratedTerrain(WorldSeed, Seed, ETerrainClass::OpenFields);
    const FSquadHandle Sq = W.SpawnSquad(TEXT("Military.Default"), 6, W.Poi(TEXT("WestEdge")));
    W.SpawnScriptedShooter(W.Poi(TEXT("EastRidge")), EShooterMode::SuppressAnyExposed);
    W.RunUntil([&] { return W.SquadMethodIs(Sq, TEXT("FixAndFlank")) && W.ElementArrived(Sq, 1); }, 300.0);

    EXPECT_NEVER(W, W.AnyMemberCrossesOpenInEnemyViewshed(Sq) && !W.SmokeActiveOnRoute(Sq) && W.FireSuperiority(Sq) < 0.3f);
}
```

`EXPECT_ALWAYS`, `EXPECT_NEVER`, `EXPECT_WITHIN` and `EXPECT_EVENTUALLY` register per-tick predicates with the harness; failures dump an `.aitrace` for the failing seed.

---

## 30. Sandboxed script hooks

Design: [../12-modding/scripting-sandbox.md](../17-modding/scripting-sandbox.md)

Mods can add logic only through narrow hooks, evaluated at low rate, with a time budget and access to the belief API only.

```cpp
// AICore/Public/Scripting/AIScriptHooks.h
enum class EScriptHook : uint8 { Consideration, Precondition, AbilityEffect, ALifeGoalScore, WorldEventHandler };

struct FScriptHookCooked
{
    EScriptHook Kind; uint32 ModId; uint32 FunctionRef;
    float MinIntervalSec;           // e.g. considerations at most 1 Hz, value cached in between
};

class IAIScriptVM                   // implemented by Lua or WASM backend
{
public:
    virtual ~IAIScriptVM() = default;
    virtual bool Call(uint32 FunctionRef, const FScriptArgs& In, FScriptResult& Out, uint64 InstructionBudget) = 0;
};

// Read-only view handed to scripts: beliefs and facts, never ground truth or ports.
struct FScriptBeliefView
{
    const uint8* Blackboard; const FBlackboardLayoutCooked* Layout;
    TConstArrayView<FTrack> Tracks;
    float Fact(FName Key) const;                   // lookup by name through the cooked layout
};
```

```cpp
// AICore/Private/Scripting/AIScriptHooks.cpp
float FScriptHookRunner::EvalConsideration(const FScriptHookCooked& H, FAgentIdx A, const FScriptBeliefView& View, FSimTime Now)
{
    FCachedValue& Cache = Cached.FindOrAdd(Key(H.FunctionRef, A));
    if (Now - Cache.Time < H.MinIntervalSec) return Cache.Value;          // low rate: never in hot loops

    if (FrameSpentUs >= FrameBudgetUs) { Stats.Skipped++; return Cache.Value; }   // budget exhausted: reuse last
    const uint64 Start = FPlatformTime::Cycles64();

    FScriptArgs In; In.SetView(View);
    FScriptResult Out;
    const bool bOk = Vm->Call(H.FunctionRef, In, Out, /*instructions*/ 20000);
    const float Us = float(FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Start) * 1000.0);
    FrameSpentUs += Us;

    if (!bOk || Us > PerCallBudgetUs)
    {
        Mods.ReportViolation(H.ModId, bOk ? TEXT("over time budget") : TEXT("script error"));
        if (Mods.ViolationCount(H.ModId) > 10) Mods.DisableHook(H);       // killed and logged
        return Cache.Value;
    }
    Cache = { FMath::Clamp(Out.Float(), 0.f, 1.f), Now };                // considerations are always [0..1]
    return Cache.Value;
}
```

Per-frame budget defaults: 0.3 ms total, 50 µs per call (see [../14-performance/performance-budgets.md](../16-performance/budgets.md)).

---

## Where to go next

- System designs: [../README.md](../README.md)
- Technical description of the whole layer: [../00-overview/technical-description.md](../00-overview/technical-description.md)
- Build order: [../15-roadmap/build-order.md](../20-roadmap/build-order.md)
