---
title: Job board and claims
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../01-core-runtime/reservations-and-leases.md
  - squads-and-elements.md
  - ../04-decision/utility/utility-ai.md
related-adrs:
  - ../00-overview/decisions/adr-0003-htn-for-squads.md
---

# Job board and claims

## Purpose

The job board turns squad intent into individual work **without double work**. The classic bug
"two medics run to heal the same teammate" is a **missing reservation**, not a utility bug. Every
coordinated action (heal, suppress, throw grenade, cover sector, guard duty, rescue) is a **job**
with a maximum number of claimants and a lease.

The same mechanism serves combat squads, packs, POI duty rosters (daily life) and platoon-level
squad jobs.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Store jobs per scope (squad, POI, platoon, faction) | Deciding *which* jobs exist (HTN, sensors, rosters do) |
| Score candidates and allocate claims (single writer) | Executing jobs (HFSM subtrees) |
| Leases, heartbeats, expiry, re-posting | Physical reservations of points (reservation table) — but shared API |
| Report job status back to the poster | |

## Concepts

| Term | Meaning |
|---|---|
| Job | `{type, target, scope, maxClaimants, priority, requirements, expiry}` |
| Claim | Agent ↔ job binding with a lease |
| Lease | Time-bounded claim, renewed by heartbeat from the executing verb |
| Allocator | Single-writer per scope; runs on squad/POI tick or on event |
| Bid | Utility score of an agent for a job |
| Scope | Squad, POI (duty roster), platoon (squad-level jobs), faction (task board) |

### Typical job types

| Scope | Jobs |
|---|---|
| Squad (combat) | `Heal(X)`, `Revive(X)`, `Suppress(T, duration, ammo)`, `Cover(sector)`, `Overwatch(exits)`, `ThrowGrenade(T)`, `ThrowSmoke(point)`, `Flank(side)`, `Bound(point)`, `Rescue(X)`, `RearSecurity(dir)`, `CounterSnipe`, `Spot`, `PickUpWeapon` |
| Squad (CQB) | `EnterRoom(R, First/Second)`, `StackUp(slot)`, `HoldAngle(door)` |
| Pack | `EncircleSlot(i)`, `Harass`, `Lunge` (token-gated) |
| POI (daily life) | `Guard(post)`, `Patrol(route)`, `RadioWatch`, `ShiftChange` |
| Platoon | `HoldArea`, `SupportByFire(obj)`, `Reinforce`, `CutOffRetreat` |

## Data

```cpp
// Sketch
struct FJob {
    uint32 JobId; uint16 Type; uint8 Scope; uint8 MaxClaimants;
    uint8  Priority;              // urgency class; emergency jobs pre-empt
    FTargetRef Target;
    uint32 Requirements;          // condition bytecode: HasMeds, HasSmoke, WeaponClass...
    uint32 PostedTick, ExpiryTick;
    uint32 PosterId;              // squad/POI/platoon
    uint8  ClaimCount;
    uint32 Claimants[4];
    EJobState State;              // Open, Claimed, Done, Failed, Expired
};

struct FClaim { uint32 Agent; uint32 JobId; uint32 LeaseUntilTick; float Bid; };
```

## Runtime

```
Post:       HTN operator / sensor / roster  → Board.Post(job)
Bid:        candidate agents' utility scores the job (role match, distance, suitability,
            *my safety*, personality, current load)
Allocate:   single writer (scope tick): greedy best-match or small auction per job,
            respecting MaxClaimants and agent one-claim-per-category rules
Execute:    agent's utility picks DoJob(job) inside its Combat/SquadJob bucket
            (it may still choose survival over the job!)
Heartbeat:  executing verb renews lease every tick it runs
Expire:     no heartbeat → claim dropped → job re-opened (or failed after N reposts)
Report:     Done / Failed(reason) → poster updates world state → replan if needed
```

### Rules that make it robust

1. **Claims are constraints, bids are preferences.** No weight value can exceed `MaxClaimants`.
2. **One active claim per agent per category** (can't both suppress and heal).
3. **Verb `Exit` always releases** claims and reservations (see verbs doc).
4. **Leases** cover deaths, stuck agents, pinned agents — the job returns to the board.
5. **Refusal is allowed:** a wavering agent (morale) refuses with a bark; job returns; HTN sees
   `LowCompliance`.
6. **Emergency jobs** (`Rescue`, `HandleGrenade`) pre-empt normal ones for eligible agents.

### Example: the "two medics" case

`MemberWounded(Second)` → sensor posts `CasualtyCare(Second, maxClaimants=1)`. Both Lead and
Point bid; under fire, bids include `MySafety` and drop below threshold → nobody claims while
the wound is light. When it is heavy, the best-scored agent claims; the other cannot.

## Interfaces

| Direction | Data |
|---|---|
| In | Posts from HTN operators, squad sensors, rosters, platoon, faction task board |
| In | Bids from member utility evaluation |
| Out | `AssignedJob` blackboard key, claim events, job status to poster |
| Shared | Reservation table (points, doors, nav links) uses the same lease mechanics |

## Parameters

| Parameter | Default | Range | Unit |
|---|---|---|---|
| Lease length | 1.0 | 0.3–5 | s |
| Max reposts before Failed | 3 | 1–10 | count |
| Min bid to claim | 0.15 | 0–0.5 | score |
| Allocator rate (if no events) | 2 | 1–10 | Hz |
| Orphan job alert | 10 | 3–60 | s |

## Budgets

Allocator + leases: ≤ 0.1 ms avg / 0.3 ms peak on AI thread for all near scopes. Board storage
fixed pools per scope (64 jobs per squad scope).

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Nobody bids above threshold | Job stays open; poster sees `OrphanJob` after timeout → replan |
| Claimant dies | Lease expiry re-opens job |
| Pool exhausted | Lowest-priority open jobs evicted, logged |
| Conflicting jobs (same target) | Poster dedupes by `(type, target)` key |

## Debugging

Job board view per scope: jobs, bids per candidate (with utility breakdown), claimants, lease
timers, history. Anomaly detectors: leaked claim, orphan job, double claim (must be zero).

## Tests & KPIs

- Property test: `ClaimCount ≤ MaxClaimants` under random concurrent ops.
- Property test: no leaked claims after random interrupt streams (Exit balance).
- Scenario `TwoMedics_OnlyOneHeals` (see testing docs).
- KPIs: orphan job rate, average claim latency, refusal rate.

## Modding

New job types are data (requirements, maxClaimants, priority, HFSM subtree handler). Mods can
inject jobs from HTN methods and daily-life rosters.

## Open questions

- Auction vs greedy: is the small Hungarian matching worth it for squads of 8? (Profile first.)

## See also

- [Reservations and leases](../01-core-runtime/reservations-and-leases.md)
- [Attack tokens and targeting](attack-tokens-and-targeting.md)
- [Squads and elements](squads-and-elements.md)
