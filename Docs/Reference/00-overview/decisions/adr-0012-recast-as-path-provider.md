---
title: "ADR-0012: Recast as a path provider"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0012: Recast as a path provider

## Context
Navigation is built on Recast/Detour by the engine side. The AI layer does not own navigation algorithms.

## Decision
The AI consumes navigation **only through `INavQuery`**: path/corridor requests, nearest polygon, nav raycast,
bounded Dijkstra (for TQS nav distance and exposure), area info. The AI **supplies** cost profiles (exposure, danger,
concealment, water, hazards with forecast windows), agent size classes and nav-link reservations. Tile generation,
streaming and link generation algorithms are outside this layer; the AI documents only what it requires from them.

## Consequences
- + Clear ownership; AI docs stay focused on behaviour.
- − AI requirements (multiple agent sizes, link types, cost layers, Dijkstra API) must be negotiated with the nav owners.

See [path-cost-profiles](../../06-spatial-reasoning/path-cost-profiles.md), [nav-links](../../06-spatial-reasoning/nav-links.md).
