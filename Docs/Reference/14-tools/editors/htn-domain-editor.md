---
title: HTN domain editor
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 04-decision/htn/squad-htn.md
  - 04-decision/htn/operators.md
  - 04-decision/htn/doctrine.md
related-adrs:
  - adr-0003-htn-for-squads
---

# HTN domain editor

## Purpose

Author squad, platoon and pack HTN domains: compound tasks, methods (preconditions, priorities, considerations, commitment), subtasks and operator parameters; squad world-state schemas; doctrine overlays; mod method injection. Provides **plan preview**, golden tests, live highlighting of running squads, hot reload and CI hooks.

## Users

| User | Use |
|---|---|
| Designers (tactics) | Write methods and doctrine |
| AI programmers | Add operators and sensors, review budgets |
| Modders | Inject methods, add doctrines |
| QA | Run golden tests, inspect squad behaviour |

## Features

- Tree editor with folding, search, breadcrumbs.
- Operator palette (registry): params, expected effects, invariants, runtime behaviour summary.
- Condition editor over squad world-state schema (autocomplete, type check).
- Plan preview with world-state presets, method trace and rejected-method explanations.
- Doctrine overlay (per faction weights, disabled methods, thresholds).
- Mod injection view.
- Golden tests panel.
- Live debug (squad method trace, current step, job board).
- Decomposition budget/recursion analysis.

## Asset fields edited

### `UAIHtnDomain`

| Element | Fields |
|---|---|
| Compound | `Name`, `Description`, `Methods[]` (ordered) |
| Method | `Name`, `Priority`, `Precondition` (VM), `Considerations[]` (utility among valid), `MinDuration`, `Cooldown`, `Subtasks[]`, `Intent` |
| Subtask | Kind (Compound / Primitive), reference, parameter bindings (world-state keys, TQS query refs, literals) |
| Primitive (operator use) | `OperatorId`, `Params`, overridden `Invariant` (optional), `Timeout` |
| Domain | `WorldStateSchema` ref, `Budget` (max decomposition steps), `RootTask` |

### `UAISquadWorldStateSchema`

Flags and values (name, type, unit, range, sensor producer) — same rules as blackboard keys.

### `UAIDoctrine`

Method weight multipliers, disabled methods, thresholds overrides (e.g. stalemate timer), callout language, ROE flags.

### Golden test asset

World-state values → expected plan (operators sequence) and/or method trace.

## UI layout (text mock)

### Main editor

```
┌ HTN Domain: HTN_HumanSquad   schema: SWS_Human   budget 256 ───────────────────────────────┐
│ [Search…] [+ Compound] [+ Method] [Validate] [Golden tests] [Doctrine ▾ Military] [Live ▾]  │
├────────────────────────────────────────┬──────────────────────────────────────────────────────┤
│ ▾ SquadRoot                            │ Method: FlankAssault                                 │
│   ▸ HandleEmergency                    │ Priority 50   MinDuration 20 s   Cooldown 30 s       │
│   ▾ Combat                             │ Intent: "Fix with BOF, flank via dead ground"        │
│     ▸ BreakContact         p90         │ Pre: EnemyKnown && Outnumber >= 1.5 &&                │
│     ▸ Ambush               p80         │      CoveredApproachExists                           │
│     ▸ Siege                p70         │ Considerations: ForceRatio [0,3] lin · FireSup [-1,1] │
│     ▸ ClearBuilding        p60         │ Subtasks:                                            │
│     ▾ FlankAssault  ◄      p50         │  1 ⚙ SplitElements(rule=BOF_Maneuver)                 │
│     ▸ BoundingAdvance      p40         │  2 ⚙ SupportByFire(element=BOF, target=ThreatCluster) │
│     ▸ HoldAndFight (fallback)          │  3 ⚙ WaitUntil(FireSuperiority > 0.3, 30 s)           │
│   ▸ Search                             │  4 ⚙ MoveVia(element=Maneuver, q=DeadGroundCorridor)  │
│   ▸ Peaceful                           │  5 ⚙ ShiftFire(BOF, away=ManeuverLine)                │
│                                        │  6 ▣ Assault(Maneuver)                                │
├────────────────────────────────────────┴──────────────────────────────────────────────────────┤
│ Operator palette: SplitElements · AssignRole · PostJob · MoveElement · WaitUntil · ShiftFire … │
└───────────────────────────────────────────────────────────────────────────────────────────────┘
```

### Plan preview

```
┌ Plan preview  preset: [OpenField_Contact ▾]  ───────────────────────────────────────┐
│ EnemyKnown ☑  EnemyInBuilding ☐  Outnumber [1.8]  FireSup [0.1]  CoveredApproach ☑   │
│ RangeBand [Medium ▾]  Morale [0.7]  HaveSmoke ☑  …                                   │
│ → Combat[4] → FlankAssault                                                          │
│   SplitElements · SupportByFire · WaitUntil · MoveVia · ShiftFire · Assault(...)     │
│ Rejected: BreakContact (ForceRatio 1.8 ≥ 0.7 ✗) · Siege (EnemyInBuilding ✗)          │
│ Steps used 41/256 · depth 5                                                         │
│ [Save as golden test]                                                               │
└─────────────────────────────────────────────────────────────────────────────────────┘
```

### Doctrine overlay

```
Doctrine: Bandits   FlankAssault ×0.6 · Ambush ×1.3 · BoundingAdvance disabled
                    Stalemate escalate 60 s · ROE: warning shot optional
```

## Validation

| Rule | Severity |
|---|---|
| Compound without fallback method | Error |
| Unbounded recursion (no terminating method reachable) | Error |
| Unknown operator / world-state key / TQS query | Error |
| Operator params type mismatch | Error |
| Fuzzed world states exceed decomposition budget | Error |
| Doctrine disables all methods of a compound | Error |
| Method unreachable (preconditions implied false by higher priorities) | Warning |
| Methods that can flip without MinDuration/Cooldown | Warning |
| Missing intent text | Warning |
| Mod injection with duplicate priority | Warning |
| Golden test outdated (expected plan references removed operator) | Error |

## Workflows

**Designer: new tactic**
1. Add method → priority → preconditions → intent.
2. Add subtasks from palette; bind params to world-state keys and TQS queries.
3. Preview with presets; adjust.
4. Save as golden test.
5. Run related scenarios → KPI diff.

**Designer: debug squad in game**
1. PIE → select squad in overlay → Live view highlights method trace and current step.
2. Click rejected method → explain values.
3. Edit precondition → save → hot reload.

**Modder: inject a method**
1. Create injection asset: target compound + priority + method definition.
2. Preview plan with base + mod.
3. Validate (collisions, budget) → cook mod.

## Live preview / debug integration

- Live mode: squad picker; current plan, step, job board, elements; rejected methods updated on each replan.
- Breakpoint-lite: pause on "squad plans method X".

## Hot reload

- Save → recook domain → squads replan at next trigger; active operators receive `Abort` and release resources before switching.

## CI hooks

- Golden tests run on every cook.
- Plan budget fuzz (random world states) nightly.
- Changed domain → dependency-selected scenarios (e.g. ClearBuilding, open-terrain arenas) with KPI diff.

## Integration

Cooker (method/compound/primitive tables), condition VM, operator registry, trace system, TQS editor (query refs).

## Open questions

- Graph view for very large domains — start with tree + search.

## See also

- [faction-doctrine-editors.md](faction-doctrine-editors.md)
- [tqs-editor-and-preview.md](tqs-editor-and-preview.md)
- [../debugging/editor-live-debug.md](../debugging/editor-live-debug.md)
