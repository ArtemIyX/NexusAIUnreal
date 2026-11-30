---
title: Squad HTN
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../decision-stack-overview.md, operators.md, doctrine.md, ../../05-squads-factions/job-board-and-claims.md, ../../01-core-runtime/condition-vm.md]
related-adrs: [adr-0003]
---

# Squad HTN

## Purpose

The squad (and pack, and platoon) planner. Chooses **which tactic** the group uses and decomposes it into **orders**: roles, sectors, jobs, synchronization points. Individuals execute orders through utility + HFSM, keeping authority over their own survival.

## Responsibilities / Non-goals

- **Responsible for:** squad world state, sensors, decomposition, plan execution with phases/sync points, replanning, method commitment, method utility scoring, doctrine application.
- **Not responsible for:** moving bodies (individuals do), perception, combat micro (aim).

## Concepts

### HTN in one paragraph

A **compound task** ("EngageEnemy") has ordered **methods** (recipes) with preconditions; each method lists subtasks (compound or **primitive**). The planner starts from the root, picks the first valid (or best-scored) method, replaces the compound with its subtasks while simulating primitive **effects** on a copy of the world state, and backtracks on failure. Output: a list of primitives (the plan) + the **method trace**.

### HTN vs GOAP (why HTN here)

GOAP searches backward through action effects — flexible but costly and hard to control. HTN searches forward through authored recipes — predictable, cheap, designer-controlled. Squad tactics are known recipes → HTN. GOAP is used for open-ended sandbox goals.

### Primitives are orders, not actions

Primitive operators post jobs, assign roles/sectors, request TQS, issue callouts, or wait for conditions. They never move bodies. See `operators.md`.

### Parallelism: phases + sync points

Plans are sequences. Most operators are **non-blocking** (they post orders and return). `WaitUntil` operators are **sync points**. This gives parallel group behaviour without a partial-order planner.

### Squad world state

```cpp
// Sketch — cooked from SquadWorldStateSchema asset
struct FSquadWorldState {
    uint64 Flags;          // EnemyKnown, EnemyUnaware, EnemyInBuilding, FlankRouteExists, HaveAmbushPoint,
                           // HaveSmoke, HaveGrenades, HaveFlashbang, LeaderAlive, UnderFire, MemberDown,
                           // EnemyLost, RouteBlockedByHazard, Stalemate, LowCompliance, CoveredApproachExists...
    float  Values[32];     // ForceRatio, AvgHealth, AvgAmmo, Morale(SquadMorale), ThreatDistance, RangeBand,
                           // FireSuperiority, SquadExposure, TimeInContact, Casualties, DangerAtEntrances...
    uint8  Elements[8];    // fire team per member
};
```

Filled by **sensors** (small functions) from merged squad knowledge, TQS facts, inventory snapshot, influence maps, player profile, morale. Copy is cheap (≈ 200 B).

## Data

```cpp
// Sketch — cooked domain
struct FHtnCompound  { uint16 FirstMethod, NumMethods; };
struct FHtnMethod    { uint32 Precondition;                    // bytecode over FSquadWorldState
                       uint16 FirstSubtask, NumSubtasks;
                       uint16 FirstConsideration, NumConsiderations;   // optional utility scoring
                       uint16 MinDurationTicks, CooldownTicks; uint8 Priority; uint16 InjectionOrder; };
struct FHtnSubtask   { uint8 Kind; uint16 Index; };            // Compound | Primitive
struct FHtnPrimitive { uint16 OperatorId; uint32 ParamOffset;
                       uint32 Precondition, Effects, Invariant; };
struct FHtnPlan      { TArray<uint16, TFixedAllocator<64>> Steps; FMethodTrace Trace; uint16 Current; };
```

## Runtime

### Planner

- Iterative DFS with explicit stack, copy-on-write world state.
- Method choice: among methods whose precondition holds, **highest priority** first; within equal priority, **utility score** (considerations + doctrine weights + player-profile modifiers) with commitment bonus for the current method.
- Budget: decomposition steps (default 256), recursion depth cap (16). Over budget → use best partial or fallback method.

### Execution

```
Each squad tick (1–2 Hz, plus on trigger):
  update sensors → world state
  if replan trigger → plan; compare method traces (commitment)
  run current step operator:
     Start → Update → Success/Fail; Invariant checked every update
  advance on Success; replan on Fail or invariant break
```

### Replanning and commitment

- **Triggers:** new threat, casualty, leader killed, step failed, invariant broken, large world-state change, refusal (`LowCompliance`), periodic check (~3 s).
- **Commitment:** new plan replaces current only if its method trace is **lexicographically higher priority** or the current plan is invalid. Methods declare min duration and cooldown (no Assault ↔ Retreat thrash).

### Squad ↔ individuals

```
HTN writes: Role, Sector, Element, Jobs  →  utility reads (DoJob, role considerations)
Individuals report: JobProgress, JobFailed(reason), CantReach, Suppressed, Refused  →  sensors
```

### Communication constraint

Orders reach members via callouts/radio (latency, range, masking). Unreached members act on their own utility. Leader death → 2–5 s confusion, morale hit, succession, replan.

### Packs and platoons

Same runtime, different domains (`domains/platoon.md`, creature pack domains in `../../11-creatures/` docs).

## Interfaces

| In | Out |
|---|---|
| Squad knowledge, member reports, morale, TQS facts, intel, doctrine | Jobs, roles, sectors, callouts, TQS requests, platoon reports |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Squad tick | 1.5 Hz | 0.5–2 |
| Periodic replan check | 3 s | 1–10 s |
| Decomposition budget | 256 | 64–1024 |
| Leader-death confusion | 3 s | 0–8 s |
| Method commitment bonus | 0.2 | 0–0.5 |

## Budgets

≤ 50 µs per plan typical; ~0.3 ms average for ~20 near squads.

## Failure modes & fallbacks

| Failure | Handling |
|---|---|
| No method valid | Fallback method (required by validator) |
| Plan thrash | Commitment + anomaly detector (replans/min) |
| Orphan job | Job lease expiry → step fails → replan |
| Members unreachable by comms | They act individually; squad marks them `OutOfComms` |

## Debugging

Squad inspector: plan with current step, method trace, rejected methods with explained preconditions (condition VM explain mode), scores of valid methods, replan triggers, job board. Domain editor shows live method trace.

## Tests & KPIs

- Golden: world state → plan + method trace.
- Property: planner terminates within budget; fallback always reachable.
- Scenario: two medics → one claimant; kill zone → no third entry.
- KPIs: replans/min, plan completion rate, average method duration, orphan job time.

## Modding

Method injection with priority, overrides by ID, new compounds, doctrine assets, golden tests shipped with domains. Script preconditions at ≤ 1 Hz.

## Open questions

- Partial-order plans for platoons if phases become too rigid.

## See also

`operators.md`, `doctrine.md`, `domains/*`, `../../05-squads-factions/job-board-and-claims.md`, `../../18-walkthroughs/clear-building.md`
