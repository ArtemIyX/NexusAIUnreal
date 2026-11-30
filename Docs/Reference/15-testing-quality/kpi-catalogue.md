---
title: AI KPI Catalogue
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 15-testing-quality/test-strategy.md
related-adrs: []
---

# AI KPI Catalogue

## Purpose

One list of **measurable indicators** for AI behaviour, fairness and performance, used consistently by scenarios (L2), arenas (L3), soak (L4), playtest telemetry (L5), regression diffs and dashboards. Each KPI has a definition, source, and target band or direction.

## Responsibilities / Non-goals

- Define KPIs once; all tools reference KPI ids.
- Not a design document for behaviours; targets come from design and are tuned.

## Concepts

KPI kinds:
- **Invariant** — must be zero/true always.
- **Band** — must stay inside [min, max].
- **Direction** — used in metamorphic tests.
- **Monitor** — tracked, no gate.

## Data

### Coordination & decision quality

| Id | Definition | Kind | Target |
|---|---|---|---|
| `coord.double_claims` | Jobs with claimants > max | Invariant | 0 |
| `coord.leaked_reservations` | Claims whose owner can't hold them | Invariant | 0 |
| `dec.switch_rate` | Utility option switches per agent-minute | Band | ≤ 6 (combat), ≤ 1 (idle) |
| `dec.near_tie_rate` | Decisions with margin < 5% | Monitor | ↓ |
| `htn.replans_per_min` | Squad replans per minute | Band | ≤ 4 |
| `htn.plan_thrash` | Replans > 6/min events | Invariant | 0 (anomaly) |
| `liveness.stuck` | Agents with move intent and no progress > 5 s | Band | < 0.5% agent-minutes |

### Fairness

| Id | Definition | Kind | Target |
|---|---|---|---|
| `fair.fire_without_visibility` | Aimed shots without visible point tested in window | Invariant | 0 |
| `fair.truth_leak` | Omniscience detector hits | Invariant | 0 |
| `fair.neutral_fire_without_warning` | Neutral group lethal fire without Warning step (not attacked) | Invariant | 0 |
| `fair.simultaneous_attackers` | Max agents engaging same target concurrently vs tokens | Invariant | ≤ tokens |
| `fair.time_to_first_hit` | From target visible to first hit | Band | per archetype |
| `fair.friendly_fire_rate` | FF hits / total hits | Band | ≤ configured |

### Combat

| Id | Definition | Kind | Target |
|---|---|---|---|
| `cmb.engagement_range` | Distribution of engagement distances | Band | median 30–150 m |
| `cmb.exposed_time_under_fire` | Seconds in enemy viewshed while under fire per member | Direction ↓ | — |
| `cmb.open_crossing_violation` | Open crossing in contact without smoke/superiority | Invariant | 0 |
| `cmb.flank_share` | Fights decided by flank vs frontal | Monitor | ↑ |
| `cmb.funnel_deaths` | Deaths in same doorway after 2 deaths there | Band | ≤ 0.1 per fight |
| `cmb.hit_curve` | P(hit) by range/state per archetype | Band | per arena |
| `cmb.counter_sniper_outcome` | hidden/flanked/countered/withdrew shares | Monitor | — |

### Perception & beliefs

| Id | Definition | Kind | Target |
|---|---|---|---|
| `per.detect_time` | Time to Identified by condition | Band | per arena |
| `per.hearing_distance` | Detection distance per sound category | Band | per arena |
| `bel.search_success` | Lost target re-acquired within search window | Monitor | — |
| `bel.phantom_persistence` | Phantom tracks alive beyond limit | Invariant | 0 |

### Morale, social, daily life

| Id | Definition | Kind | Target |
|---|---|---|---|
| `mor.breakdown_mix` | Rout/surrender/berserk/... shares per faction | Band | per doctrine |
| `mor.fake_surrender_rate` | Fake surrenders / surrenders | Band | ≤ 3% |
| `life.duty_coverage` | Required duties filled | Band | ≥ 100% outside combat |
| `life.activity_entropy` | Variety of activities per agent-day | Band | ≥ threshold |
| `life.resume_rate` | Interrupted activities resumed after false alarm | Monitor | — |

### A-Life, LOD, ecology

| Id | Definition | Kind | Target |
|---|---|---|---|
| `lod.visible_popin` | Promotions placed in player view | Invariant | 0 |
| `lod.inventory_mismatch` | Concrete inventory changed across tiers | Invariant | 0 |
| `lod.calibration_div` | Win-rate difference near vs far vs statistical | Band | ≤ 5 pp |
| `eco.population_band` | Per-species population within bands over 100 h | Band | — |
| `eco.extinction_species` | Creature species globally extinct | Invariant | 0 |
| `eco.active_factions` | Active (non-destroyed) factions over 500 accelerated h | Band | design band (no permanent monoculture) |
| `eco.reemergence_violations` | Re-emergence before min dormant time or inside player perception | Invariant | 0 |

### Learning

| Id | Definition | Kind | Target |
|---|---|---|---|
| `learn.modifier_budget` | Total adaptation modifiers vs budget | Invariant | ≤ budget |
| `learn.player_winrate_trend` | Player win rate over playthrough | Band | no collapse |
| `learn.style_change_detect` | Engagements until old adaptation below threshold | Band | ≤ N |

### Performance

| Id | Definition | Kind | Target |
|---|---|---|---|
| `perf.ai_tick_p99` | AI thread tick p99 | Band | ≤ 11 ms (client) |
| `perf.worker_core_ms` | AI worker core-time/frame | Band | ≤ 6.5 ms peak |
| `perf.ray_saturation` | % frames at ray cap | Monitor | — |
| `perf.overload_steps` | Degradation steps per hour on min-spec | Band | low |
| `perf.mem_peak` | AI runtime memory | Band | ≤ ~35 MB shipping |

## Runtime

KPI collectors subscribe to trace records; computing KPIs never requires extra AI instrumentation beyond the trace.

## Interfaces

KPI JSON schema: `{ id, value | distribution, ci, samples, context }`.

## Parameters

Bands are stored in a KPI-targets asset per branch; changes reviewed.

## Budgets

Collectors cost < 2% of sim time in headless runs.

## Failure modes & fallbacks

A KPI without collector = not usable in gates; listed as "monitor pending".

## Debugging

Every KPI value links to contributing seeds/traces.

## Tests & KPIs

This document *is* the KPI definition list.

## Modding

Mod content is measured with the same KPIs in the modkit (informational).

## Open questions

- Final numeric bands for archetype hit curves (come from early arenas).

## See also

- [arenas-and-calibration.md](arenas-and-calibration.md), [sensitivity-and-regression.md](sensitivity-and-regression.md)
