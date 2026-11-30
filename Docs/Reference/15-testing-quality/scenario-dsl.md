---
title: Scenario DSL and Temporal Assertions (L2)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 15-testing-quality/headless-sim-and-mock-ports.md
  - 14-tools/debugging/trace-system.md
related-adrs: []
---

# Scenario DSL and Temporal Assertions (L2)

## Purpose

Let programmers, designers and QA express **intended behaviour** as executable checks: small authored situations run on the real AI systems in the headless sim, verified with **temporal assertions** over many seeds.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Scenario authoring (C++ DSL and asset form) | Statistical distributions (L3 arenas) |
| Temporal assertion library | Performance measurement (L4) |
| Fixtures and procedural world seeds | |
| Failure artifacts (trace, replay) | |

## Concepts

### Scenario anatomy

```cpp
// Sketch
AI_SCENARIO(TwoMedics_OnlyOneHeals, Seeds(64))
{
    auto W = Fixture::OpenField();
    auto Sq = W.SpawnSquad("Military.Default", 4, {0,0,0});
    W.ApplyWound(Sq[2], EWound::HeavyBleed);
    W.RunFor(10.s);
    EXPECT_ALWAYS (W, ClaimCount(EJob::Heal, Sq[2]) <= 1);
    EXPECT_WITHIN (W, 4.s, IsBeingTreated(Sq[2]));
}

AI_SCENARIO(KillZone_NoThirdEntry, Seeds(64))
{
    auto W = Fixture::FarmhouseSmall();
    auto Sq = W.SpawnSquad("Military.Default", 4, W.Poi("RoadSouth"));
    auto Turret = W.SpawnScriptedShooter(W.Room("U1").Door());
    W.RunUntil(Deaths(Sq) >= 2 || 120.s);
    EXPECT_NEVER(W, AgentEntered(Sq, W.Room("U1").Door()) after Deaths(Sq) >= 2);
    EXPECT_EVENTUALLY(W, SquadMethodIs(Sq, "Siege") || SquadMethodIs(Sq, "BreakContact"));
}

AI_SCENARIO(ShotBehind_IdleVsFocused, Seeds(32))
{
    // A: idle guard → orients (head turn) within 0.5 s of sound arrival
    // B: engaged soldier, focus 0.9 → no body turn; squad posts RearSecurity within 3 s
}
```

### Temporal assertions

| Assertion | Meaning |
|---|---|
| `EXPECT_ALWAYS(p)` | `p` holds on every tick |
| `EXPECT_NEVER(p)` | `p` never holds |
| `EXPECT_WITHIN(t, p)` | `p` becomes true within `t` after scenario start or after an anchor event |
| `EXPECT_EVENTUALLY(p)` | `p` true before end |
| `EXPECT_RATE_BELOW(event, r)` | Event rate per minute below `r` (oscillation, replans) |
| `EXPECT_AFTER(a, t, p)` | Within `t` after event `a`, `p` holds |
| `EXPECT_FRACTION(p, ≥x)` | Across seeds, fraction of seeds where `p` holds ≥ x (soft behaviours) |

Predicates read **trace records and snapshot**, e.g. `ClaimCount`, `SquadMethodIs`, `AgentEntered`, `FiredWithoutVisiblePoint`, `StageOf(agent,target)`, `InEnemyViewshed`, `HandsState`.

### Standard scenario library

| Area | Scenario |
|---|---|
| Coordination | Two medics; one grenade thrower per job; one rescuer for grabbed teammate |
| Anti-funnel | Kill zone → no third entry; siege switch |
| Perception | Idle vs focused shot behind; footstep masked during firefight; downwind approach undetected |
| Vision fairness | No aimed fire at non-visible points; foliage shooter → suppression not headshots |
| Open terrain | No open crossing in enemy viewshed under fire without smoke/superiority; flank angle 60–120°; counter-sniper drill |
| CQB | ClearBuilding branches A/B/C |
| Morale | Leader death cascade (bandits) vs rally (military); zealots never surrender |
| Social | Neutral never fires without Warning unless attacked |
| Hazards | Perceived grenade escape; unperceived → no reaction; molotov blocks doorway |
| Daily life | Duty coverage; slot uniqueness; interrupt layers; resume |
| A-Life | Promotion invisible placement; mid-fight join; inventory consistency |
| Learning | Peek bias cap; style change decay; no survivors → no faction learning |
| Creatures | ≤ 2 simultaneous lunges; territorial heavy stops at boundary |

### Fixtures and world seeds

- Hand fixtures for precise setups (`OpenField`, `FarmhouseSmall`, `ForestEdge`, `VillageStreet`, `SwampReeds`, `IndustrialYard`, `LabCorridor`).
- **Procedural coverage**: the same scenario runs on N world-gen seeds selecting matching POIs (e.g. "any two-storey building"), catching shapes nobody authored.

### Asset form (designers)

A `UAIScenarioAsset`: fixture/seed selector, spawns, scripted events (timeline), assertions chosen from a library with parameters. Cooked to the same runtime as C++ scenarios.

## Data

- Scenario registry with tags (`coordination`, `perception`, `cqb`, …) and **asset dependencies** captured by the cooker for MR selection.
- Failure bundle: seed, `.aitrace` (Full level for the failing seed), replay bundle, assertion message with first failing tick.

## Runtime

1. Select scenarios (all nightly; affected subset on MR).
2. Run seeds in parallel processes.
3. Evaluate assertions online (cheap) on probe step.
4. On failure: re-run that seed with Full trace; store bundle.

## Interfaces

- `AI_SCENARIO(Name, Seeds(n), Tags(...))` macro; `FScenarioWorld` facade over `FHeadlessSim`.
- CLI: `AIScenarioRunner --filter tag:cqb --seeds 64 --repro seed=17`.

## Parameters

| Parameter | MR | Nightly |
|---|---|---|
| Seeds | 16 | 64 |
| World-gen seeds per procedural scenario | 4 | 32 |
| Max sim time per scenario | 180 s | 600 s |

## Budgets

Each scenario × 16 seeds < 30 s wall on CI.

## Failure modes & fallbacks

| Problem | Handling |
|---|---|
| Soft behaviour sometimes fails | Use `EXPECT_FRACTION`, never loosen hard invariants |
| Scenario depends on exact numbers | Assert directions/bounds, not exact values |
| Fixture outdated after content change | Fixtures are versioned assets validated by cooker |

## Debugging

Open the failure bundle in the trace viewer → timeline jumps to the first failing tick; agent "Why?" panels show decisions.

## Tests & KPIs

Scenario pass rate per tag; time-to-repro; number of scenarios per system (≥ 1 per intended behaviour, see Definition of Done).

## Modding

Modders author scenario assets; the modkit runner executes them on mod content.

## Open questions

- Visual scenario editor vs timeline in details panel.

## See also

- [arenas-and-calibration.md](arenas-and-calibration.md), [definition-of-done.md](definition-of-done.md)
- Walkthroughs folder: `clear-building.md` (the ClearBuilding branches used as scenarios)
