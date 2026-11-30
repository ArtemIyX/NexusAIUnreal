---
title: "ADR-0005: Own Tactical Query System instead of UE EQS"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0005: Own TQS instead of UE EQS

## Context
Procedural worlds need runtime cover/position reasoning. UE EQS has the right model (generators, tests, scoring) but
runs on the game thread with UObject items and synchronous world traces.

## Decision
Build **TQS**: same concepts as EQS, executed as staged, batched, async jobs (cheap → nav via one bounded Dijkstra →
branch-and-bound prune → top-K ray tests), contexts from beliefs, absolute normalization by default, selection modes
including DistinctSpaced, squad cache, query LOD, emergency lane. Authoring may reuse the **EQS graph editor** with
descriptor-only generator/test classes (cooked), with an own-asset fallback.

## Consequences
- + Thousands of queries/sec within budget; deterministic; editor previews through UE ports.
- − EQS editor coupling (mitigated by descriptor-only classes and fallback asset).

See [tqs-overview](../../06-spatial-reasoning/tqs/tqs-overview.md).
