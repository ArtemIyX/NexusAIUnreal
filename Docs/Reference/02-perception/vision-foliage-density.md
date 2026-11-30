---
title: Vision — foliage density field (and smoke/fog/gas)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - vision-candidates-and-rays.md
  - ../12-environment/
related-adrs:
  - ../00-overview/decisions/adr-0006-foliage-density-field.md
---

# Vision — foliage density field

## Purpose

Model foliage (and smoke, fog, gas) as **semi-transparent media** with continuous transmittance, replacing binary "bush spheres". Make concealment consistent with what the player sees.

## Responsibilities / Non-goals

**Responsibilities:** baked optical density per foliage mesh type, per-instance volumes, runtime ray march, dynamic updates (trampling, burning), additional media (smoke, fog, gas) from hazard fields.

**Non-goals:** solid occlusion (Box3D), detection math (next doc).

## Concepts

### Transmittance

```
T_media = exp( − Σ σ_i · dl_i )      // σ = optical density per meter, dl = path length inside volume i
T_point = SolidHit ? 0 : T_media
```

- Centre of a dense bush: > 1 m of leaves every direction → T ≈ 0.05 (practically invisible).
- Edge: 20 cm → T ≈ 0.6 (partial).
- Two thin bushes add up. Continuous: no in/out bugs.

### Where σ comes from

Offline bake per foliage mesh type: raycast/render leaf cards from many angles → average opacity per meter → σ (optionally σ_low/σ_high by height: bare trunk bottom vs canopy). Measured from real geometry, so the player's visual intuition matches the AI.

### Runtime structure (own, not Box3D)

- Per tile, coarse grid of foliage instance lists (procedural placement is known).
- Instance volume: capsule/ellipsoid fitted to body/canopy + σ.
- Ray walks grid cells (DDA) and intersects analytic volumes → entry/exit distances → dl.
- SIMD-friendly, deterministic.

### Other media

| Medium | Source | σ |
|---|---|---|
| Smoke (grenade, fire) | Hazard field layer `SmokeOpacity` | high, time-varying, drifts with wind |
| Gas cloud | Hazard field `GasConcentration` | medium |
| Fog | Ambient condition (global/regional density, height falloff) | low per meter, long paths matter |
| Dust/rain | Ambient | very low |

### Bright light passes better

Muzzle flash, flashlights, fire light use σ × 0.3 → seen through foliage even when the body isn't. Enables "I see a flash in that bush" percepts.

## Data

```cpp
// Sketch
struct FFoliageVolume { FVector3f A, B; float Radius; float Sigma; float SigmaLow; float SplitHeight; uint32 InstanceId; };
struct FFoliageCell   { uint32 First, Count; };            // into tile volume array
struct FFoliageTile   { FIntVector2 Coord; TArray<FFoliageCell> Grid; TArray<FFoliageVolume> Volumes; float CellSize; };

float MarchTransmittance(const FFoliageWorld& W, const FHazardFields& H, const FAmbient& A,
                         FVector3f From, FVector3f To, bool bBrightSource);   // Sketch
```

## Runtime

```
MarchTransmittance(from, to):
    opticalDepth = 0
    for cell in DDA(from, to):
        for v in cell.Volumes: opticalDepth += v.Sigma × SegmentInside(v, from, to)
    opticalDepth += FogSigma(A) × length × heightFalloff
    opticalDepth += Integrate(H.SmokeOpacity + H.Gas, from, to, step = cellSize)   // coarse
    if bBrightSource: opticalDepth *= 0.3
    return exp(-opticalDepth)
```

Dynamic updates: trampled/burnt/destroyed foliage modifies σ of instances locally (events from ECS/hazards).

## Interfaces

- In: foliage placement per tile (stream-in), hazard fields, ambient fog.
- Out: `T_media` per ray (used by VisPair and TQS tests such as `FindViewpoint`, `Concealment`).

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| CellSize | m | 2 | 1–4 |
| BrightSourceSigmaMul | × | 0.3 | 0.1–0.6 |
| FogSigmaLight | 1/m | 0.002 | 0–0.01 |
| FogSigmaDense | 1/m | 0.02 | 0.01–0.05 |
| SmokeSigmaMax | 1/m | 2.0 | 0.5–4 |

## Budgets

≤ 0.8 ms avg / 1.3 ms peak core-time (same ray count as solid rays). Memory part of ~300 KB/tile tactical data.

## LOD

Near: full march. Far: coarse cell density only (no per-volume intersection). Very far: region concealment value.

## Failure modes & fallbacks

Tile foliage not loaded → regional average density. Unknown mesh σ → default by foliage class (cook warning).

## Debugging

Draw volumes coloured by σ; per-ray optical depth; "foliage T = 0.04" as dominant factor in why-not-seen panel.

## Tests & KPIs

- Golden: ray through bake reference bush matches measured opacity ± tolerance.
- Metamorphic: more foliage density → detection time not shorter.
- Shooting from deep bush still yields a percept (flash) for observers in view.

## Modding

Mods supply σ (or run the bake tool) for new foliage meshes; smoke/gas σ via `HazardDef`.

## Open questions

- Seasonal foliage (leaf loss) scaling σ over time — optional world setting.

## See also

[vision-candidates-and-rays.md](vision-candidates-and-rays.md) · [vision-detection-stages.md](vision-detection-stages.md) · [../06-spatial-reasoning/tqs/tests.md](../06-spatial-reasoning/tqs/tests.md)
