---
title: Threading and frame timeline
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [snapshot-and-commands.md, tickets.md, ecs-contract.md, scheduler-and-budgets.md]
related-adrs: [adr-0009-brain-body-split-with-ecs, adr-0001-ports-and-async-tickets]
---

# Threading and frame timeline

## Purpose

Define which code runs on which thread, when, and how the threads exchange data — so that the AI never races the ECS or Box3D, and so that the system scales from a 6-core client to a 16-core dedicated server.

## Responsibilities / Non-goals

**Responsibilities**: thread ownership, sync points, phase ordering, parallel-for rules, server scaling.
**Non-goals**: Flecs' internal scheduling, Unreal's render threading.

## Concepts

| Thread | Owner | Runs |
|---|---|---|
| Game / Flecs pipeline threads | Engine | Body: commands drain, locomotion, weapons, Box3D step, animation, snapshot build |
| **AI thread** | AI module | Fixed 60 Hz brain tick (orchestration + serial phases) |
| Shared job workers | Engine job system | AI jobs: rays, foliage march, TQS stages, Dijkstra, influence maps, particle batches, sound propagation |

**Sync points** (the only places data crosses threads):
1. **Snapshot publish** — end of Flecs frame (atomic pointer swap).
2. **Command drain** — start of Flecs frame (AI-published command buffers).
3. **Ticket completions** — query phase results (atomic ticket slots + wake queue).
4. **Stimulus events** — the event system publishes a time-stamped, sorted event buffer each frame (double buffer).

There is no other shared mutable state between the brain and the body.

## Runtime

### Frame timeline

```
Flecs frame N                                       AI tick k (fixed 60 Hz, own thread)
────────────────────────────────                    ──────────────────────────────────────────
1. CommandDrain (AI cmds from tick k-1) ◄──────┐    a. Acquire snapshot N-1 (latest published)
2. Locomotion, avoidance, weapons, inventory   │    b. Acquire stimulus buffer N-1
3. Box3D step                                  │    c. Drain wake queue (sorted by ticket id)
4. QUERY PHASE: AI ray/sweep batches (workers) │    d. Build AI spatial index
   → Tickets.Complete ──────────────────────►  │    e. Perception (30 Hz, staggered halves)
5. Nav jobs (Recast paths, Dijkstra) complete  │    f. Beliefs / particles (rates per system)
6. Animation, pose points                      │    g. Squad sensors + HTN (1–2 Hz slices)
7. Event system: stimulus buffer publish ────► │    h. Utility (5–10 Hz slices + interrupts)
8. SnapshotBuild + publish ────────────────►   │    i. HFSM tick (parallel-for over program groups)
                                               │    j. Far tier slice, A-Life events (budgeted)
                                               │    k. LOD manager (2–4 Hz)
                                               └─── l. Publish command buffers
```

Ray and sweep queries execute in step 4, after the physics step and before the next step, so **Box3D is never queried while stepping**.

### Phase types inside the AI tick

| Phase | Execution | Why |
|---|---|---|
| Snapshot ingest, wake drain, spatial index | Serial on AI thread | Single writer, small |
| Perception cognitive stage | Parallel-for over agent chunks | Agent-local writes only |
| Beliefs | Parallel-for per agent; squad fusion serial | Squad picture single-writer |
| Squad sensors, HTN, job allocator | Serial per squad, squads in parallel | Job boards single-writer per squad |
| Utility, HFSM | Parallel-for over **program groups** | Agent-local memory + per-worker command buffers + lock-free reservations |
| A-Life discrete events | Serial (budgeted) | Event queue order = determinism |
| Command publish | Serial merge | Sorted by (agent, seq) |

### Parallel-for rules

1. A job may write **only** its agent chunk's memory, its worker command buffer, and lock-free shared tables (reservations via CAS, ticket allocations through per-worker sub-allocators).
2. Reads of other agents' brain state go through the **previous tick's published copy** (e.g. squad picture from last tick) — never live.
3. Results are merged in deterministic order (agent ID).

### Dedicated server scaling

On servers with several players far apart, the AI thread becomes an **orchestrator**: each phase is a parallel-for over **relevance islands** (one per player bubble; overlapping bubbles merge). Squads and job boards belong to exactly one island per tick. Target: 4 bubbles × 100 near agents on ~16 cores (see [dedicated server](../16-performance/dedicated-server.md)).

### Fixed rate and time

- AI tick uses `SimTime` from the snapshot, not wall clock (determinism).
- If the AI tick overruns 16.67 ms, the next tick starts immediately with the latest snapshot; the scheduler sheds load (see [scheduler](scheduler-and-budgets.md)). There is no catch-up burst of multiple ticks.

## Interfaces

| Reads | Writes |
|---|---|
| Snapshot, stimulus buffer, ticket results | Command buffers, query requests, trace records |

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| `AI.TickHz` | Hz | 60 | 30–60 (server may use 30) |
| `AI.ParallelChunkSize` | agents | 16 | 4–64 |
| `AI.MaxWorkersUsed` | threads | 4 (client) / 8 (server) | 1–16 |
| `AI.QueryPhaseCoreBudgetMs` | ms | 3.3 | 1–6 |

## Budgets

- AI thread: ≤ 8 ms average, ≤ 11 ms peak per tick (client, min spec).
- AI work on workers: ≤ 4 ms average, ≤ 6.5 ms peak core-time.
- Flecs-side AI work: ≤ 0.8 / 1.2 ms.
Details: [16-performance/budgets](../16-performance/budgets.md).

## Failure modes & fallbacks

| Failure | Behavior |
|---|---|
| AI tick overrun | Degradation ladder (scheduler); overrun counter; trace capture after N consecutive |
| Worker starvation (render heavy frame) | AI jobs have priority classes; emergency jobs run inline on AI thread if not started within 1 ms |
| Snapshot not published (Flecs hitch) | Reuse previous snapshot, mark stale |
| Deadlock risk | Impossible by design: no locks across brain/body; all waits are non-blocking checks |

## Debugging

- Unreal Insights trace channels per AI phase and per worker job type.
- In-game perf overlay: AI tick ms by phase, worker core-time, overrun count.
- TSAN-style race tests in CI on headless sim builds.

## Tests & KPIs

- Determinism test: same seed, worker counts 1/2/4/8 ⇒ identical decision hashes per tick.
- Stress test: 400 near agents on server config, p99 tick < budget.
- KPI: overruns per hour on min spec (target < 1).

## Modding

Mod scripts run on the AI thread within a per-frame budget; they cannot spawn jobs.

## Open questions

- Should perception's cognitive stage run on workers while HFSM runs, pipelined one tick behind, to free AI thread time?

## See also

[Snapshot and commands](snapshot-and-commands.md) · [Tickets](tickets.md) · [ECS contract](ecs-contract.md) · [Scheduler](scheduler-and-budgets.md) · [Determinism](determinism-and-rng.md)
