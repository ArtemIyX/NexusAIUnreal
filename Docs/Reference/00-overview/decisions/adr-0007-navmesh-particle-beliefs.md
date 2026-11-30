---
title: "ADR-0007: Navmesh particle filter for position beliefs"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0007: Navmesh particle beliefs

## Context
"Last known position" magnets are exploitable. Out-of-sight targets can be anywhere reachable since last contact;
sound gives wedges, not points; squads should eliminate hypotheses by looking.

## Decision
Lost or uncertain tracks use a **particle filter on navmesh polygons** (8–64 particles by importance): predict with
behaviour priors (incl. learned player profile), update with sound/vision/callout likelihoods and **negative
evidence** from squad viewsheds, resample, reinject on collapse; output ≤ 4 modes and expected reappearance points.
Visible tracks use a Gaussian.

## Consequences
- + Natural search, pre-aiming of likely exits, honest uncertainty for TQS (`ThreatHypotheses`).
- − Needs squad viewshed grids and per-tier particle budgets.

See [navmesh-particle-filter](../../03-memory-beliefs/navmesh-particle-filter.md).
