---
title: Weight fitting (decision fixtures)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [utility-ai.md, ../../15-testing-quality/sensitivity-and-regression.md]
related-adrs: [adr-0004]
---

# Weight fitting (decision fixtures)

## Purpose

Weights are not guessed. Designers **specify expected decisions** in fixtures; a solver finds weights that satisfy them with the largest margin or reports conflicts. Then scenario tests, arenas and sensitivity sweeps verify the result.

## Responsibilities / Non-goals

- **Responsible for:** fixture format, log-space solver, conflict reporting, margin reporting, CI golden tests from fixtures.
- **Not responsible for:** curve shapes (authored from meaning), bucket structure (authored first).

## Concepts

### Workflow

1. **Structure first** — buckets and enter conditions.
2. **Curves from meaning** — "health starts to matter below 60%, urgent below 25%".
3. **Decision fixtures** — facts → expected ordering.
4. **Fit** — log-space solver.
5. **Verify** — scenarios, arenas, metamorphic tests, sensitivity sweeps, decision margins.
6. **Tune against reality** — counterfactual replay of playtest traces.

### Fixture format

```yaml
fixture: LowAmmoExposed
profile: Combat.Human
facts: { MagFraction: 0.1, ExposureToThreats: 0.8, ThreatClosingSpeed: 4.0, HasSidearm: 1 }
expect: [EmergencySidearm, TakeCover, Reload]     # strict order of the first three
min_margin: 0.05
---
fixture: LowAmmoSafe
facts: { MagFraction: 0.1, ExposureToThreats: 0.1, ThreatClosingSpeed: 0 }
expect_first: Reload
---
fixture: BleedingUnderFire_NoCover
facts: { BleedRate: 3.0, ExposureToThreats: 0.9, CoverMeClaimed: 0 }
expect: [TakeCover, Heal]
---
fixture: BleedingUnderFire_Covered
facts: { BleedRate: 3.0, ExposureToThreats: 0.9, CoverMeClaimed: 1 }
expect: [Heal, TakeCover]
```

Personality can be pinned (`personality: {Aggression: 0.8}`) to fix fixtures for archetypes.

### Why log space

Score is a product, so:

```
log S_o = log W_o + Σ_i log c_{o,i}(facts) + log Comp_o + log P_o
```

Given fixed facts, everything except `log W_o` is a constant. "A > B with margin m" becomes:

```
log W_A − log W_B ≥ log(1+m) − (K_A − K_B)
```

a **linear inequality** in `w = log W`. The full set is a linear program:

```
maximize  t
subject to  w_A − w_B − t ≥ b_AB     for every expected pair
            w_min ≤ w_o ≤ w_max      declared weight ranges
            w_o = fixed              for locked weights
```

If `t < 0` the fixtures are contradictory; the solver reports the **minimal conflicting subset** (IIS) so designers see which expectations clash.

## Data

```cpp
// Sketch
struct FDecisionFixture {
    FName Id; FName Profile;
    TMap<FName, float> Facts;
    FPersonality PinnedPersonality;     // optional
    TArray<FName> ExpectedOrder;        // or ExpectFirst
    float MinMargin = 0.05f;
};
```

Assets: `UAIDecisionFixtureSet` per profile. Stored next to the profile.

## Runtime

Editor/CI only. No runtime cost.

### Solver

- Small LP (simplex or interior point; dozens of variables, hundreds of constraints).
- Compensation is near-linear in log space for small n; solver iterates: solve → recompute constants → re-solve (2–3 passes).
- Output: weights, achieved margin per fixture, IIS on failure.

### Editor panel

- Fixture list with pass/fail and margins.
- Lock/unlock weights; "Fit" button; diff of proposed weights vs current.
- Per fixture: full decision record (same view as runtime trace).

## Interfaces

- Reads: cooked profile, curves, library entries.
- Writes: proposed weights (designer accepts), CI golden test results.

## Parameters

| Parameter | Default |
|---|---|
| Default min margin | 0.05 |
| Weight bounds | declared per option (default 0.1–2.0) |
| Solver passes | 3 |

## Budgets

Seconds per profile in editor; CI runs all fixture sets on every cook of affected assets.

## Failure modes & fallbacks

| Problem | Response |
|---|---|
| Infeasible fixtures | IIS report; designer edits fixture, curve or adds/splits an option |
| Tiny margins | Flag fragile decisions; add inertia or reshape curve |
| Overfitting fixtures | Arenas and metamorphic tests catch behaviour regressions not covered by fixtures |

## Debugging

Margin histogram over all fixtures; fixtures sorted by margin; link from runtime near-tie telemetry to the closest fixture.

## Tests & KPIs

- All fixtures pass in CI (golden).
- KPI: median fixture margin; number of fixtures per option (coverage).
- Counterfactual replay: number of changed decisions in recorded traces after a weight change.

## Modding

Mods ship fixtures with their profiles; validation runs them at cook time.

## Open questions

- Allow solver to also propose curve midpoint shifts (non-linear) or keep curves designer-only (current: designer-only).

## See also

`utility-ai.md`, `consideration-library.md`, `../../15-testing-quality/sensitivity-and-regression.md`
