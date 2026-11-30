---
title: Decision stack overview
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../00-overview/architecture-overview.md, ../01-core-runtime/blackboard-layout.md, ../01-core-runtime/condition-vm.md]
related-adrs: [adr-0002, adr-0003, adr-0004]
---

# Decision stack overview

## Purpose

Explains how the AI decides **what to do** and **how to do it**: which decision technique is used at which level, how the levels talk to each other, at which rates they run, and where each one is documented. Read this before any document in `04-decision/`.

## Responsibilities / Non-goals

**Responsible for**
- Assigning each kind of decision to exactly one technique (HTN, utility, HFSM, GOAP).
- Defining the data contracts between layers (roles, jobs, facts, verbs).
- Defining rates, interrupt rules and commitment rules across layers.

**Not responsible for**
- Perception, beliefs, spatial reasoning (see `02-*`, `03-*`, `06-*`).
- Executing physical actions (ECS movement, weapons, animation; see `08-*`).
- Very-far A-Life goal selection internals (see `09-alife-lod/goals-and-routing.md`), except where it shares the utility machinery.

## Concepts

### The stack

```
Faction / A-Life layer     goals, offensives, routes             0.1–1 Hz     GOAP + utility (09-alife-lod)
        │ posts squad-level jobs (HoldArea, Reinforce, Hunt...)
        ▼
Platoon layer (optional)   multi-squad operations               ~1 Hz        HTN (htn/domains/platoon.md)
        │ squad jobs + control measures (phase lines, sectors)
        ▼
Squad layer                which tactic, who does what          1–2 Hz       HTN (htn/squad-htn.md)
        │ roles, sectors, jobs on the job board
        ▼
Individual selection       what do I do NOW                      5–10 Hz      Dual utility (utility/utility-ai.md)
        │ selected option + target written to blackboard
        ▼
Execution                  how to do it, step by step            60 Hz        HFSM runtime (hfsm/hfsm-runtime.md)
        │ verbs
        ▼
Verbs                      atomic capabilities using ports       60 Hz        hfsm/verbs.md, hfsm/verb-catalogue.md
        │ commands / tickets
        ▼
Ports → ECS (body), Box3D, Recast, TQS
```

### Why each technique sits where it does

| Level | Technique | Reason |
|---|---|---|
| Squad / platoon | **HTN** | Tactics are known recipes (bound, flank, clear a building). Designers stay in control; plans are predictable and cheap. |
| Individual "what now" | **Dual utility** | Many competing wants (survive, fight, heal, obey the job, eat, rest). Smooth, tunable, personality-driven. |
| Execution | **HFSM** (StateTree-authored, custom runtime) | Step sequences, interruption, waiting on async tickets, clean Exit. |
| Long-horizon sandbox life | **GOAP** | Open-ended chains ("hungry, no money → sell loot → buy food"), covert agendas. |

### Golden rules

1. **Constraints are never weights.** Safety rules (friendly-fire lane, visibility-gated fire, one claimant per job, hands ready, open-ground rule) are hard preconditions or enter conditions. Weights only express preference.
2. **Individuals keep authority over survival.** The squad assigns a role or job; the individual's utility can still choose `TakeCover` over the job. A refusal returns the job to the board.
3. **Every layer reads beliefs, never truth.** All inputs are blackboard facts derived from tracks (see `03-memory-beliefs/derived-facts.md`).
4. **Exit always cleans up.** Leaving an HFSM state releases tickets, reservations, props and restores hands.
5. **Hysteresis everywhere.** Utility inertia, HTN method commitment, HFSM transition cooldowns.

## Data

| Contract | Producer | Consumer | Doc |
|---|---|---|---|
| `FSquadWorldState` (flags + values) | Squad sensors | Squad HTN | `htn/squad-htn.md` |
| Roles, sectors, elements | Squad HTN operators | Utility considerations, HFSM | `htn/operators.md` |
| Jobs + claims | HTN operators, duty rosters, hazard callouts | Utility (`DoJob` options), allocator | `05-squads-factions/job-board-and-claims.md` |
| Blackboard facts | Beliefs, perception, morale, TQS | Utility, HFSM conditions, HTN sensors | `01-core-runtime/blackboard-layout.md` |
| Selected option + target | Utility | HFSM (`Reselect` transition) | `utility/utility-ai.md` |
| Verb params + memory | Cooker | HFSM runtime | `hfsm/verbs.md` |

All conditions, considerations and preconditions share the **condition VM** (`01-core-runtime/condition-vm.md`).

## Runtime

### One AI tick (near tier, simplified)

```
1. Drain tickets / wake queue
2. Perception (30 Hz staggered) → beliefs → derived facts
3. Squad sensors + HTN (1–2 Hz or on trigger) → roles, jobs
4. Job allocator (event-driven)
5. Utility (5–10 Hz staggered or on interrupt event) → Reselect events
6. HFSM TickGroup per program (60 Hz) → verbs → commands / tickets
7. Publish command buffers
```

### Interrupt path

Critical events (grenade imminent, damaged, under fire, grabbed) set **event bits** that:
- force an immediate utility evaluation (top-ranked Emergency bucket),
- are visible to HFSM transitions on the same tick,
- may trigger a squad replan.

### LOD

| Tier | Squad | Utility | HFSM |
|---|---|---|---|
| Near | Full HTN, 1–2 Hz | 5–10 Hz | Full program, 60 Hz |
| Far | HTN 0.5–1 Hz | 1–5 Hz | Far program (coarse verbs) |
| Very far | A-Life goals only | Goal utility | none |

## Interfaces

- **Inputs:** blackboard facts, squad world state, job board, event bits, ticket results.
- **Outputs:** commands (move, aim, fire, use item, stance), callouts (sound events), jobs, reservations, trace records.

## Parameters

| Parameter | Default | Range | Unit |
|---|---|---|---|
| Utility re-evaluation rate | 7 | 2–10 | Hz |
| Squad replan periodic check | 3 | 1–10 | s |
| HTN decomposition budget | 256 | 64–1024 | steps |
| HFSM tick rate | 60 | 30–60 | Hz |
| Max plans per AI tick | 4 | 1–8 | plans |

## Budgets

See `16-performance/` (or `15-testing-quality/performance-and-scale.md`). Decision layers combined: ~2.2 ms average on the AI thread at 100 near agents (utility 0.4, HFSM 1.2, HTN 0.3, jobs 0.1, aim 0.2).

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| HTN finds no valid method | Every compound has a fallback method; root fallback `HoldAndFight` / `Idle` |
| Utility bucket empty | Idle bucket always has a constant-score fallback |
| Verb fails | HFSM `OnFailed` transitions; utility cooldown on the option |
| Job never claimed | Orphan-job detector; squad replans |
| Budget exceeded | Deferred by priority, see degradation order |

## Debugging

- Squad "Why?" trace: plan, method trace, rejected methods with explained preconditions.
- Utility decision record: every option, every consideration (raw → normalized → curve → score).
- HFSM: active path, transitions with reasons, verb statuses, live highlight in the StateTree editor.
See `14-tools/debugging/`.

## Tests & KPIs

- Golden tests: HTN world state → plan; utility fixtures → option ranking.
- Scenario invariants: one claimant per heal/grenade job; Exit balances Enter; no oscillation above threshold.
- KPIs: switch rate per minute, replans per minute, job orphan time, near-tie decision rate.

## Modding

Mods add HTN methods (injection with priority), utility options and considerations, HFSM subtrees composed from existing verbs, and sandboxed script preconditions at low rate. New verbs/operators need C++.

## Open questions

- Should the platoon layer share the squad HTN runtime or get its own lighter planner? (Current answer: share.)

## See also

- `utility/utility-ai.md`, `hfsm/hfsm-runtime.md`, `htn/squad-htn.md`
- `05-squads-factions/job-board-and-claims.md`
- `18-walkthroughs/clear-building.md`
