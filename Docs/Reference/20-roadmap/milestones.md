---
title: Milestones
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [build-order.md, risks.md, ../16-performance/budgets.md, ../15-testing-quality/definition-of-done.md]
---

# Milestones

Each milestone ends with demonstrable behaviour **and** its tests, debug views and perf numbers
(see [definition of done](../15-testing-quality/definition-of-done.md)). Durations are indicative for a small AI team
(3–5 engineers + 1–2 designers) and will be refined after M1.

| # | Milestone | Goal | Exit criteria |
|---|---|---|---|
| **M0** | Foundations & harness | Build the things everything else needs | Headless sim runs; mock ports; trace + overlay skeleton; scenario DSL; CI with determinism hash; cooker skeleton |
| **M1** | Perf spike | Validate budgets before behaviours | 100 placeholder near agents + 500 far + 5,000 records on min spec with real Box3D rays, foliage march, TQS, HFSM dummy verbs; numbers in [budgets](../16-performance/budgets.md) recalibrated |
| **M2** | Core runtime complete | Ports, tickets, snapshot/commands, ECS contract, blackboard, VM, reservations, scheduler | Property tests green; ECS contract implemented with Flecs; UE default ports for prototyping |
| **M3** | Single agent combat | Perception (hearing + vision), beliefs (tracks, particles), utility, HFSM runtime (phase 1 stock StateTree → cooked), aim, hands | One soldier takes cover, engages fairly, searches; scenarios for fairness invariants pass |
| **M4** | Spatial reasoning | Tactical data per tile, terrain analysis, TQS v1, path cost profiles | Cover/firing/overwatch queries in procedural tiles; TQS editor preview |
| **M5** | Squads | Job board, attack tokens, squad HTN, comms, morale v1 | "Two medics" impossible; fix-and-flank and ClearBuilding scenarios pass |
| **M6** | Open-terrain tactics & platoons | Fire superiority, viewsheds, counter-sniper, bounding, defend, platoon HTN | Engagement range KPI 30–150 m; no open crossing under fire invariant |
| **M7** | Environment & psychology | Hazard framework, grenades, fire, anomalies, emission; breakdowns, surrender, commands | Grenade outcome KPIs; morale cascade scenarios |
| **M8** | A-Life & LOD | World graph, records, discrete events, far tier, transitions, statistical combat calibrated | Distant battle → arrival walkthrough works; no pop-in; calibration within tolerance |
| **M9** | Creatures | Drives, packs, melee/grabs, smell & wind, psi, smart hazards, swarms, ecology, legends | Pack hunt walkthrough; 1000-rat worst case within budget |
| **M10** | Daily life | Activities, smart objects, rosters, scenes, interrupts, covert agendas | Camp simulator scenarios; duty coverage invariant |
| **M11** | Learning & adaptation | Profiles at 3 scopes, bounded hooks, readability | Metamorphic and bounds tests; win-rate band in playtests |
| **M12** | Tools & modding polish | All editors, weight solver, sensitivity runner, counterfactual replay, mod SDK, generated reference | Designers tune without engineers; sample mod passes validation |
| **M13** | Production hardening | Scale ladders, dedicated server parallel phases, telemetry, perf gates | p99 within budget on min spec; 4 × 100 near on server spec |

Milestones M7–M11 can run partly in parallel once M5 is complete (separate domain teams), provided the
[definition of done](../15-testing-quality/definition-of-done.md) is applied per system.

See [build-order](build-order.md), [risks](risks.md), [open-questions](open-questions.md).
