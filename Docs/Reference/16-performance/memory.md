---
title: AI Memory Budgets
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 16-performance/budgets.md
related-adrs: []
---

# AI Memory Budgets

## Purpose

Bound AI runtime memory so it is predictable, pool-based and does not fragment, and so per-tier compression (near → far → very far) keeps thousands of agents affordable.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Per-unit and total budgets | Engine-wide memory planning |
| Pool strategy and allocation rules | |

## Concepts

### Allocation rules

1. **No per-tick heap allocation** on the AI thread in shipping. Use pools, ring buffers, `FMemStack`-style frame arenas.
2. **Fixed-size pools** per entity kind (tracks, particles, VisPairs, tickets, reservations, puffs, stimuli).
3. **SoA** layout for hot data (snapshot rows, utility inputs, HFSM agent state).
4. **Tier compression**: brain memory freed/shrunk on demotion; records are compact.

## Data

| Item | Per unit | Count | Total |
|---|---|---|---|
| Near agent brain (tracks, particles, HFSM memory, utility, aim, VisPairs) | ~16 KB | 100 | ~1.6 MB |
| Far agent brain | ~3 KB | 500 | ~1.5 MB |
| Very far records (agents, legends, prisoners, individuals) | ~0.5 KB | ~5,000 | ~2.5 MB |
| Population records, squads, world graph dynamic state | — | — | ~3 MB |
| **Tactical data per loaded tile** (cover points, horizon grid, foliage volumes, portal tables, nav links) | ~300 KB | ~49 tiles | **~15 MB** |
| Influence maps, viewsheds, hazard fields | — | — | ~3 MB |
| Cooked AI assets | — | — | ~5 MB |
| Pools (tickets, reservations, puffs, stimuli) | — | — | ~2 MB |
| **Total shipping** | | | **~35 MB** |
| Dev: trace rings + 60 s recorder | | | +64–128 MB |

### Near agent breakdown (~16 KB)

| Part | Size |
|---|---|
| 16 tracks × ~128 B | 2 KB |
| Particle pool 256 × 32 B | 8 KB |
| VisPairs 12 × ~96 B | ~1.2 KB |
| HFSM agent state + verb memory (cooked max path) | ~2 KB |
| Utility state, attention, aim, morale, needs | ~1 KB |
| Episodes ring 64 × 32 B | 2 KB |

### Tactical data per tile (biggest item)

| Data | Estimate |
|---|---|
| Cover points (~1,000 × 48 B) | 48 KB |
| Horizon grid (4 m cells, 16 angles × 1 B) | ~64 KB for 256 m tile |
| Foliage volumes + grid | ~80 KB |
| Room/portal + sound tables | ~30 KB |
| Nav links | ~20 KB |
| Terrain features (crests, tree lines, covered lines) | ~30 KB |

Must be measured in the first world-gen prototype; tile size and density drive it.

## Runtime

- Pools allocated at load from preset (min-spec vs server sizes).
- Tile tactical data allocated on stream-in, freed on stream-out (pool of tile blocks).
- Records in contiguous arrays with free lists; save/load serializes directly.

## Interfaces

`FAIMemoryStats` reported to the overlay and Insights (`AI.Mem.*`).

## Parameters

| Parameter | Client | Server |
|---|---|---|
| Near pool | 128 | 512 |
| Far pool | 600 | 1,600 |
| Record capacity | 10,000 | 20,000 |
| Trace ring per agent (dev) | 8 KB summary / 256 KB focused | same |

## Budgets

Shipping AI ≤ ~35 MB client; server ≤ ~80 MB with 4 bubbles.

## Failure modes & fallbacks

| Situation | Behaviour |
|---|---|
| Pool full | Low-priority requests refused (e.g. no new particles for minor tracks → Gaussian fallback) |
| Records over capacity | Population merge of unremarkable individuals; never drop legends/tamed/memory-bearing |
| Tile data larger than expected | Validation warning; coarser horizon grid fallback |

## Debugging

Overlay pool occupancy; leak detection in soak (memory must be flat over 100 h).

## Tests & KPIs

`perf.mem_peak`; soak flatness test.

## Modding

Mod assets counted in cooked asset budget; validation warns above a threshold.

## Open questions

- Final tile size and horizon resolution.

## See also

- [budgets.md](budgets.md), [dedicated-server.md](dedicated-server.md)
