---
title: Risks
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [milestones.md]
---

# Risks

| # | Risk | Likelihood | Impact | Mitigation | Owner |
|---|---|---|---|---|---|
| R1 | Performance budgets wrong by a large factor (rays, foliage march, snapshot copy) | Medium | High | M1 perf spike before behaviours; caps + degradation; hardware presets | AI core |
| R2 | StateTree editor data changes between engine versions break the cooker | Medium | Medium | Own param types, minimal editor-data surface, reference-asset cooker tests, fallback own editor (ADR-0002) | Tools |
| R3 | Scope: the design covers humans, creatures, A-Life, daily life, learning — too much for the team | High | High | Milestones with exit criteria; domain teams after M5; cut list per milestone (daily life and learning are the first candidates to simplify) | Lead |
| R4 | Tactical data per tile too expensive to generate on stream-in | Medium | High | Worker budget per tile, coarse first + refine later, caching per POI template, measure in M4 | Spatial |
| R5 | Determinism broken by Flecs/job ordering | Medium | Medium | Sorted snapshot/commands/tickets; CI determinism hash from M0 | AI core |
| R6 | Behaviour fragility under tuning | Medium | High | Constraints-not-weights, fixtures + solver, sensitivity sweeps, KPI regression on PRs | AI design |
| R7 | Statistical combat diverges from near-tier outcomes (pop-in of different results) | Medium | Medium | Calibration arenas in CI; tolerance bands | A-Life |
| R8 | Animation content volume (activities, morale postures, creature attacks, grabs, traversal) | High | Medium | Generic size-class rigs, procedural layers, content priorities per milestone | Animation |
| R9 | Readability of complex AI (players don't understand why) | Medium | High | Barks, tells, rumours; playtests with "why did that happen" surveys; trace-backed review | Design |
| R10 | Mods destabilize the game (scripts, swarms of 1000) | Medium | Medium | Budgets, sandbox, validation, density fallback, script kill-switch | Modding |
| R11 | Psi full-control and harsh grabs feel unfair | Medium | Medium | Mandatory telegraphs, break conditions, difficulty presets, playtest KPIs | Design |
| R12 | Dedicated server cost at 4 × 100 near | Medium | Medium | Parallel phases, relevance islands, server perf ladder in M13 | AI core |
| R13 | Nav requirements (agent sizes, link types, Dijkstra API, cost layers) not delivered by nav owners in time | Medium | High | ADR-0012 contract early; UE navmesh default port for prototyping | Lead |

Review this table at every milestone.
