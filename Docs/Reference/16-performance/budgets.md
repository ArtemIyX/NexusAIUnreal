---
title: AI Performance Budgets
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 01-core-runtime/threading-and-frame-timeline.md
  - 01-core-runtime/scheduler-and-budgets.md
related-adrs: [adr-0001]
---

# AI Performance Budgets

## Purpose

Fix concrete CPU budgets for the AI layer on the target platform so every system is designed against numbers, not hopes. These are **starting budgets to validate** in the first perf milestone (see "First perf milestone" below), then maintained as CI gates.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Frame model and thread assignment for AI | Rendering/animation budgets (listed only as dependencies) |
| Per-system and per-agent budgets | |
| Rates per system | |

## Concepts

### Decisions and assumptions

| Topic | Value |
|---|---|
| Platform | **PC only, 60 fps** (16.67 ms frame) |
| Min spec | *Assumed* **6C/12T**, Zen 2 / Comet Lake class, ~3.6 GHz; recommended 8+ cores |
| Hosting | Singleplayer on client + **dedicated servers** for co-op/MP; non-host clients run **no AI** |
| Threads | **1 dedicated AI thread at 60 Hz + shared job workers** |
| Peak counts | **~100 near**, ~500 far, thousands very far (records/populations) |

### Frame model

```
Core 0      Game thread / Flecs pipeline (body: movement, weapons, physics step, animation...)
Core 1      AI thread (fixed 60 Hz)                         ← budget A
Cores 2–5   Shared job workers (physics queries, TQS, rays, render prep, audio...)  ← budget B (AI share)
```

| Budget | Where | Average | Peak (combat, 100 near) |
|---|---|---|---|
| **A** AI thread | Dedicated core | **≤ 8 ms** / tick | **≤ 11 ms** |
| **B** AI on shared workers | Job system | **≤ 4 ms core-time** / frame | **≤ 6.5 ms core-time** (~1.5 ms wall on 4 workers) |
| **C** AI-related on Flecs threads (snapshot build, command drain, stimulus emission) | Flecs | **≤ 0.8 ms** | **≤ 1.2 ms** |

## Data

### Budget A: AI thread breakdown

| System | Rate | Avg (ms) | Peak (ms) |
|---|---|---|---|
| Snapshot ingest + validate handles | 60 Hz | 0.3 | 0.4 |
| Spatial index build (AI-owned) | 60 Hz | 0.3 | 0.4 |
| Stimulus intake (pre-coalesced) | 60 Hz | 0.1 | 0.3 |
| Perception cognitive stage | 30 Hz staggered | 0.6 | 1.0 |
| Beliefs (tracks, association, particles) | 30 Hz / 2–5 Hz | 0.5 | 0.9 |
| Utility evaluation | 5–10 Hz + interrupts | 0.4 | 0.8 |
| HFSM tick (near) | 60 Hz | 1.2 | 1.8 |
| Aim controllers (engaged) | 60 Hz | 0.2 | 0.5 |
| Squad/platoon sensors + HTN | 1–2 Hz + triggers | 0.3 | 0.8 |
| Job board / reservations / allocator | Event | 0.1 | 0.3 |
| TQS orchestration | Per request | 0.2 | 0.4 |
| Far tier (~500) | 1–5 Hz | 0.9 | 1.2 |
| Very far A-Life (discrete events) | Budgeted | 0.6 | 1.0 (cap) |
| Daily life (scenes, rosters) | Event, 0.2–1 Hz | 0.2 | 0.2 |
| Hazard + swarm brains | 10–30 Hz | 0.2 | 0.4 |
| LOD / relevance + transitions | 2–4 Hz | 0.2 | 0.4 |
| Command emission | 60 Hz | 0.1 | 0.2 |
| **Total (shipping)** | | **~6.3** | **~11** |
| Trace (dev builds only) | | +0.3 | +0.6 |

~1.7 ms average headroom is deliberate.

### Budget B: shared workers (core-time per frame)

| Work | Avg | Peak | Driver |
|---|---|---|---|
| Vision rays (Box3D solid) | 1.2 | 2.0 | Ray cap |
| Foliage/smoke/fog transmittance march | 0.8 | 1.3 | Ray count |
| TQS generators/cheap stages, Dijkstra | 0.9 | 1.4 | Queries/tick |
| Influence maps, viewsheds | 0.4 | 0.6 | Engaged squads |
| Sound propagation | 0.2 | 0.4 | Events |
| Particle prediction | 0.2 | 0.3 | Lost tracks |
| Smell puffs/trails | 0.1 | 0.2 | Emitters |
| Hazard fields | 0.1 | 0.3 | Fires |
| **Total** | **~3.9** | **~6.5** | |

### Per-agent cost targets (CI perf gates)

| Unit | Avg | Peak |
|---|---|---|
| Near human | **≤ 45 µs** | ≤ 120 µs |
| Near creature | ≤ 35 µs | ≤ 90 µs |
| Far agent | **≤ 2 µs** | ≤ 4 µs |
| Very far event | ≤ 20 µs/event | — |
| Swarm brain | ≤ 30 µs | ≤ 60 µs |
| Swarm member (Flecs) | ≤ 0.2 µs | — |
| Hazard brain | ≤ 5 µs | ≤ 15 µs |
| Idle camp agent (activity loop) | ≤ 15 µs | — |

100 near × 45 µs = 4.5 ms; 500 far × 2 µs = 1 ms — consistent with budget A.

### Rates

| System | Rate |
|---|---|
| HFSM execution, aim | 60 Hz |
| Perception (vision/hearing intake) | 30 Hz staggered |
| Utility re-selection | 5–10 Hz staggered + interrupts |
| Leisure utility | 0.2–1 Hz |
| Particle predict | 2–5 Hz |
| Squad HTN | 1–2 Hz + triggers |
| Viewsheds / influence maps | 1–4 Hz |
| Far tier | 1–5 Hz |
| Relevance manager | 2–4 Hz |

## Runtime

Scheduler slices each system by its budget; over-budget work is deferred by priority (see [caps-and-degradation.md](caps-and-degradation.md)).

## Interfaces

- Unreal Insights channels `AI.Perception`, `AI.Beliefs`, `AI.Utility`, `AI.Hfsm`, `AI.Htn`, `AI.Tqs`, `AI.Rays`, `AI.Far`, `AI.ALife`, `AI.Lod`.
- In-game AI perf overlay: per-system ms, rays used/cap, TQS queue depth, overload step, tier counts.

## Parameters

| Parameter | Default | Range |
|---|---|---|
| AI thread target avg | 8 ms | 6–10 |
| AI thread hard peak | 11 ms | 10–13 |
| Worker core-time avg | 4 ms | 3–6 |
| Hardware preset scaling | auto by cores | Low/Med/High |

## Budgets

This document defines them.

### Game-side costs scaling with AI (not AI budget)

| System | Concern at 100 near |
|---|---|
| Animation | Largest cost; presentation LOD (rate by screen size, IK off far, URO) essential |
| Movement + avoidance (Flecs) | ORCA + movement grid ~0.5–1 ms |
| Physics | Capsules, ragdoll cap |
| Rendering | Draw calls, instanced swarms |
| Audio | Voice limits for barks/footsteps |

## Failure modes & fallbacks

Budget exceeded → degradation order; persistent excess on min-spec → content/budget review.

## Debugging

Per-agent cost histogram, top-N expensive agents, system breakdown per frame.

## Tests & KPIs

`perf.ai_tick_p99`, `perf.worker_core_ms`, perf gates — see [../15-testing-quality/performance-and-scale.md](../15-testing-quality/performance-and-scale.md).

## Modding

Mods inherit caps; modkit perf check warns on excess.

## First perf milestone

Before real behaviours: 100 placeholder near agents with full pipeline shape (snapshot, spatial index, real Box3D rays + foliage march at cap, real TQS generators, HFSM with dummy verbs), 500 far, 5,000 records in discrete-event queue. Measure on min-spec; **recalibrate every number here**.

## Open questions

- Confirm min-spec CPU; confirm tile tactical-data sizes.

## See also

- [caps-and-degradation.md](caps-and-degradation.md), [memory.md](memory.md), [dedicated-server.md](dedicated-server.md)
