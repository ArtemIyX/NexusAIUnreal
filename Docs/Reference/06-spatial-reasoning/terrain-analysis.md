---
title: Terrain analysis (horizon, crests, tree lines, dead ground)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [tactical-data-generation.md]
related-adrs: [adr-0006-foliage-density-field]
---

# Terrain analysis

## Purpose

In open terrain most cover is the terrain itself: ridges, reverse slopes, ditches, tree lines. This system precomputes **terrain features per tile** so that perception (sound occlusion, vision prefilter), TQS (dead ground, crests), open-terrain tactics and A-Life can reason about terrain in O(1) or near-O(1).

## Responsibilities / Non-goals

**Responsibilities**
- Horizon angle grid (16 directions per cell).
- Crest, military crest, reverse slope detection.
- Tree lines, covered lines (ditches, walls, hedgerows, embankments), danger areas (open fields, roads, clearings, bridges).
- Key terrain (hilltops, isolated buildings, chokepoints).
- Terrain class tags per cell (Open, Forest, Village, Swamp/Industrial).
- Foliage concealment density per cell (coarse, derived from the foliage field).

**Non-goals**
- Fine foliage transmittance for vision rays (see `02-perception/vision-foliage-density.md`).
- Runtime viewsheds (see [influence-maps-and-viewsheds.md](influence-maps-and-viewsheds.md)).

## Concepts

| Term | Meaning |
|---|---|
| Horizon angle | For a cell and a direction: the max elevation angle to terrain in that direction (within range) |
| Dead ground | Ground not visible from a given point due to terrain |
| Crest | Topographic top of a ridge |
| Military crest | Slightly below the crest on the enemy-facing side: observe without being skylined |
| Reverse slope | The side of a ridge facing away from the enemy |
| Covered line | Linear feature giving cover or concealment for movement |
| Danger area | Open area that needs a crossing procedure |

## Data

Sketch:

```cpp
struct FTerrainCell {                // 4 m cells
    int8   HorizonAngle[16];         // quantized degrees (-90..90) per direction
    uint8  Concealment;              // foliage density 0..255
    uint8  Slope;                    // degrees
    uint8  TerrainClass;             // Open, Forest, Village, SwampIndustrial
    uint16 Features;                 // Crest, MilitaryCrest, ReverseSlopeN.., TreeLineEdge,
                                     // CoveredLine, DangerArea, KeyTerrain, Water, Mud
};

struct FTileTerrainData {
    FTileId Tile;
    TArray<FTerrainCell> Cells;      // row-major, CellsX × CellsY
    TArray<FLineFeature> CoveredLines; // polylines with type (ditch, wall, hedge, embankment)
    TArray<FAreaFeature> DangerAreas;  // polygons
    TArray<FKeyTerrain>  KeyTerrain;   // points with type + score
};
```

Memory: a 256×256 m tile at 4 m = 4,096 cells × ~24 B ≈ 100 KB, plus features.

## Runtime

### Horizon computation (stream-in, worker)

For each cell and each of 16 directions, march the heightfield outward up to `HorizonRange` and keep the max elevation angle. Use a coarser heightfield (mip) for distant samples. Neighbour tiles' heightfields are needed at borders, so edges are finalised when neighbours load (border cells flagged provisional).

### Uses of the horizon test

```
IsHiddenByTerrain(P, T):
    dir   = Quantize16(T - P)
    elev  = ElevationAngle(P -> T)
    return elev < Cell(P).HorizonAngle[dir] - Margin
```

- **Sound:** diffraction loss over ridges (perception).
- **Vision:** candidate prefilter (skip rays to targets behind ridges).
- **TQS:** `TerrainHidden` test, dead-ground cells.
- **Viewsheds:** fast coarse visibility for squad and enemy viewsheds.

The test is approximate. TQS confirms top candidates with real rays.

### Feature extraction

| Feature | Method |
|---|---|
| Crest | Local maxima along slope profiles; cells where slope sign changes |
| Military crest | Cells 1–3 below the crest on each side, tagged with facing directions |
| Reverse slope | Slope facing away by direction bucket |
| Tree line edge | Boundary between Concealment ≥ T and < T, smoothed |
| Covered lines | From procedural placement (walls, fences, hedges, roads with ditches) + heightfield channels |
| Danger areas | Connected open regions (low concealment, low cover) larger than A; roads; bridges |
| Key terrain | Hilltops (prominence), isolated buildings, bridges, passes (min-cut points in region graph) |
| Terrain class | From biome + POI type + water/mud masks |

## Interfaces

| Direction | Consumer | Use |
|---|---|---|
| Out | Perception | Horizon test (sound diffraction, vision prefilter) |
| Out | TQS | `TerrainSamples`, `MilitaryCrest`, `TreeLineEdge`, `CoveredLine` generators; `TerrainHidden`, `SkylineSilhouette` tests |
| Out | Viewsheds | Coarse visibility |
| Out | Squad sensors | `TerrainClass`, `CoveredApproachExists` |
| Out | Path cost profiles | Concealment, water, mud, danger areas as area costs |
| Out | A-Life | Region terrain modifiers for statistical combat and encounter detection |

## Parameters

| Parameter | Default | Range | Unit |
|---|---|---|---|
| CellSize | 4 | 2–8 | m |
| HorizonRange | 400 | 200–1000 | m |
| HiddenMargin | 1.0 | 0.5–3 | deg |
| DangerAreaMinSize | 1,500 | 500–5,000 | m² |
| TreeLineConcealmentThreshold | 0.5 | 0.3–0.7 | 0..1 |

## Budgets

- Generation: ≤ 20 ms core-time per tile on workers.
- Horizon test: < 20 ns (table lookup), no allocation.
- Memory ≈ 100–150 KB per tile.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Neighbour tile not loaded (border) | Provisional horizon from own tile only; flag for refinement |
| Extreme terrain (cliffs) | Clamp angles; cliffs also tagged as CoveredLine where walkable at base |

## Debugging

- Heatmaps: horizon in a chosen direction, concealment, terrain class.
- Feature overlay: crests, military crests, tree lines, covered lines, danger areas, key terrain.
- "Hidden from here" tool: pick a point and show all cells hidden from it (horizon-based) vs ray-confirmed.

## Tests & KPIs

- Golden heightfield fixtures → exact feature sets.
- Horizon test vs ray ground truth: agreement ≥ 95% on sampled pairs; false "hidden" < 3%.
- KPI: generation ms per tile; feature counts per tile.

## Modding

Mods add terrain classes and feature rules (e.g. new linear feature types) as data. Thresholds are cooked parameters.

## Open questions

- Use precomputed horizon at two heights (prone vs standing eye)? Currently one (standing eye) plus a margin.
- Seasonal concealment (leaf loss) if seasons are added.

## See also

- [influence-maps-and-viewsheds.md](influence-maps-and-viewsheds.md)
- [tqs/generators.md](tqs/generators.md)
- [../07-combat/open-terrain-tactics.md](../07-combat/open-terrain-tactics.md)
