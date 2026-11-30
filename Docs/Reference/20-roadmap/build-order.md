---
title: Build Order and Dependencies
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [milestones.md]
---

# Build order

Rule: **tools and harness before behaviour; lower layers before higher ones; each system ships with tests, trace
records and debug views.**

## Dependency graph

```
Harness (headless sim, mock ports, trace, scenario DSL, CI determinism)
  └─► Core runtime (ports, tickets, snapshot/commands, ECS contract, blackboard, VM, reservations, scheduler, RNG)
        ├─► Cooker + binary formats ─► StateTree schema/cooker ─► HFSM runtime + verbs
        ├─► Perception (stimulus bus, hearing, attention, vision rays + foliage, detection)
        │     └─► Beliefs (tracks, particles, association, facts) ─► Learning (later)
        ├─► Spatial (tactical data per tile, terrain analysis, influence maps) ─► TQS
        └─► Utility (profiles, fixtures, solver)
                     │
                     ▼
            Single-agent combat (aim, trigger, hands, movement intents)
                     ▼
            Squads (job board, tokens, squad HTN, comms) ─► Morale v1
                     ▼
            Open-terrain tactics + platoons ─► Environment hazards ─► Psychology full
                     ▼
            A-Life + LOD tiers ─► Creatures + ecology ─► Daily life ─► Learning & adaptation
                     ▼
            Tools polish, mod SDK, server parallel phases, telemetry
```

## Ordered list (first 20 work items)

1. Headless simulation runner with fixed timestep and seeds.
2. Mock ports with scripted latencies.
3. Trace records, ring buffers, `AI_TRACE` macro, minimal overlay.
4. Scenario DSL + temporal assertions + CI integration with determinism hash.
5. Ticket pool + wake queue (property tests).
6. Snapshot double buffer, command queue with deterministic merge.
7. Flecs snapshot builder and command drain systems (ECS contract).
8. Blackboard layout asset + cooker offsets + hash.
9. Condition VM with explain mode.
10. Reservations and leases (concurrency property tests).
11. Scheduler (rates, staggering, budgets, degradation hooks).
12. **Perf spike (M1)** with placeholder behaviour.
13. StateTree AI schema + descriptor structs + phase-1 adapter.
14. HFSM cooker + runtime + verb registry.
15. Stimulus bus + hearing (outdoor) + attention + reflex path.
16. Vision: candidates, ray scheduler, VisPair, detection stages.
17. Foliage volume baking pipeline + transmittance march.
18. Tracks + Gaussian beliefs, then particle filter + negative evidence.
19. Utility runtime + editor + fixture solver.
20. Tactical data generation per tile + TQS v1 (cover, firing position).

## Parallelization

After item 11, three streams can proceed in parallel with separate owners:
- **Decision stream:** 13 → 14 → 19.
- **Perception/beliefs stream:** 15 → 16 → 17 → 18.
- **Spatial stream:** 20 → terrain analysis → influence maps.

They join at single-agent combat (M3/M4).

See [milestones](milestones.md).
