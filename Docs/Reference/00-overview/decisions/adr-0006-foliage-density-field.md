---
title: "ADR-0006: Foliage density field for visibility"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0006: Foliage density field

## Context
Tarkov-style "bush spheres" are binary and buggy: invisible inside, inconsistent at edges, cheating when shooting from
cover. Detection and aiming used different visibility models.

## Decision
- Visibility = solid occlusion (Box3D ray) × **transmittance** `exp(−Σσ·dl)` through **analytic foliage volumes**
  (σ baked offline from real leaf geometry), plus smoke/gas/fog fields, marched in our own per-tile grid.
- **VisPair** per (observer, target) with per-body-point transmittance is the single source of truth for detection
  and aiming.
- Muzzle flash, sound, tracers and foliage motion create beliefs even when the body is hidden.

## Consequences
- + Continuous, learnable concealment matching what players see; no aimed headshots on hidden heads.
- − Offline baking pipeline for foliage assets; extra per-ray march cost (budgeted with rays).

See [vision-foliage-density](../../02-perception/vision-foliage-density.md), [vision-detection-stages](../../02-perception/vision-detection-stages.md).
