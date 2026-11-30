---
title: Reservations and leases
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [tickets.md, threading-and-frame-timeline.md, ../05-squads-factions/job-board-and-claims.md]
related-adrs: [adr-0011-constraints-not-weights]
---

# Reservations and leases

## Purpose

Many AI resources must not be used by two agents at once: cover points, activity slots, nav links (doors, ladders, vaults), stack-up positions, escape points, shelter capacity, job claims, attack tokens, fire lanes. The **reservation table** provides a single, thread-safe mechanism for all of them, with **leases** that expire automatically so a dead or stuck agent never blocks a resource forever.

This is the structural fix for the "two medics heal the same guy" class of bugs: exclusivity is a constraint, not a weight.

## Responsibilities / Non-goals

**Responsibilities**: claim / renew / release / expire; capacity per resource; owner validation; lock-free claims from parallel jobs.
**Non-goals**: deciding *who should* get a resource (that's utility, allocators, TQS).

## Concepts

| Term | Meaning |
|---|---|
| **Resource key** | `{Kind, Id}` — e.g. `{CoverPoint, 48211}`, `{NavLink, 9001}`, `{Job, 77}`, `{Shelter, POI 12}` |
| **Capacity** | Max simultaneous claimants (1 for cover points, N for shelters, maxClaimants for jobs) |
| **Claim** | `{Owner handle, Lease expiry tick, Priority}` |
| **Lease** | Time-limited claim; must be renewed by the owner while used |
| **Release** | Explicit end of claim (always done in verb `Exit`) |
| **Expiry** | Automatic release when lease runs out (backstop) |

### Resource kinds

| Kind | Capacity | Typical lease | Claimed by |
|---|---|---|---|
| CoverPoint | 1 | 2 s, renewed while moving/occupying | `MoveToTacticalPoint`, cover verbs |
| ActivitySlot | 1 | Activity duration + margin; suspended lease on interrupt | Daily life |
| NavLink | 1 (door, ladder, vault) | Traversal duration + 1 s | Path follower / traversal |
| StackPosition | 1 | Until breach done | `StackUp` |
| EscapePoint | 1 (soft) | 3 s | `EscapeHazard` |
| Shelter | N | Emission duration | `SeekShelter` |
| Job | `maxClaimants` | Heartbeat 1–3 s | Job allocator |
| AttackToken | N per target | Push duration | Utility push option |
| FireLane | 1 per lane segment | While maneuvering | Fire control |

## Data

```cpp
// Sketch
struct FResKey   { uint8 Kind; uint32 Id; };
struct FClaim    { FEntityHandle Owner; uint32 ExpiryTick; uint8 Priority; };
struct FReservation { FResKey Key; uint16 ClaimIndex; uint32 Generation; };   // handle returned to owner

class FReservationTable
{
    struct FEntry
    {
        std::atomic<uint32> Version;          // optimistic concurrency
        uint8  Capacity;
        uint8  Count;
        FClaim Claims[4];                      // inline; large-capacity kinds use overflow pool
    };
    TConcurrentHashMap<FResKey, FEntry> Entries;   // lock-free open addressing
public:
    bool TryClaim(FResKey K, FEntityHandle Owner, uint32 LeaseTicks, uint8 Prio, FReservation& Out);
    bool Renew(const FReservation& R, uint32 LeaseTicks);
    void Release(const FReservation& R);
    void ExpireTick(uint32 NowTick);           // AI thread, start of tick
    bool IsClaimed(FResKey K) const;           // TQS NotReserved filter
    uint8 FreeCapacity(FResKey K) const;
};
```

## Runtime

### Claim (lock-free)

1. Read entry version and count.
2. If `Count < Capacity` (and no claim by this owner), CAS a new version with the claim appended.
3. On CAS failure retry (bounded, 4 attempts) — contention is rare because the TQS already filters claimed resources.

### Priority preemption (optional per kind)

Some kinds allow higher-priority claims to preempt lower ones (e.g. Emergency escape point vs normal cover). The preempted owner sees its reservation invalid on next renew → verb reacts (pick next candidate).

### Leases and renewal

- Owners renew while they still need the resource (verbs call `Renew` in `Tick`).
- `ExpireTick` runs once per AI tick (serial) and removes expired claims.
- **`Exit` always releases** — leases are only the backstop for crashes, bugs and stale handles.

### Owner validation

Claims hold generation-safe handles. `ExpireTick` also drops claims whose owner no longer resolves (dead, despawned, tier-changed and not re-bound).

### Suspended leases

Interrupted activities keep their slot via a **suspended lease** (longer expiry, resumable). If the agent does not resume within the window, the slot frees.

## Interfaces

| Read by | Written by |
|---|---|
| TQS `NotReserved` filter, job allocator, activity scheduler, path follower, debug | Verbs, allocators, traversal, hazard escape, daily life |

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| `Res.DefaultLeaseTicks` | ticks | 120 (2 s) | 30–600 |
| `Res.CasRetries` | attempts | 4 | 1–16 |
| `Res.Capacity` | entries | 32768 | 8192–131072 |
| `Res.SuspendedLeaseSec` | s | 60 | 10–300 |

## Budgets

TryClaim/Renew/Release < 100 ns uncontended. `ExpireTick` < 0.05 ms per tick (incremental sweep over a timing wheel).

## Failure modes & fallbacks

| Failure | Behavior |
|---|---|
| Table full | Claim fails; verb picks fallback (no reservation ⇒ only for soft kinds); counter + anomaly |
| Owner died holding claim | Released at next `ExpireTick` (owner resolve fails) |
| Verb forgot to release | Lease expiry; **leaked reservation detector** logs owner + verb |
| Double claim attempt by same owner | Returns existing reservation |

## Debugging

- Overlay: lines from agents to their reserved cover points / slots / links; color by kind.
- Inspector: per-agent held reservations with expiry.
- Anomaly detector: `LeakedReservation` (claim held by agent not in a state that should hold it).

## Tests & KPIs

- Property (`Reservations_NeverDoubleClaimed`): random concurrent claim/renew/release/expire from N threads ⇒ `Count ≤ Capacity` always, no leaks after owners exit.
- Scenario: two medics — `ClaimCount(Heal, X) ≤ 1` always.
- KPI: leaked reservations per hour (target 0), claim contention rate.

## Modding

Mods can define new resource kinds for their smart objects/activities by data (capacity, default lease). They cannot change the claim algorithm.

## Open questions

- Should fire lanes be represented as reservations or as a separate geometric structure (capsules) queried by fire control?

## See also

[Job board and claims](../05-squads-factions/job-board-and-claims.md) · [Attack tokens](../05-squads-factions/attack-tokens-and-targeting.md) · [Tickets](tickets.md) · [Activities and smart objects](../13-daily-life/activities-and-smart-objects.md)
