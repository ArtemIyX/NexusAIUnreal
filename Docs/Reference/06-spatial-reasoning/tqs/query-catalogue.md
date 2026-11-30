---
title: TQS query catalogue
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [generators.md, tests.md]
related-adrs: [adr-0005-own-tqs-instead-of-eqs]
---

# TQS query catalogue

Every query used by the designs, with default composition. All are data assets; weights and ranges are tuned per doctrine/species. Notation: **F** = filter, **S(w)** = score with weight, ctx in parentheses.

## Combat (individual)

### FindCover
- Use: TakeCover option, `MoveToTacticalPoint`.
- Generators: `CoverPoints(25 m)` + `TerrainSamples(25 m, 4 m)`.
- Cheap: F `NotReserved`, F `NotInvalid`, F `CoversFrom(ThreatHypotheses, Weighted) ≥ 0.6`; S(1.0) CoversFrom; S(0.6) Protection; S(0.5) WeaponRange(PrimaryThreat); S(0.4) SquadSpacing; S(0.8) InfluenceMap(DangerMemory, avoid); S(0.5) HazardAt(arrival, avoid).
- Nav: F NavDistance ≤ 30 m; S(0.7) NavDistance (closer better); S(0.8) PathExposure (less better).
- Ray (top 8): F LineOfSight(PrimaryThreat, crouch pose) blocked.
- Select: WeightedRandomTop3. Priority: Combat.

### FindFiringPosition
- Like FindCover plus Ray S(0.8) `CanFireFrom(PrimaryThreat)`; prefers PeekLeft/Right/Over flags; S(0.4) Concealment.
- Variant `FindFiringPosition.Window` uses `PortalPoints(windows)`.

### FindViewpoint
- Use: target hidden in foliage; flank for a better angle.
- Generators: `NavRing(hypothesis mode, 15–40 m)` + `CoverPoints`.
- S(1.0) foliage transmittance toward mode (ray, top-K), S(0.6) CoversFrom other threats, S(0.5) PathExposure.

### GrenadeArc / SmokeThrow
- Generator: `ArcSamples(target = hypothesis mode, item)`.
- Cheap: F friendlies not within harm radius of landing; S(1.0) landing near mode weight; S(0.5) target-in-cover bonus.
- Ray: F `ArcClear` (ceiling, bounce-back). Select: Best. Priority: Combat.

### HazardEscape (Emergency)
- Generator: `EscapeRing(hazard, timeBudget)` (precomputed ring + room exits + nearest cover).
- Cheap: F outside predicted lethal footprint at t, or Protection behind hard cover relative to hazard; S(1.0) safety margin; S(0.4) keep-weapon-facing-threat.
- Nav: F `ReachableBefore(TimeToEffect)`.
- No ray stage (latency). Fallback: move directly away + DiveProne. Priority: Emergency.

### FindRetreatPoint
- Generators: `CoverPoints(60 m)` + `TerrainSamples` behind squad relative to threat.
- S(1.0) InEnemyViewshed (avoid), S(0.8) Distance from threat (more), S(0.6) PathExposure (Retreat profile), S(0.4) toward rally point.

### FindSearchPoint
- Generators: `HypothesisModes(track)` + `UnobservedCells(radius)`.
- S(1.0) ParticleWeight, S(0.6) Unsearched, S(0.5) NavDistance, S(0.4) CoversFrom(other threats). Select: DistinctSpaced(squad size, 8 m).

### Investigate (sound/suspicion)
- `NavRing(stimulus wedge center, 5–15 m)` + `CoverPoints`; S CoversFrom(wedge), S Concealment, S NavDistance.

## Squad / open terrain

### FindOverwatch
- Generators: `MilitaryCrest(facing = threat/sector)` + `CoverPoints(80 m)` + `TreeLineEdge`.
- F CoversFrom(ThreatHypotheses) ≥ 0.5; S(1.0) LineOfSight(sector/exits) (ray); S(0.8) SkylineSilhouette (avoid); S(0.5) Distance 60–120 m band; S(0.4) Concealment.

### FindApproachPoint
- Generators: `CoverPoints` + `TerrainSamples` near objective side.
- S(1.0) InEnemyViewshed (avoid), S(0.8) PathExposure(MinExposure), S(0.6) Distance to entry/objective. Select: DistinctSpaced(element size, 3 m).

### DeadGroundCorridor
- Generator: `DeadGroundCorridor(bearing, maxLen)` (Nav class).
- Output: waypoints + end candidates; S(1.0) FlankAngle 60–120°, S(0.8) PathExposure, F end has LOS potential to enemy flank (ray top-K).

### SupportByFirePosition
- Generators: `CoverPoints` + `MilitaryCrest` + `TreeLineEdge` within weapon band.
- Ray: S(1.0) CanFireFrom(enemy cluster). Cheap: F angle from manoeuvre route ≥ 60° (fire lane safety), S(0.6) Protection, S(0.5) RangeToDesiredBand.

### BoundPoint (FindNextBoundPoint)
- Generators: `CoverPoints` + `CoveredLine` + `PathPoints(route)` 8–25 m ahead.
- S CoversFrom, S InEnemyViewshed (avoid), S progress along route, F SquadSpacing ≥ 4 m.

### SmokeScreenPlacement
- Generator: `WindUpwindPoints(line = route vs enemy)`.
- S(1.0) predicted smoke coverage of route-to-enemy sightline at t+Δ (wind drift model), S(0.5) throw distance feasible; Ray: ArcClear.

### FindAmbushPoint
- Generators: `TreeLineEdge` + `CoverPoints` along `PathPoints(expected route)`.
- S(1.0) LineOfSight to kill zone (ray), S(0.8) Concealment, S(0.6) enfilade angle to route, S(0.5) withdrawal path exposure. Select: DistinctSpaced(squad, 5 m).

### Encircle ring (pack / squad)
- Generator: `NavRing(target belief, r = species/doctrine radius)`.
- S(1.0) angular spread from other members (slots), S(0.6) downwind bias (creatures), S(0.5) Concealment. Select: DistinctSpaced(pack size, angular).

### Security(sector)
- `CoverPoints` + `MilitaryCrest`; S FacingDot(sector), S LineOfSight(sector cells), S CoversFrom.

## CQB

### SelectEntry
- Generator: `PortalPoints(building)`.
- S(1.0) InEnemyViewshed/hypothesis exposure at portal (avoid), S(0.6) NavDistance, S(0.6) InfluenceMap(DangerMemory) (avoid kill zones), S(0.3) door state (open/closed), traversal vulnerability for windows.

### StackPositions
- Generator: `StackSlots(portal, side)`. F NotReserved; Select: DistinctSpaced(N, 0.8 m).

### ClearRoom entry points
- `PortalPoints(room)` + dominant corners; used by entry verbs, not ranked heavily.

## Systems

### MaterializePoint (LOD promotion)
- Generator: `SpawnPoints(graph position, radius)`.
- F on navmesh + clearance; Ray F `NotVisibleToPlayers`; S plausibility for activity (slot/road), S formation spacing. Priority: Low (promotion waits if empty).

### Activity slots (daily life)
- Generator: `SlotsOfActivity`; S ActivityFit, S distance, F NotReserved. Priority: Ambient.

### Target / entity selection
- Generator: `Entities(hostile tracks)`; S threat, visibility, assignment — mostly done in utility; TQS used when spatial tests matter (e.g. targets with clear fire lane).

## See also

[tqs-overview.md](tqs-overview.md), [generators.md](generators.md), [tests.md](tests.md)
