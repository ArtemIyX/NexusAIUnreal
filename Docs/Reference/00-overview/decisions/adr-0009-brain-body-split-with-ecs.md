---
title: "ADR-0009: Brain/body split with Flecs"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0009: Brain/body split with Flecs

## Context
Flecs runs on its own threads; AI runs on its own thread. We need a minimal, deterministic contract.

## Decision (agreed with the engine team)
1. **Body in Flecs components; brain in AI-owned SoA pools** keyed by generation-safe entity handles.
2. **Snapshot built per LOD tier**, double-buffered, rows sorted by entity ID.
3. **Commands** via per-worker buffers merged by agent ID into a **command queue**, drained by a Flecs system.
4. Flecs and AI on separate threads; sync points: snapshot publish, command drain, ticket completion (sorted).
5. **Generation-safe handles**; stale handle = track loses body binding, never a crash.
6. LOD tier changes = **add/remove components**, batched and spread over frames.
7. **Spatial index is AI-owned**; Flecs keeps a separate **movement-only grid** for avoidance and swarms.
8. **Stimuli** come from a separate event system: sim-time stamps, coalesced once, lock-free delivery, deterministic order.
9. Determinism via sorted snapshot, sorted command merge, sorted ticket completion.
10. Custom replication; AI pools never replicated.

## Consequences
- + No shared mutable state beyond three sync points; deterministic replay; engine-independent brain.
- − Snapshot copy cost (bounded by LOD); duplicated spatial structures (AI index + movement grid).

See [ecs-contract](../../01-core-runtime/ecs-contract.md).
