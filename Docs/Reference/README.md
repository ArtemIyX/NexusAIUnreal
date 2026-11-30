---
title: AI System Documentation — Index
status: draft
owner: AI team
last-updated: 2026-11-25
---

# AI System Documentation

Design documentation for the AI layer of an open-world, procedurally generated, realistic first-person shooter
(STALKER / GAMMA / Tarkov feel). The game uses custom physics (**Box3D**), navigation via **Recast** (used only as a
path provider), a custom ECS (**Flecs**), custom weapons, inventory, replication, rendering, animation and movement.

This folder describes **our AI layer**: how agents perceive, believe, decide, coordinate, act, live in the world when
the player is far away, and how we build, debug, test, tune, mod and budget all of it.

> Start with [00-overview/architecture-overview.md](00-overview/architecture-overview.md), then
> [00-overview/technical-description.md](00-overview/technical-description.md).
> Engineers continue with [19-cpp-examples/cpp-examples.md](19-cpp-examples/cpp-examples.md).

---

## Reading paths

| You are | Read in this order |
|---|---|
| **Anyone new** | [Vision](00-overview/vision-and-goals.md) → [Architecture overview](00-overview/architecture-overview.md) → [Principles](00-overview/principles.md) → [Glossary](00-overview/glossary.md) → one walkthrough ([ClearBuilding](18-walkthroughs/clear-building.md)) |
| **AI / gameplay engineer** | Above + [Technical description](00-overview/technical-description.md) → [01-core-runtime](01-core-runtime/) → [04-decision](04-decision/) → [C++ examples](19-cpp-examples/cpp-examples.md) → [15-testing-quality](15-testing-quality/) |
| **Game / AI designer** | Above + [Decision stack](04-decision/decision-stack-overview.md) → [Utility AI](04-decision/utility/utility-ai.md) → [Squad HTN](04-decision/htn/squad-htn.md) → [TQS](06-spatial-reasoning/tqs/tqs-overview.md) → [14-tools/editors](14-tools/editors/) → [Weight fitting](04-decision/utility/weight-fitting.md) |
| **Tools engineer** | [Cooker](14-tools/cooker-and-binary-formats.md) → [14-tools](14-tools/) → [Trace system](14-tools/debugging/trace-system.md) |
| **QA / tester** | [Test strategy](15-testing-quality/test-strategy.md) → [Scenario DSL](15-testing-quality/scenario-dsl.md) → [KPI catalogue](15-testing-quality/kpi-catalogue.md) → [Debugging](14-tools/debugging/) |
| **Modder** | [Modding overview](17-modding/modding-overview.md) → [Data layering](17-modding/data-layering-and-injection.md) → [Scripting sandbox](17-modding/scripting-sandbox.md) → [reference/](reference/README.md) |
| **Producer / lead** | [Vision](00-overview/vision-and-goals.md) → [Roadmap](20-roadmap/milestones.md) → [Risks](20-roadmap/risks.md) → [Performance budgets](16-performance/budgets.md) |

---

## Folder map

| Folder | Contents |
|---|---|
| [00-overview](00-overview/) | Vision, architecture, **technical description**, principles, glossary, **architecture decision records** |
| [01-core-runtime](01-core-runtime/) | Ports, snapshot & commands, tickets, threading, **AI–ECS contract**, blackboard, condition VM, reservations, scheduler, determinism |
| [02-perception](02-perception/) | Stimulus bus, hearing (propagation, masking, localization), attention & reflexes, vision (rays, foliage, detection stages), smell & wind, special senses |
| [03-memory-beliefs](03-memory-beliefs/) | Tracks, navmesh particle filter, data association, squad knowledge, episodic/spatial/social memory, derived facts, truth-leak guards, **learning & adaptation** |
| [04-decision](04-decision/) | Decision stack; **Utility** (dual utility, considerations, personality, weight fitting); **HFSM** (runtime, StateTree authoring, verbs); **Squad HTN** (planner, operators, doctrine, domains) |
| [05-squads-factions](05-squads-factions/) | Squads & elements, job board & claims, attack tokens & targeting, player squad, factions, comms & leadership, platoons |
| [06-spatial-reasoning](06-spatial-reasoning/) | Tactical data generation, terrain analysis, influence maps & viewsheds, path cost profiles, CQB room/portal graph, nav links, **TQS** (EQS-like queries) |
| [07-combat](07-combat/) | Engagement decision, aim model, trigger control, ballistics, hands & weapon handling, difficulty & fairness, **open-terrain tactics** |
| [08-movement-animation](08-movement-animation/) | Intents & body channels, locomotion & avoidance, formations, stances/cover/peek, traversal & doors, reactions, footsteps |
| [09-alife-lod](09-alife-lod/) | LOD tiers, world graph, records, discrete-event A-Life, goals & routing, encounters & statistical combat, economy & population, far tier, tier transitions |
| [10-psychology](10-psychology/) | Morale model, breakdowns, surrender & prisoners, intimidation & commands, long-term psychology, substances & gear, companions |
| [11-creatures](11-creatures/) | Non-human AI: drives & courage, packs, archetypes, melee & grabs, psi & phantoms, smart hazards, locomotion, ecology, legends, taming, swarms |
| [12-environment](12-environment/) | Hazard framework, grenades, fire & molotov, anomalies/radiation/gas, emissions, ambient conditions (darkness, weather) |
| [13-daily-life](13-daily-life/) | Activities & smart objects, duty rosters, scenes, needs & agendas, covert agendas, interrupts, schedules & culture |
| [14-tools](14-tools/) | Cooker & binary formats, **editors**, **debugging** (trace, overlay, inspectors, replay, A-Life map, anomaly detectors) |
| [15-testing-quality](15-testing-quality/) | Test pyramid, headless sim & mock ports, property/fuzz, scenario DSL, arenas, sensitivity & regression, performance, KPIs, definition of done |
| [16-performance](16-performance/) | Budgets, caps & degradation, memory, dedicated server |
| [17-modding](17-modding/) | Modding overview, data layering & injection, scripting sandbox, validation & versioning |
| [18-walkthroughs](18-walkthroughs/) | End-to-end stories through every system |
| [19-cpp-examples](19-cpp-examples/) | **C++ example document** covering every major part of the implementation |
| [20-roadmap](20-roadmap/) | Milestones, build order, risks, open questions |
| [templates](templates/) | Templates for system docs, tool docs, ADRs, HTN domain docs, scenario specs |
| [reference](reference/README.md) | Generated reference (verbs, facts, TQS tests, operators…) — produced by the cooker |
| [../factions](../factions/README.md) | **Separate doc set:** factions & reputation (hierarchy, multi-axis reputation, faction brains, membership, intel) that the AI reads and feeds |
| [../quests](../quests/README.md) | **Separate doc set:** quests, dialogue & journal (headless quest core, roles & casting in the procedural world, world requirements on A-Life, AI contracts) |

---

## Document conventions

- **Frontmatter** on every doc: `title`, `status` (`draft` → `review` → `approved` → `implemented`), `owner`,
  `last-updated`, `depends-on`, `related-adrs`.
- **System docs** follow [templates/system-doc.md](templates/system-doc.md): Purpose · Responsibilities/Non-goals ·
  Concepts · Data · Runtime · Interfaces · **Parameters (with allowed ranges)** · **Budgets** · Failure modes ·
  Debugging · **Tests & KPIs** · Modding · Open questions.
- **Code in docs is a sketch** until the implementation exists; then the doc links to source instead of duplicating it.
- **Decisions** are recorded as ADRs in [00-overview/decisions](00-overview/decisions/). Changing a decision = a new
  ADR that supersedes the old one.
- **reference/** is generated from code/cooker registries and never edited by hand.
- Diagrams are text/ASCII or Mermaid so they diff well.

## Status

All documents are **draft** (design phase, 2026-11). Numbers (budgets, thresholds, ranges) are starting values to be
validated by the first performance and behaviour prototypes — see [20-roadmap/milestones.md](20-roadmap/milestones.md).

The early single-file draft [AI_Design.md](AI_Design.md) is **superseded** by this folder and kept only for history.
