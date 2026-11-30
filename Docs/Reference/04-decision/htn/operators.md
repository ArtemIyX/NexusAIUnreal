---
title: HTN operators
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [squad-htn.md, ../../05-squads-factions/job-board-and-claims.md]
related-adrs: [adr-0003]
---

# HTN operators

## Purpose

Catalogue and contract of **primitive squad operators**: the orders a plan can contain. Operators change what members are told to do; they never move bodies.

## Responsibilities / Non-goals

- **Responsible for:** operator contract (Start/Update/Abort, effects, invariants, params), the standard operator set.
- **Not responsible for:** individual execution (verbs).

## Concepts

### Contract

```cpp
// Sketch
enum class EOpStatus : uint8 { Running, Succeeded, Failed };
struct FOperatorVTable {
    const char* Name; FParamLayout Layout; uint16 MemSize;
    void      (*Start) (FSquadCtx&, const void* P, void* M);
    EOpStatus (*Update)(FSquadCtx&, const void* P, void* M);
    void      (*Abort) (FSquadCtx&, const void* P, void* M);   // ALWAYS called on replan: withdraw jobs, release
};
```

- **Effects** (bytecode): applied to the simulated world state during planning.
- **Invariant** (bytecode): must hold while running; break → replan.
- **Precondition** (bytecode): checked at planning and at start.
- Non-blocking operators succeed right after issuing orders; `WaitUntil` blocks.
- `Abort` withdraws posted jobs and releases squad-level reservations (same "Exit is total" rule as verbs).

## Data: standard operators

### Structure and roles

| Operator | Params | Effect |
|---|---|---|
| `SplitElements` | Rule (by weapon, health, role), element count | Forms fire teams |
| `AssignRole` | Element/member, role | Writes `Role` to blackboards |
| `SetSector` | Element, sector (bearing, width) or area | Writes `Sector` |
| `SetFormation` | Formation (column, file, wedge, line), spacing | Formation slots |
| `SetRallyPoint` | TQS query | Writes `RallyPoint` |
| `MergeElements` | — | Back to one element |

### Movement

| Operator | Params | Notes |
|---|---|---|
| `MoveElement` | Element, TQS query, cost profile, gait, select mode (DistinctSpaced) | Posts move jobs with assigned points. **Rejects exposed routes in contact without smoke/superiority** (hard rule) |
| `BoundElement` | Element, query | One bound |
| `PeelBack` | Elements, query | Withdrawal bounds |
| `HoldPosition` | Element, positions | Hold jobs |

### Fire and support

| Operator | Params |
|---|---|
| `SupportByFire` | Element, target cluster, rate (sustained/rapid), ammo budget |
| `ShiftFire` / `LiftFire` | Element, new allowed sectors / cease |
| `Suppress` | Element, target area, duration |
| `SmokeScreen` | Placement query (wind-aware), timing |
| `ThrowGrenadeJob` | Target, maxClaimants=1 |
| `CounterSnipeJob` | Sniper track, DMR holder |

### Jobs and sync

| Operator | Params |
|---|---|
| `PostJob` | Type, target, element, maxClaimants, lease |
| `WaitUntil` | Condition bytecode, timeout |
| `PhaseLine` | Event name (platoon sync) |
| `Observe` | Element, area, duration |

### Communication / escalation

| Operator | Params |
|---|---|
| `Callout` | Type, loudness (quiet during stack-up) |
| `RequestSupport` | Type (reinforce, medevac), to faction/platoon |
| `Rally` | Leader rally attempt |
| `CommitReserve` | Platoon reserve |
| `MarkCleared` | Room/area (cleared map) |
| `PickNextRoom` | Room graph BFS + particle weight + chokepoint value |

## Runtime

Operator `Update` runs on squad tick. Effects simulated only at planning time. Invariants checked every update.

Example (sketch):

```cpp
// Sketch
struct FPostJob_P { EJobType Type; FTargetRef Target; uint8 Element; uint8 MaxClaimants; uint16 LeaseTicks; };
struct FPostJob_M { FJobId Job; };
static void PostJob_Start(FSquadCtx& S, const void* P_, void* M_) {
    auto& P = *(const FPostJob_P*)P_; auto& M = *(FPostJob_M*)M_;
    M.Job = S.Jobs.Post(P.Type, S.Resolve(P.Target), S.ElementMask(P.Element), P.MaxClaimants, P.LeaseTicks);
}
static EOpStatus PostJob_Update(FSquadCtx&, const void*, void*) { return EOpStatus::Succeeded; } // non-blocking
static void PostJob_Abort(FSquadCtx& S, const void*, void* M_) { S.Jobs.Withdraw(((FPostJob_M*)M_)->Job); }
```

## Interfaces

Job board, squad blackboard, member blackboards, TQS service, comms (callouts/radio), platoon layer.

## Parameters

| Parameter | Default |
|---|---|
| Default job lease | 6 s (renewed by claimant) |
| WaitUntil default timeout | 30 s |

## Budgets

Operators are cheap (≤ 5 µs update); TQS work is ticketed.

## Failure modes & fallbacks

Timeouts fail the step → replan. Abort is mandatory and tested.

## Debugging

Plan view shows operator status, posted jobs and their claimants, invariant values.

## Tests & KPIs

- Component tests per operator with mock squad.
- Property: Abort withdraws all jobs posted by that step.

## Modding

New operators need C++ (registry hash protects domains). Domains compose existing operators.

## Open questions

- Should `MoveElement` support per-member different cost profiles.

## See also

`squad-htn.md`, `domains/*`, `../../05-squads-factions/job-board-and-claims.md`
