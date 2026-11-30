---
title: "Walkthrough: sniper duel (player snipes a squad at 350 m)"
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../02-perception/hearing-propagation.md
  - ../02-perception/sound-localization-error.md
  - ../03-memory-beliefs/squad-knowledge-and-comms.md
  - ../07-combat/open-terrain-tactics.md
  - ../06-spatial-reasoning/tqs/tqs-overview.md
  - ../07-combat/aim-model.md
  - ../07-combat/ballistics-integration.md
  - ../03-memory-beliefs/learning-and-adaptation.md
---

# Walkthrough: sniper duel

The player engages a stalker squad from 350 m with a scoped rifle. The squad runs the **counter-sniper drill** ([counter-sniper](../04-decision/htn/domains/counter-sniper.md)): break line of sight, locate by crack-thump, then counter-snipe, flank via dead ground, smoke and withdraw, or break contact. Doctrine: **riflemen never trade shots at long range.**

---

## 1. Scenario setup

- **Terrain:** rolling fields, a ridge with a tree line where the player lies prone; the squad walks a dirt road across a shallow valley.
- **Squad "Hunters-3"** (stalker faction, 4 members):

| Call sign | Archetype | Gear |
|---|---|---|
| Lead | Veteran | AK |
| Spotter | Average | AK, binoculars |
| Marksman | Veteran | SVD (DMR), scope |
| Rifleman | Rookie | AK, smoke ×1 |

- **Player:** bolt-action rifle, scope, supersonic ammo, 350 m, slightly elevated.
- Wind: 3 m/s from west (relevant for smoke).

---

## 2. Phase 1 — First shot (t = 0 → 2 s)

### Physics and sound ([hearing-propagation](../02-perception/hearing-propagation.md))
- Bullet time of flight ≈ 0.45 s; hits Rifleman (wounded, leg).
- **Supersonic crack** passes the squad at ~0.45 s, apparent direction perpendicular to the trajectory.
- **Muzzle report (thump)** arrives at 350/343 ≈ **1.02 s**.

### Perception ([sound-localization-error](../02-perception/sound-localization-error.md))

| Agent | Crack | Thump | Localization |
|---|---|---|---|
| Rifleman (Rookie) | Startle (hit) | — | Localizes the **crack** → wrong bearing (~70° off) |
| Lead (Veteran) | Startle → duck | Uses **crack-thump gap** (0.57 s) → distance ≈ 300–400 m; thump bearing ±12° | Correct wedge |
| Marksman (Veteran) | Duck | Same as Lead | Correct wedge |
| Spotter (Average) | Duck | Partially | Wedge ±20° |

### Reflexes ([attention-salience-reflexes](../02-perception/attention-salience-reflexes.md))
- Crack = startle override for everyone near the trajectory: duck/prone toward the nearest dead ground.

### Squad picture ([squad-knowledge-and-comms](../03-memory-beliefs/squad-knowledge-and-comms.md))
- Callouts at t ≈ 1.5–2.0 s: Lead "Sniper! Ridge, north-west!"; Rifleman "Left! Left!" (wrong).
- Fusion with provenance + confidence → the veteran wedges dominate; triangulation of Lead + Marksman narrows to a 40 m stretch of the tree line.

### Tactical picture ([open-terrain-tactics](../07-combat/open-terrain-tactics.md))
```
ContactState=Engaged  RangeBand=Long  EnemyPosture=Sniping (single precise shot, crack-thump >300 m)
FireSuperiority=-0.6   ForceRatio=4:1 (est 1 enemy)   SquadExposure=0.7 (valley floor)
CoveredApproachExists=? (query pending)
```

---

## 3. Phase 2 — Break line of sight (t = 1 → 6 s)

```
CounterSniper
  1. Immediate: break LOS → prone/crawl into dead ground away from crack-thump bearing
```

- TQS quick query per member: nearest cells outside the **estimated enemy viewshed** ([influence-maps-and-viewsheds](../06-spatial-reasoning/influence-maps-and-viewsheds.md): horizon data + tree-line hypothesis). Top priority in the TQS service ([tqs-overview](../06-spatial-reasoning/tqs/tqs-overview.md)).
- Road embankment 8 m away = dead ground. Everyone except the wounded Rifleman reaches it by t ≈ 4 s.
- Rifleman (leg wound, slow): `Crawl` toward the embankment. **Second player shot** at t ≈ 5 s misses (rifleman partially covered, bracketing error on the player's side).
- No `DragWounded` job: doctrine forbids exposure in the sniper's sightline; instead Rifleman gets `SmokeScreen` priority (he has the smoke).

---

## 4. Phase 3 — Locate (t = 6 → 20 s)

- Second shot gives a second crack-thump sample → particles collapse to ~15 m of tree line (scope glint chance: sun from south-east → no glint).
- Spotter: `Observe` job with binoculars from a **military crest** position reached by crawling along the embankment ([terrain-analysis](../06-spatial-reasoning/terrain-analysis.md); vision gain × binocular zoom, narrow FOV).
- Spotter sees **motion in foliage** when the player cycles the bolt → Noticed, track confidence 0.75.

---

## 5. Phase 4 — Method choice (t ≈ 20 s)

Utility over squad HTN methods (doctrine weights, [squad-htn](../04-decision/htn/squad-htn.md)):

| Method | Preconditions | Score |
|---|---|---|
| `CounterSnipe` | HaveDMR ✓, sniper located (conf 0.75 > 0.6) ✓ | **0.66** |
| `CloseViaDeadGround` | Corridor to within 150 m? TQS `DeadGroundCorridor` → yes, 600 m long via a draw | 0.52 |
| `SmokeAndWithdraw` | HaveSmoke ✓ | 0.41 |
| `BreakContact` | default | 0.35 |

**Chosen: `CounterSnipe` + `CloseViaDeadGround` in parallel** (method decomposes into elements):
```
→ Support element {Marksman, Spotter}: CounterSnipe(track)
→ Maneuver element {Lead}: CloseViaDeadGround(corridor) — long patient flank
→ Rifleman: SmokeScreen (wind-aware) then Hold in dead ground
```

---

## 6. Phase 5 — Counter-snipe (t = 20 → 90 s)

### Marksman ([aim-model](../07-combat/aim-model.md), [ballistics-integration](../07-combat/ballistics-integration.md))
- Relocates to a **different** firing position than where the squad was seen (TQS `SupportByFirePosition` + `InEnemyViewshed` low + concealment).
- `HoldAngle(track mode)`; acquisition converges; range estimate error log-σ (veteran, mil reticle) ≈ 8 %.
- Waits for a visible body point (VisPair). Player's head T ≈ 0.25 when aiming → **not enough** (< 0.3 threshold): no aimed shot yet. Patience.
- Player fires again → muzzle flash + head exposure T 0.45 for 0.8 s → Marksman fires.
- First shot: holdover from estimated 340 m (true 352 m) → **low miss by ~0.4 m**. Dust kick visible to Marksman.
- **Bracketing:** corrects range; second shot 2.3 s later. The player saw the dust and crack → relocated (counterplay window).

### Lead's flank
- Crawls/jogs along the draw (MinExposure cost profile, [path-cost-profiles](../06-spatial-reasoning/path-cost-profiles.md)), out of the viewshed for 8 min.

---

## 7. Cross-section trace (t = 63.4 s)

```
[SQUAD]  Hunters-3 plan: CounterSniper > {Support: CounterSnipe, Maneuver: CloseViaDeadGround}
         FireSuperiority -0.2   RangeBand Long   Stalemate 43 s
[BELIEF] track#2 sniper: 18 particles, mode A tree line (0.81), σ 6 m; sources: Lead(heard), Marksman(heard), Spotter(seen motion)
[VIS]    Marksman VisPair: head T=0.45 (tested 30 ms ago) Stage=Identified
[AIM]    Marksman: range est 340 m (σ 27 m), holdover 1.9 mil, lead 0, error 0.35°, CanAimedFire=1
[TQS]    Lead corridor: 41/96 waypoints, exposure 0.04, ETA 6:10
[RULE]   Rifleman/Lead: LongRangeFire FORBIDDEN (doctrine constraint)
```

---

## 8. Branches

| Branch | Trigger | Outcome |
|---|---|---|
| A: Marksman hits | Head point visible long enough after bracketing | Player wounded/killed — fair: visible, telegraphed by miss + crack |
| B: Player relocates | Player moves after the first miss | Squad loses track; particles spread; Lead's flank continues toward last mode |
| C: Lead reaches 150 m | Flank completes | Engagement at Medium range from the flank; player now outflanked |
| D: Marksman killed | Player wins the duel | Episode; morale −; HTN: `SmokeAndWithdraw` → withdraw out of sightline; report "sniper at ridge" |
| E: No DMR in squad | — | `CloseViaDeadGround` or `BreakContact` ([break-contact](../04-decision/htn/domains/break-contact.md)); riflemen never return fire at 350 m |
| F: Withdraw | Losses ≥ 30 % or stalemate timer | Smoke wind-aware (released upwind of the route), peel back, rally point |

---

## 9. After the fight

- Faction intel: "sniper at north-west ridge" → danger map → routes avoid it.
- Player profile (if survivors report): `RangePreference=Sniper ↑` → hooks: counter-sniper drill triggers earlier, **DMR assigned** to squads hunting the player, stricter open-ground rules ([learning-and-adaptation](../03-memory-beliefs/learning-and-adaptation.md)).

---

## 10. What this demonstrates

- Crack-thump physics → skill-dependent localization.
- Doctrine constraint: **no long-range rifle trading** (constraint, not weight).
- Dead ground + enemy viewshed drive movement.
- DMR counter-sniping with bracketing and fair visibility gating.
- Patience + anti-stall: the flank is long but bounded by stalemate timers.

---

## 11. Related tests

- Scenario `SniperAt350m` (64 seeds): all mobile members break LOS within 3 s; zero rifle shots beyond doctrine range.
- Property: `CounterSnipe` never fires without a VisPair point with T ≥ 0.3.
- Scenario: rookies' initial bearing error > veterans' (distribution test, [arenas-and-calibration](../15-testing-quality/arenas-and-calibration.md)).
- Metamorphic: more dead-ground corridors → higher `CloseViaDeadGround` usage.
