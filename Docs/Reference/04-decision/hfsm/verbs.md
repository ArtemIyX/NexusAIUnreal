---
title: Verbs (contract)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [hfsm-runtime.md, ../../01-core-runtime/tickets.md, ../../01-core-runtime/reservations-and-leases.md, ../../01-core-runtime/snapshot-and-commands.md]
related-adrs: [adr-0001, adr-0002]
---

# Verbs (contract)

## Purpose

A **verb** is the only native code that runs inside an HFSM task: an atomic capability ("move to a tactical point", "throw grenade", "play loop at slot"). Designers and mods compose verbs; programmers add verbs. This document defines the contract every verb must follow.

## Responsibilities / Non-goals

- **Responsible for:** Enter/Tick/Exit lifecycle, param layout, per-agent memory, ticket usage, reservation usage, command emission, trace.
- **Not responsible for:** deciding *whether* to act (utility/HTN), physical execution (ECS systems).

## Concepts

### Lifecycle

```
Enter(ctx, params, memory)        initialize memory, submit tickets, claim reservations, emit initial commands
Tick(ctx, params, memory) → status   Running | Succeeded | Failed   (may call ctx.WaitOn(ticket))
Exit(ctx, params, memory, reason)    ALWAYS called: release tickets, reservations, props, restore hands/stance policy
```

### Rules (non-negotiable)

1. **No world access except through ports** (`ctx.Ports`) and the snapshot. No UObjects, no UE world, no truth.
2. **No blocking.** Long work = ticket + `WaitOn`.
3. **Exit is total.** Every resource acquired in Enter/Tick is released in Exit for every exit reason (transition, interrupt, failure, LOD demotion, death).
4. **Commands carry intent IDs.** Completion is detected from snapshot flags echoing the intent ID — never from guessed timers.
5. **Deterministic.** Randomness only from `ctx.Rng` (seeded per agent).
6. **Bounded memory.** `sizeof(Mem)` declared; cooker sums along paths.
7. **Traceable.** Status changes and failure reasons go to `ctx.Trace`.

## Data

```cpp
// Sketch
enum class EVerbStatus : uint8 { Running, Succeeded, Failed };
enum class EExitReason : uint8 { Completed, Transition, Interrupt, Demotion, Death, Abort };

struct FVerbVTable {
    const char* Name;
    uint16 MemSize, MemAlign;
    FParamLayout Layout;                                  // cooked fields: name, type, offset
    uint32 Flags;                                         // HoldsReservations, UsesHands, NeedsTickets, FarCapable
    void        (*Enter)(FVerbCtx&, const void* P, void* M);
    EVerbStatus (*Tick) (FVerbCtx&, const void* P, void* M);
    void        (*Exit) (FVerbCtx&, const void* P, void* M, EExitReason);
};

#define AI_VERB(Name, ParamsT, MemT, Flags) \
    static FVerbAutoReg Reg_##Name(#Name, sizeof(MemT), alignof(MemT), ParamsT::Layout(), Flags, \
                                   &Name##_Enter, &Name##_Tick, &Name##_Exit)

struct FVerbCtx {
    uint32 Agent; float Dt;
    const FWorldSnapshot& Snap;
    uint8* Blackboard;
    FAIPorts& Ports;
    FTicketPool& Tickets;
    FCommandBuffer& Cmds;
    FReservationTable& Reservations;
    FRng& Rng;
    FWhyTrace& Trace;
    template<class T> T Read(const FAIParamCooked<T>& P) const;   // literal | blackboard | snapshot
    void WaitOn(FTicket T);
};
```

`VerbRegistryHash` = hash of all names + layouts + flags; stored in every cooked program.

## Runtime

### Example: MoveToTacticalPoint

```cpp
// Sketch
struct FMoveTP_Params { FTacticalQueryId Query; EAIGait Gait; EAIStance Stance;
                        EAIPathCostProfile Cost; EAIArrivePose Pose; FAIParamCooked<float> AcceptRadius; };
struct FMoveTP_Mem { enum class Ph : uint8 { Query, Path, Moving } P; FTicket T; FVector3f Goal;
                     FReservation Res; uint32 IntentId; float Stuck; };

static void MoveToTacticalPoint_Enter(FVerbCtx& C, const void* P_, void* M_) {
    auto& P = *(const FMoveTP_Params*)P_; auto& M = *(FMoveTP_Mem*)M_;
    M = {};
    M.T = C.Ports.Tactical->Submit(C.Agent, P.Query, C.Blackboard);
    M.P = FMoveTP_Mem::Ph::Query; C.WaitOn(M.T);
}

static EVerbStatus MoveToTacticalPoint_Tick(FVerbCtx& C, const void* P_, void* M_) {
    auto& P = *(const FMoveTP_Params*)P_; auto& M = *(FMoveTP_Mem*)M_;
    switch (M.P) {
    case FMoveTP_Mem::Ph::Query: {
        if (!C.Tickets.IsReady(M.T)) return EVerbStatus::Running;
        auto* R = C.Tickets.Result<FTacticalQueryResult>(M.T); C.Tickets.Release(M.T);
        for (const auto& Cand : R->Ranked)
            if (C.Reservations.TryClaim(Cand.PointId, C.Agent, 120, M.Res)) { M.Goal = Cand.Pos; break; }
        if (!M.Res.IsValid()) { C.Trace.Fail("no reservable point"); return EVerbStatus::Failed; }
        M.T = C.Ports.Nav->FindPath(C.Agent, C.Snap.Pos(C.Agent), M.Goal, P.Cost);
        M.P = FMoveTP_Mem::Ph::Path; C.WaitOn(M.T); return EVerbStatus::Running;
    }
    case FMoveTP_Mem::Ph::Path: {
        if (!C.Tickets.IsReady(M.T)) return EVerbStatus::Running;
        auto* Path = C.Tickets.Result<FNavPathResult>(M.T);
        if (!Path->bFound) { C.Tickets.Release(M.T); return EVerbStatus::Failed; }
        M.IntentId = C.Cmds.MoveAlong(C.Agent, Path->Handle, P.Gait, P.Stance, P.Pose);
        C.Tickets.Release(M.T); M.P = FMoveTP_Mem::Ph::Moving; return EVerbStatus::Running;
    }
    case FMoveTP_Mem::Ph::Moving: {
        C.Reservations.Renew(M.Res);
        if (C.Snap.Arrived(C.Agent, M.IntentId)) return EVerbStatus::Succeeded;
        if (C.Snap.PathBlocked(C.Agent, M.IntentId)) return EVerbStatus::Failed;
        M.Stuck = C.Snap.Speed(C.Agent) < 0.2f ? M.Stuck + C.Dt : 0.f;
        return M.Stuck > 2.f ? EVerbStatus::Failed : EVerbStatus::Running;
    }}
    return EVerbStatus::Failed;
}

static void MoveToTacticalPoint_Exit(FVerbCtx& C, const void*, void* M_, EExitReason) {
    auto& M = *(FMoveTP_Mem*)M_;
    if (M.T.IsValid()) C.Tickets.Release(M.T);
    C.Reservations.Release(M.Res);
    if (M.IntentId) C.Cmds.StopMove(C.Agent, M.IntentId);
}
AI_VERB(MoveToTacticalPoint, FMoveTP_Params, FMoveTP_Mem, VF_HoldsReservations | VF_NeedsTickets);
```

### Composition patterns

- **Ensure-style verbs** (`EnsureHands`, `EnsureStance`) are inserted automatically by the cooker when a state declares a requirement.
- **Long actions** = internal phase machine in verb memory, each phase waiting on a ticket or snapshot flag.
- **Concurrent verbs** on one state (e.g. `MoveToTacticalPoint` + `ScanSector`) are normal.

## Interfaces

- Ports: Physics, Nav, World, Tactical (TQS), Movement, Inventory, Weapon, Sounds.
- Snapshot flags: `Arrived`, `PathBlocked`, `InTraversal`, `StanceReached`, `WeaponReady`, `CanFire`, `HandsState`, `AnimEvent`.

## Parameters

| Parameter | Default |
|---|---|
| Default reservation lease | 120 ticks (renewed each tick) |
| Stuck timeout | 2 s |
| Max verb memory | 256 B (warn), 1 KB (error) |

## Budgets

Verb tick ≤ 1–2 µs typical; heavy work goes to tickets.

## Failure modes & fallbacks

| Failure | Behaviour |
|---|---|
| Ticket never completes | Ticket starvation detector; verb timeout → Failed |
| Stale entity in params | Failed with reason |
| Exit not releasing | Caught by property tests (leak detection) |

## Debugging

Trace per verb: Enter/Exit with reason, phase changes, tickets with latency, failures with reason string.

## Tests & KPIs

- L1 component tests with mock ports for every verb: success path, failure path, interrupt at every phase (Exit releases everything).
- Property: random interruptions never leak tickets/reservations.
- KPI: verb failure rate by reason.

## Modding

Mods can't add verbs natively; they compose verbs. Script-backed "custom effect" verbs exist (`RunScriptEffect`) with time budgets.

## Open questions

- Should verbs be allowed to post squad jobs directly (current: only through `PostJob`/`Callout` verbs).

## See also

`verb-catalogue.md`, `hfsm-runtime.md`, `../../01-core-runtime/tickets.md`, `../../08-movement-animation/intents-and-body-channels.md`
