---
title: "ADR-0001: Ports and asynchronous tickets"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0001: Ports and asynchronous tickets

## Context
The game uses custom physics (Box3D), Recast as a path provider and Flecs instead of UE actors. The AI must run on its
own thread at 60 Hz, be testable without the engine, and prototype on stock UE before custom systems are ready.

## Decision
The AI core reaches the world **only through ports** (`IPhysicsQuery`, `INavQuery`, `IWorldQuery`, `ITacticalQuery`,
`IMovementSink`, `IInventoryPort`, `IWeaponPort`, `ISoundEvents`, `IHazardQuery`). Every query is **asynchronous,
batched and ticketed**. Ports have a **default UE implementation** and a **game implementation**.

## Options considered
| Option | Why not |
|---|---|
| Direct calls to UE/Box3D/Flecs from AI code | Couples AI to engine, unsafe across threads, untestable headless |
| Synchronous port calls | Forces locks or game-thread execution; can't batch rays/paths |
| **Async ports + tickets** | Chosen |

## Consequences
- + Headless tests with mock ports; editor previews with UE ports; batching (one Box3D ray batch per frame).
- + Latency (1–2 frames) matches human reaction delays.
- − Verbs become small state machines waiting on tickets; needs cancellation discipline (`Exit` releases tickets).
- − Emergency queries (grenade escape) need a priority lane.

See [ports-and-contracts](../../01-core-runtime/ports-and-contracts.md), [tickets](../../01-core-runtime/tickets.md).
