---
title: TQS editor and preview
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 06-spatial-reasoning/tqs/tqs-overview.md
  - 06-spatial-reasoning/tqs/query-catalogue.md
related-adrs:
  - adr-0005-own-tqs-instead-of-eqs
---

# TQS editor and preview

## Purpose

Author Tactical Query System queries (generators → tests → scoring → selection) and preview them **in the editor viewport using the real cooked runtime** through default UE ports — the equivalent of EQS's testing pawn, but running our actual TQS. Also inspects tactical data quality (cover points, horizon, foliage, portals).

## Users

| User | Use |
|---|---|
| Designers | Write and tune queries |
| AI programmers | Add generators/tests, check costs |
| World/generation designers | Check tactical data quality in generated tiles |
| Modders | New queries, overrides |

## Features

- Authoring front-end:
  - **A (initial)**: UE EQS graph editor with descriptor-only classes (`UTqsGen_*`, `UTqsTest_*`) → cooker → `FTqsQuery`.
  - **B (fallback)**: own `UAITacticalQuery` asset (details panel, `FInstancedStruct` arrays).
- Cost-class auto ordering (cheap → nav → ray), branch-and-bound pruning indicator.
- Select modes: Best / TopN / WeightedRandomTopN / DistinctSpaced(N, spacing).
- LOD variants (far tier strips ray tests).
- Viewport preview with markers, live update and per-candidate breakdown.
- Cost estimator.
- PIE "recent executions" per agent.
- Tactical data overlays.

## Asset fields edited

### Query

| Field | Notes |
|---|---|
| `Generators[]` | Type + params (radius, spacing, max count) |
| `Tests[]` | See below |
| `TopK` | Candidates for expensive stages |
| `MaxResults` | Returned results |
| `SelectMode`, `TopN`, `RandomWithin`, `MinSpacing` | Selection |
| `LodVariants` | Near / Far rules (strip ray tests) |
| `Priority` | Normal / Emergency (HazardEscape) |
| `Description`, `Intent` | Docs |

### Test

| Field | Notes |
|---|---|
| `TestId` | From registry |
| `Purpose` | Filter / Score / Both |
| `Context` | Querier, PrimaryThreat, ThreatHypotheses, SquadMembers, Objective, AssignedSector, custom key |
| `Aggregate` | Min / Max / Avg / Weighted (multi-item contexts) |
| `RangeMin/Max` | Physical units |
| `Curve` | LUT preset/spline |
| `Weight` | Score weight |
| `FilterMin/Max` | Filter bounds |
| `Params` | Test-specific (pose, ray points, cost profile) |

## UI layout (text mock)

### Query editor

```
┌ TQS: FindCoverFromThreat   priority Normal   LOD near/far ───────────────────────────────────┐
│ Generators                         │ Tests (cooked order)                                     │
│  CoverPoints     r=25 m  max 192   │  1 NotReserved               Filter          cheap        │
│  TerrainSamples  r=25 s=4 max 64   │  2 CoversFrom(Hyp, Avg)      Both ≥0.6 w1.0  cheap        │
│                                    │  3 InfluenceMap(Danger)      Score w0.8 avoid cheap       │
│ Select: Best   TopK 8   Max 4      │  4 NavDistance(Querier)      Both ≤30 m w0.7  nav         │
│                                    │  5 PathExposure(MinExposure) Score w0.8       nav         │
│                                    │  6 LineOfSight(Threat,crouch) Filter blocked  ray (top K)  │
│                                    │  7 CanFireFrom(Threat)       Score w0.5       ray (top K)  │
├────────────────────────────────────┴──────────────────────────────────────────────────────────┤
│ Est. cost: 256 candidates · 1 Dijkstra · 16 rays · latency 2 ticks · far variant: 0 rays      │
└───────────────────────────────────────────────────────────────────────────────────────────────┘
```

### Viewport preview

```
┌ Preview ─────────────────────────────────────────────────────────────────────────────┐
│ [Place Querier] [Place Threat] [Hypothesis σ 6 m] [+Squad member] [Objective] [Run]   │
│ [Live ☑] [Show filtered ☑] [Show rays ☑] [Seed 42]                                     │
│ Funnel: 212 → cheap 61 → nav 23 → rays 8 → result #1 0.83                              │
│ Candidate #1 (12.4, −3.1): CoversFrom .92 · Danger .95 · Nav 14 m .81 · Exposure .77   │
│                            LOS blocked ✓ · CanFire .60   final 0.83                    │
│ Filtered sample: #57 NotReserved ✗ (Agent 12) · #88 CoversFrom .31 < .6                │
└──────────────────────────────────────────────────────────────────────────────────────┘
```

### Tactical data overlays

```
Overlays: [x] Cover points (mask)  [ ] Horizon/dead ground from marker  [ ] Foliage σ
          [ ] Portals/rooms  [ ] Tree lines/crests  [ ] Danger areas
```

## Validation

| Rule | Severity |
|---|---|
| Ray test not preceded by TopK limit | Error |
| Unknown generator/test/context | Error |
| Score test without weight or range | Error |
| Truth context (e.g. player true position) | Error |
| Emergency query with ray tests or est. latency > 2 ticks | Error |
| Generator max count > 256 candidates total | Warning |
| Test with weight 0 and purpose Score | Warning |
| Far LOD variant still contains ray tests | Error |
| Query never used by any asset | Info |

## Workflows

**Designer: create a query**
1. New query (from template: Cover / FiringPosition / Overwatch / Flank / Search / Ambush).
2. Add generators and tests; set ranges in meters/seconds.
3. Open a test map; place markers; Run with Live on; iterate weights.
4. Check cost estimator; add golden test (fixture world + markers → expected top result region).

**World designer: verify tactical data**
1. Load a generated tile; enable cover point overlay.
2. Inspect masks around buildings and trees; report generation issues.

**Modder**
1. Create query or override by id; reuse registry tests.
2. Validate; add golden test; cook.

## Live preview / debug integration

- PIE: select agent → "recent executions" list → click → replays candidates in viewport with recorded scores.
- Inspector TQS panel links back to the query asset.

## Hot reload

Saving recooks the query; next requests use the new version; in-flight queries finish with the old version.

## CI hooks

- TQS golden tests on cook (fixture worlds).
- Perf gate: estimated and measured cost per query vs budget.
- Changed query → dependency-selected scenarios with KPI diff.

## Integration

Default UE ports (preview without game), real Box3D/nav ports in PIE, cooker (`FTqsQuery`), TQS registry hash, trace system.

## Open questions

- Keep EQS graph editor long-term or move to own asset after ~20 queries — decision checkpoint.

## See also

- [htn-domain-editor.md](htn-domain-editor.md)
- [utility-profile-editor.md](utility-profile-editor.md)
- [../debugging/inspectors.md](../debugging/inspectors.md)
