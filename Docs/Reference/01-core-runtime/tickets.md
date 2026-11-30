---
title: Tickets (asynchronous query results)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [ports-and-contracts.md, threading-and-frame-timeline.md, determinism-and-rng.md]
related-adrs: [adr-0001-ports-and-async-tickets]
---

# Tickets

## Purpose

Every asynchronous request from the AI (rays, sweeps, paths, bounded Dijkstra, TQS queries, grenade arcs) returns a **ticket**. A ticket is a small handle that the requester stores and checks on later ticks. Tickets make all world queries non-blocking, batchable and deterministic, and let agents "sleep" cheaply while waiting.

## Responsibilities / Non-goals

**Responsibilities**
- Allocate, complete, read and release tickets safely across threads.
- Store result payloads in a slab until released.
- Wake waiting agents when a ticket completes.
- Provide generation safety so a stale ticket never reads someone else's result.

**Non-goals**
- Tickets don't schedule the work (the port's batch scheduler does).
- Tickets don't retry; callers decide.

## Concepts

```
Free ──Alloc (AI thread)──► Pending ──Complete (port thread)──► Ready ──Release (AI thread)──► Free
                               └──Cancel (AI thread)──► Cancelled ──(port completes)──► Free (result discarded)
```

- **Ticket** = `{Index, Generation}`.
- **Wake queue** — MPSC queue of agent IDs whose ticket became ready.
- **WaitOn** — a verb marks the agent as waiting on a ticket; the HFSM skips the agent until the ticket is ready or an event arrives.

## Data

```cpp
// Sketch
struct FTicket { uint32 Index = 0; uint32 Gen = 0; bool IsValid() const { return Index != 0; } };

enum class ETicketState : uint8 { Free, Pending, Ready, Cancelled };

class FTicketPool
{
    struct FSlot
    {
        std::atomic<uint8> State;     // ETicketState
        uint32 Gen;
        uint32 Agent;                 // requester (for wake queue)
        uint32 ResultOffset, ResultSize;
        uint16 Kind;                  // Rays, Path, Dijkstra, Tqs, ...
        uint32 SubmitFrame, CompleteFrame;
    };
    TArray<FSlot> Slots;              // fixed capacity, index 0 reserved
    FResultSlab   Slab;               // ring/linear arena for payloads
    TArray<uint32> FreeList;          // AI thread only
public:
    TMpscQueue<uint32> WakeQueue;

    FTicket Alloc(uint32 Agent, uint16 Kind);                              // AI thread
    void    Complete(FTicket T, const void* Data, uint32 Size);            // port / job thread
    bool    IsReady(FTicket T) const;                                       // any
    template<class TResult> const TResult* Result(FTicket T) const;         // AI thread, Ready only
    void    Release(FTicket T);                                             // AI thread
    void    Cancel(FTicket T);                                              // AI thread
};
```

### Result payloads

| Kind | Payload |
|---|---|
| Rays | `TArray<FRayHit>` in request order |
| Path | `FPathResult` + corridor handle (owned by nav service, released with ticket) |
| Dijkstra | Poly→cost map (compact, bounded) |
| Tqs | `FTacticalQueryResult` (ranked candidates, debug data if traced) |
| MaterialStack | Penetration stack |

## Runtime

### Allocation and completion

```cpp
// Sketch — AI thread
FTicket T = Ports.Physics->SubmitRays(AgentId, Rays, EQueryPriority::Engaged);
Ctx.WaitOn(T);    // sets agent WaitTicket; HFSM skips agent until ready or event

// Port side (query phase on a worker)
void FBox3DQueryService::RunBatch(FBatch& B)
{
    for (FRequest& R : B.Requests)
    {
        TArray<FRayHit, TInlineAllocator<16>> Hits;
        CastAll(R, Hits);
        Tickets.Complete(R.Ticket, Hits.GetData(), Hits.Num() * sizeof(FRayHit));
    }
}
```

`Complete` writes the payload into the slab, sets the slot to `Ready` with a release-store, and pushes the agent ID into the wake queue.

### Processing completions deterministically

At the start of each AI tick:
1. Drain the wake queue into a local array.
2. **Sort by ticket index** (not arrival order) — see [determinism](determinism-and-rng.md).
3. Mark agents runnable.

### Waiting and events

A waiting agent is skipped by the HFSM tick unless:
- its ticket is ready, or
- it has pending events (damage, grenade, job assigned) — events always run the agent (interrupts work while waiting).

### Cancellation

Verb `Exit` must cancel/release every ticket it owns. If the port completes a cancelled ticket, the result is discarded and the slot returns to `Free`. This is the "Exit releases everything" rule shared with [reservations](reservations-and-leases.md).

### Generation safety

`Release` increments `Gen`. Reading a ticket whose generation does not match returns "not ready / invalid", never wrong data.

## Interfaces

| Reads | Writes |
|---|---|
| Requests from AI systems | Results to slab, wake queue |

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| `Tickets.Capacity` | tickets | 8192 | 2048–32768 |
| `Tickets.SlabBytes` | bytes | 4 MB | 1–16 MB |
| `Tickets.LeakWarnFrames` | frames | 600 | 120–3600 |
| `Tickets.StarvationWarnMs` | ms | 200 | 50–1000 |

## Budgets

- Alloc/Release: < 50 ns; Complete: < 200 ns + payload copy.
- Wake processing: < 0.05 ms per tick at peak.
- Memory: capacity × 32 B + slab.

## Failure modes & fallbacks

| Failure | Behavior |
|---|---|
| Pool exhausted | `Alloc` returns invalid; port submit fails; caller falls back (e.g. TQS emergency path uses reserve slots); counter |
| Slab full | Oldest background-priority pending requests cancelled; emergency reserve kept |
| Ticket leaked (never released) | Leak detector after `LeakWarnFrames` logs owner agent + verb; dev-build assert |
| Starvation (pending too long) | Anomaly `TicketStarvation`; verbs time out and fail gracefully |

## Debugging

- Trace: `TicketSubmit` (kind, priority, agent, frame), `TicketDone` (latency).
- Inspector: open tickets per agent with age and owning verb.
- Pool stats overlay: occupancy, slab use, p50/p99 latency by kind and priority.

## Tests & KPIs

- Property (random alloc/complete/cancel/release from N threads): no double completion, no stale reads, no leaks after verb exits.
- Property: verbs interrupted at any point release all tickets (`Hfsm_ExitAlwaysBalancesEnter`).
- KPI: open tickets per agent (target ≤ 3), leaks per hour (target 0).

## Modding

Mod scripts never receive raw tickets; script query helpers are synchronous over cached data or return results through callbacks managed by the sandbox.

## Open questions

- Separate slabs per kind to avoid fragmentation from large TQS debug payloads?

## See also

[Ports](ports-and-contracts.md) · [Threading](threading-and-frame-timeline.md) · [Verbs](../04-decision/hfsm/verbs.md) · [TQS service](../06-spatial-reasoning/tqs/service-batching-cache.md)
