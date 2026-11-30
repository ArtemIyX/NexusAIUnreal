---
title: "Walkthrough: wolf pack hunt"
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../02-perception/smell-and-wind.md
  - ../11-creatures/drives-and-courage.md
  - ../11-creatures/pack-behaviour.md
  - ../11-creatures/melee-and-grabs.md
  - ../05-squads-factions/attack-tokens-and-targeting.md
  - ../11-creatures/taming-bait-intimidation.md
  - ../03-memory-beliefs/tracks.md
---

# Walkthrough: wolf pack hunt

A hungry wolf pack scents the wounded player downwind, tracks them, tests them, encircles with rotating lunges, grabs, and is finally scattered by a flare. Shows creature drives, smell and wind, pack HTN, attack tokens, grabs and intimidation.

---

## 1. Scenario setup

- **Time:** night, 22:30, light 0.08. Wind 4 m/s from south-west.
- **Pack "Greyfang"** (6 wolves):
  - Alpha (legend-candidate, boldness high), 2 flankers, 2 harassers, 1 young.
  - Drives: Hunger 0.78 (no kill for 2 days), Fear 0.1, PackBond 0.8 ([drives-and-courage](../11-creatures/drives-and-courage.md)).
- **Player:** alone, **bleeding** (light wound), carrying raw meat (from a hunt), shotgun + flares.
- Player walks east; the pack's lair area is 400 m north-east → the pack is **downwind** of the player.

---

## 2. Phase 1 — Scent detection (t = 0 → 90 s)

### Smell model ([smell-and-wind](../02-perception/smell-and-wind.md))
- Player emitters: body (base) + sweat + **blood** (×3) + **meat** (×2) → strong.
- Puffs every ~1 s, advected by wind, radius grows, intensity decays.
- Ground trail stamps on nav polygons along the player's path.

### Detection
- At t ≈ 12 s puffs reach a flanker 280 m downwind → concentration above threshold → smell percept: direction = **upwind**, wide wedge.
- Track created: "prey, unknown kind, upwind", particles in a long wedge ([tracks](../03-memory-beliefs/tracks.md)).
- Drives: Hunger + scent → `Hunt` option in the Needs bucket rises.

### Pack decision ([pack-behaviour](../11-creatures/pack-behaviour.md))
```
PackHunt(target)
├─ Ambush      if target unaware && downwind approach exists   ✓ 0.71
├─ Encircle    if Outnumber >= 2                               ✓ 0.58
├─ TestPrey    if Courage ≈ Threat                              —
└─ Abort       if Fear > Courage                                ✗
Courage = Boldness × (1 + PackSize + AlphaPresent + HungerBoldness) = 1.9
Threat  = human (armed? unknown yet), alone, bleeding (vulnerable) = 0.8
```
→ `Ambush` (stalk via cast-and-surge upwind, stay downwind).

---

## 3. Phase 2 — Stalking (t = 90 s → 4 min)

- **Cast and surge:** move upwind while scent present, zigzag across wind when lost (looks right, cheap).
- **Trail following** when crossing the player's fresh ground trail: direction from freshness gradient.
- Movement: quadruped `Stalk` gait (low, quiet); separate navmesh for medium agents ([creature-locomotion](../11-creatures/creature-locomotion.md)).
- Player hears nothing (wind noise, wolves quiet). At t ≈ 3:20 a wolf steps on dry branches → the player gets a weak sound percept (their audio).
- Pack calls: short low growl between members (quiet sound events).

---

## 4. Phase 3 — Contact and test (t ≈ 4:00)

- At 45 m, the alpha sees the player (night vision species profile, motion-sensitive) → Identified.
- New info: **armed** (shotgun seen) → Threat 1.2; Courage 1.9 → still Hunt, but method switches:
```
Encircle  ✓ 0.66  (Outnumber 6, open meadow)
```
- TQS `DistinctSpaced` ring around the player belief at 12 m → 5 slots, reserved per member (young stays back).
- **Howl** (sound event) → coordinated; the player now hears the pack.

---

## 5. Phase 4 — Rotating lunges (t ≈ 4:10 → 4:40)

### Attack tokens ([attack-tokens-and-targeting](../05-squads-factions/attack-tokens-and-targeting.md))
- Max 2 lunging at once; tokens rotate every 3–5 s.
- Opportunity triggers: player reloading, turning back, sprinting, falling, bleeding.

### Lunge ([melee-and-grabs](../11-creatures/melee-and-grabs.md))
```
WolfLunge: Windup 350 ms (crouch + growl = TELL) → lunge with motion warping to PREDICTED player pos
           Active 120 ms (jaw sphere sweep, Box3D) → Recovery 600 ms (PUNISH WINDOW)
```
- t 4:12: harasser 1 lunges from the front (token 1). The player sidesteps (prediction error) → miss → shotgun hit in recovery window → harasser wounded (leg → limping).
- t 4:15: flanker lunges from behind while the player turns (token 2). Hit → knockdown impulse vs player stability → **player stagger**.

---

## 6. Phase 5 — Grab (t ≈ 4:18)

- Player staggered → opportunity → flanker 2 `Grab` (windup 400 ms, growl).
- Grab state machine: synced animation (size-class rig), victim input restricted, escape meter (stamina, gear), damage over time, **drag** toward pack.
- **Pile-on:** grabbed target → attack tokens allow +1 attacker (harsh but telegraphed).
- Player struggles (input) → escape meter fills at 40 % rate; harasser 2 starts windup (growl tell).

---

## 7. Phase 6 — Flare (t ≈ 4:21)

- Player breaks free (escape success) and lights a flare.
- **Intimidation** ([taming-bait-intimidation](../11-creatures/taming-bait-intimidation.md)): fire/flare = strong fear stimulus for wolves.
```
Fear += 0.6 (flare) × species sensitivity 1.0
Courage modifiers: Hunger 0.78 → boldness bonus; alpha present
```
- Young and wounded harasser: Fear > Courage → **Flee**.
- Alpha: courage still higher (hungry, legend-candidate) → `Display`/`Harass` at distance, circles outside flare light radius.
- Player throws flare toward the alpha → fear spike → Alpha retreats → Pack **Abort** (losses + alpha retreating).

---

## 8. Cross-section trace (t = 4:18.300)

```
[PACK]   Greyfang plan: PackHunt > Encircle  ring slots 5/5 reserved
         tokens: [flanker2: GRAB active] [harasser2: windup 210/350 ms] (pile-on allowed: target grabbed)
[DRIVES] alpha: Hunger 0.78 Fear 0.22 Courage 1.74 Threat 1.25
[SMELL]  player blood emitter ×3, puffs active 41, trail stamps 118
[GRAB]   flanker2→player: escape meter 0.38 (+0.4/s), drag dir NE, dmg 6/s
[BELIEF] alpha track(player): Visible, σ 0.3 m; flags Wounded, Armed(shotgun)
[MEMORY] harasser1: individual memory "hurt by player" → fear/grudge pending (personality: timid)
```

---

## 9. Branches

| Branch | Trigger | Outcome |
|---|---|---|
| A: player kills alpha | Alpha death | Pack **scatters** (species default) |
| B: no flare, back to a tree/wall | Ring incomplete | Fewer lunge angles; pack switches to `TestPrey` |
| C: player approached from downwind of the pack instead | Scent never reached | Pack never detects; player may ambush the pack |
| D: player crosses a river | Trail broken | Pack loses trail; cast-and-surge fails; hunt abandoned after timeout |
| E: player drops the meat | Bait | Hunger drive satisfied partially at bait; pack splits, some eat |
| F: alpha survives repeatedly | Legend promotion threshold | Alpha becomes a legend with a grudge; rumours ([legends](../11-creatures/legends.md)) |

---

## 10. What this demonstrates

- Drives (hunger, fear, courage) instead of doctrine.
- Smell plumes + wind + ground trails, with cast-and-surge searching.
- Pack HTN reusing squad machinery: ring slots, attack tokens, opportunity triggers.
- Physical lunges with prediction error and punish windows; harsh-but-telegraphed grabs with pile-on.
- Intimidation as a real but not universal tool.
- Individual creature memory and legend emergence.

---

## 11. Related tests

- Scenario: pack encircles a lone target; **no more than 2 lunge simultaneously** unless the target is grabbed.
- Scenario: downwind approach at walk speed is not detected by smell at 40 m (≥ 90 % of seeds); upwind is.
- Scenario: flare scares a normal pack; starving pack (Hunger > 0.9) only hesitates.
- Invariant: every grab has a windup ≥ species minimum and an audio tell.
- Invariant: escape chance > 0 for every grab ([kpi-catalogue](../15-testing-quality/kpi-catalogue.md)).
