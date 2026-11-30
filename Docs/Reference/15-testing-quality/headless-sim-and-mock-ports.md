---
title: Headless Simulation and Mock Ports
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 01-core-runtime/ports-and-contracts.md
  - 01-core-runtime/snapshot-and-commands.md
  - 01-core-runtime/tickets.md
  - 01-core-runtime/determinism-and-rng.md
related-adrs: [adr-0001]
---

# Headless Simulation and Mock Ports

## Purpose

Provide the infrastructure that runs the AI core **without Unreal, Box3D, Recast or Flecs**, deterministically, faster than real time. It is the foundation of L1 (component), L2 (scenario), L3 (arena) and L4 (soak) tests, and of offline tools (sensitivity sweeps, counterfactual replay).

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Fixed-timestep simulation loop driving the AI thread code | Rendering, animation quality |
| Mock ports with scripted results and latencies | Full physical fidelity |
| Lightweight "fake world" for scenarios (geometry, nav, bodies) | Replacing engine integration tests |
| Record/replay of inputs (snapshots + ticket results) | |

## Concepts

### Three harness levels

| Harness | Use | World |
|---|---|---|
| **Verb/Component harness** | L1: one verb, one TQS query, one planner call | Fully scripted mocks |
| **Headless sim (lite world)** | L2/L3: squads, perception, combat | Simplified geometry + nav + kinematic bodies |
| **Headless sim (generated world)** | L2/L3 on procedural content | World-gen output (heightfield, POIs, buildings, cover data, portal graph) without rendering |

### Mock ports

Every port has three implementations:

1. **Default UE** (engine world, UE navmesh, actors) — reference behaviour.
2. **Game** (Box3D, custom Recast, Flecs).
3. **Mock** — scripted or simplified, deterministic, configurable latency.

```cpp
// Sketch
class FMockPhysicsQuery final : public IPhysicsQuery {
public:
    // Scripted mode: return predefined hits for matching rays
    void Script(FRayMatcher Matcher, FRayResult Result);
    // Lite-world mode: analytic intersection against simple shapes (boxes, capsules, heightfield)
    void UseLiteWorld(const FLiteWorld* World);
    int32 LatencyTicks = 1;                     // results become ready N ticks later
    FTicket SubmitRays(TArrayView<const FRayReq> Rays, uint32 Agent) override;
    void    AdvanceTick(FTicketPool& Pool);     // completes tickets whose latency elapsed (sorted by ticket id)
};
```

Similar: `FMockNavQuery` (grid/graph nav, scripted paths, `PathBlocked` injection), `FMockWorldQuery` (snapshot builder from lite bodies), `FMockMovementSink` (kinematic integration of move intents with gait limits), `FMockWeaponPort` (projectile model with drop/dispersion), `FMockTacticalQuery` (real TQS over lite world or scripted rankings).

### Lite world

```cpp
// Sketch
struct FLiteWorld {
    FHeightfield          Terrain;          // optional
    TArray<FLiteShape>    Solids;           // boxes, capsules, convex — with material class
    TArray<FFoliageVolume> Foliage;         // same analytic volumes as runtime
    FLiteNav              Nav;              // polygon graph or grid with agent sizes and links
    FRoomPortalGraph      Rooms;            // CQB/sound
    TArray<FLiteBody>     Bodies;           // agents and player bot: pos, vel, stance, health, inventory
    FAmbientState         Ambient;          // light, fog, rain, wind
};
```

Lite world is built from **fixtures** (hand-authored) or **world-gen seeds** (headless world generation).

### Player bot

Scenarios need an opponent. The **scripted player bot** uses a small behaviour library (camp at point, peek pattern, rush, snipe from range, flank left, throw grenades at interval, sneak downwind). It never reads AI internals. Several profiles exist for adaptation tests.

## Data

| Data | Source |
|---|---|
| Fixtures (`Fixture::OpenField`, `Fixture::FarmhouseSmall`, `Fixture::ForestEdge`, …) | Hand-authored assets |
| World-gen seeds | World generator headless mode |
| Mock scripts | Per test C++ or JSON |
| Recorded inputs | `.aireplay` (snapshots + stimulus batches + ticket completions + commands) |

## Runtime

```
for tick in 0..N:
    ECS-lite step:   apply commands → kinematic movement → weapons/projectiles → hazards
    Stimulus step:   emit events (sorted by sim time + source id)
    Query phase:     mock ports complete due tickets (sorted by ticket id)
    Snapshot build:  rows sorted by entity id → publish
    AI tick:         exactly the shipping AI thread code path (single-thread or parallel-for, same merge order)
    Probes:          scenario assertions, KPI collectors, trace
```

- Time is simulation time; `Accelerate(x)` runs as fast as CPU allows.
- Parallel workers available but **results must be identical** with 1 or N workers (determinism CI test).

## Interfaces

```cpp
// Sketch
class FHeadlessSim {
public:
    explicit FHeadlessSim(const FSimConfig& Cfg);   // seed, tick rate, worker count, ports config
    FLiteWorld& World();
    FAgentHandle SpawnAgent(FName Archetype, FVector3f Pos, FName Faction);
    FSquadHandle SpawnSquad(FName Doctrine, int32 Count, FVector3f Pos);
    FPlayerBot&  SpawnPlayerBot(FName Profile, FVector3f Pos);
    void RunFor(FSimTime T);
    void RunUntil(TFunction<bool()> Cond, FSimTime Timeout);
    FTraceReader& Trace();
    FReplayRecorder& Recorder();
    uint64 DecisionHash(uint32 Tick) const;         // determinism
};
```

## Parameters

| Parameter | Default | Notes |
|---|---|---|
| Tick rate | 60 Hz | Server mode 30 Hz configurable |
| Mock ray latency | 1 tick | Range 0–3 |
| Mock path latency | 2 ticks | Range 0–10 |
| Worker count | 1 | Determinism test runs 1 and 8 |
| Trace level | Summary | Full on failure re-run |

## Budgets

- Lite-world headless tick with 10 agents: < 0.5 ms → 16 seeds × 60 s scenario ≈ seconds.
- Memory per sim instance < 64 MB so CI can run 16 in parallel.

## Failure modes & fallbacks

| Failure | Handling |
|---|---|
| Mock diverges from game port behaviour | Contract tests: same queries against mock, default UE and game ports must agree within tolerance (nightly) |
| Scenario passes on mock, fails in game | Add the case to contract tests; extend lite world fidelity only where needed |
| Nondeterministic result | Determinism test bisects first differing tick via decision hash |

## Debugging

- Every sim can dump `.aitrace`; the standalone trace viewer opens it.
- `--seed N --tick T --break agent=17` stops at a tick with debugger attached.
- Replay bundles reproduce playtest captures in the headless sim (same inputs).

## Tests & KPIs

- **Port contract tests**: ray hit/miss, path existence/length tolerance, snapshot fields — mock vs game.
- **Determinism**: identical hashes across 1/8 workers and two runs.
- KPI: headless sim throughput (sim-seconds per wall-second).

## Modding

Modkit ships the headless runner with mock ports and lite world so modders can run scenario assets against their content.

## Open questions

- Fidelity of lite movement vs real character movement for traversal-heavy tests.
- Whether to support animation-event timing mocks (stance/weapon readiness durations) — likely yes, from cooked anim metadata.

## See also

- [scenario-dsl.md](scenario-dsl.md), [arenas-and-calibration.md](arenas-and-calibration.md)
- Tools/debugging folder: `deterministic-replay.md`, `trace-system.md`
