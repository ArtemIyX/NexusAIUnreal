---
title: Statistical Arenas and Calibration (L3)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 15-testing-quality/headless-sim-and-mock-ports.md
  - 15-testing-quality/kpi-catalogue.md
related-adrs: [adr-0008]
---

# Statistical Arenas and Calibration (L3)

## Purpose

Some behaviour is a **distribution**, not a yes/no fact: hit probability by range, time-to-kill, win rates, detection times. Arenas run the same matchup hundreds or thousands of times (seeded) and compare measured distributions against **target bands**. Arenas also **calibrate** far-tier and very-far (statistical) simulation against near-tier fights so LOD changes never change who wins.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Distribution measurement with confidence intervals | Single-behaviour checks (L2) |
| Target bands per archetype/doctrine | Hand-tuning by feel only |
| Calibration near ↔ far ↔ statistical | |
| Fitting tools (aim parameters, combat coefficients) | |

## Concepts

### Arena types

| Arena | Measures | Target example |
|---|---|---|
| **Hit curves** | P(hit) by distance × target state (static/moving, exposed/partial) × shooter state (stance, rested, stressed) per archetype | Rookie @200 m static exposed: 8–15% per shot |
| **Time-to-first-hit / TTK vs player bot** | Distribution of time from player becoming visible to first hit / death | Veteran squad vs exposed bot at 80 m: median TTFH 1.2–2.0 s |
| **Matchups** | Win rate, casualties, duration per faction × terrain | Military 4 vs Bandit 6 in forest: military wins 55–70% |
| **Detection** | Time to Identified by light, foliage, stance, distance | Crouched in medium bush, 40 m, day: median 6–12 s, 10% undetected after 60 s |
| **Hearing** | Detection distance per sound category × noise floor | Walking on gravel, quiet: 25–35 m |
| **Smell** | Detection by wind angle and wound state | Downwind walk at 40 m: < 5% detection |
| **Creatures** | Lunge rate, grab rate, escape rate, pack win rates | Wolf pack (5) vs lone rifleman: player bot survives 30–50% |
| **Grenades** | Escape outcomes by perception and fuse | Perceived at 3 m, normal fuse: ≥ 70% survive |
| **Hazards** | Shelter success under emission | ≥ 95% of aware agents with shelter access |

### Calibration (near ↔ far ↔ statistical)

```
Same matchup (gear, skill, terrain class, starting distance)
   → run as NEAR (full sim)                ×1000 seeds
   → run as FAR (sampled shots)            ×1000 seeds
   → run as VERY FAR (Lanchester model)    ×1000 seeds
Compare: win rate, casualty distribution, duration, ammo used
Fit:     far error-sampling params and statistical coefficients to minimize divergence
Gate:    |win rate difference| ≤ 5 pp, casualty means within 10%
```

Creature encounters (predator/prey, creature vs human) are calibrated the same way.

### Fitting tools

| Tool | Fits |
|---|---|
| Aim fitter | `AcquireTau`, `ErrorFloorDeg`, `TrackingPenalty` to target hit curves |
| Combat model fitter | Lanchester coefficients, terrain cover factors, surprise multiplier |
| Detection fitter | Vision gain weights to target detection-time distributions |
| Utility weight solver | Log-space fixture solver (see utility docs) — validated here by arenas |

Fitters propose parameter changes as a diff; designers accept, then the regression baseline updates.

## Data

```yaml
# Sketch of an arena asset
arena: HitCurve_Rookie_AK
shooter: { archetype: Rookie.Bandit, weapon: AK74, stance: [Stand, Crouch] }
target:  { state: [Static, LateralRun], exposure: [Full, Partial50] }
distances: [25, 50, 100, 150, 200, 300]
shots_per_sample: 10
seeds: 1000
targets:
  - { distance: 100, state: Static, exposure: Full, stance: Stand, p_hit: [0.25, 0.40] }
  - { distance: 200, state: Static, exposure: Full, stance: Stand, p_hit: [0.08, 0.15] }
```

Results stored as JSON with CI bounds; dashboards plot curves over time.

## Runtime

- Parallel processes, each running a batch of seeds in the headless sim.
- Statistics: Wilson intervals for proportions; bootstrap for medians; KS test for distribution shape regressions.
- **Sequential testing** on MRs: stop early when clearly inside/outside the band to save CI time.

## Interfaces

`AIArenaRunner --arena HitCurve_* --seeds 1000 --out results.json --compare baseline.json`

## Parameters

| Parameter | MR | Nightly |
|---|---|---|
| Seeds per arena | 200 (sequential) | 1000 |
| Confidence | 99% | 99% |
| Calibration gate (win rate) | ±5 pp | ±5 pp |

## Budgets

Full nightly arena suite < 2 h on CI farm. MR subset < 15 min.

## Failure modes & fallbacks

| Problem | Handling |
|---|---|
| Target band unachievable with current curves | Fitter reports conflict; design discussion, not silent band change |
| Calibration drift after combat code change | Re-fit statistical coefficients; gate blocks until refit |
| Player bot too weak/strong | Bot profiles are versioned; bot changes require baseline refresh |

## Debugging

Any arena sample can be replayed by seed with Full trace (e.g. "show me a rookie hit at 300 m").

## Tests & KPIs

Arena pass rate; calibration divergence; drift over time charts. See [kpi-catalogue.md](kpi-catalogue.md).

## Modding

Mods can ship arena assets for their weapons/creatures; validation warns if their archetypes fall outside base-game bands (informational).

## Open questions

- Which player bot behaviours best represent real players (use L5 telemetry to tune bots).

## See also

- [sensitivity-and-regression.md](sensitivity-and-regression.md), [../16-performance/budgets.md](../16-performance/budgets.md)
