---
title: Creature archetypes
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [drives-and-courage.md, melee-and-grabs.md, pack-behaviour.md]
related-adrs: []
---

# Creature archetypes

## Purpose

Define the reference behaviour sets (archetypes) that species are built from. Each archetype lists senses, drives, attacks, tells, counterplay, pack role and LOD notes. A species = archetype + data overrides (`SpeciesDef`). Tells and counterplay are a **contract**: the player must be able to learn them.

## Responsibilities / Non-goals

**Responsibilities**: archetype catalogue; required tells; counterplay contract; default senses/drives/attacks per archetype.
**Non-goals**: per-species numbers (data); attack execution ([melee-and-grabs.md](melee-and-grabs.md)).

## Concepts

**Readability rule**: every attack-capable archetype declares at least one audio tell and one visual tell per attack; the cook fails otherwise. Individuals vary by personality, tells never change.

### 1. Pack hunter (dog, wolf, mutant dog)

| Aspect | Definition |
|---|---|
| Senses | Smell excellent (trail + plume), hearing excellent high-frequency, vision motion-sensitive, poor static detail |
| Drives | Hunger high, PackBond high, Aggression medium, Fear medium |
| Attacks | Lunge (predicted, 2–5 m), Bite, Drag (grab small victims), Pile-on on grabbed target |
| Tells | Howls (gathering), growl before lunge, circling, crouch + ears back before lunge |
| Counterplay | Back to a wall, kill the alpha, fire/flares, focus the current lunger, climb |
| Pack role | Alpha / flanker / harasser / follower; encircle with rotating attack tokens |
| LOD notes | Far: pack-level brain, coarse scent; very far: population record + alpha individual |

### 2. Ambush predator (bloodsucker-like)

| Aspect | Definition |
|---|---|
| Senses | Hearing excellent, vision good in dark, optional thermal |
| Drives | Hunger high, Fear low when unseen / high when exposed, Patience high |
| Attacks | Strike from behind, Grab + drain (DoT), Retreat to recover |
| Tells | Heavy breathing near you, shimmer distortion when invisible, footprints in mud/dust, pre-strike growl |
| Counterplay | Listen, watch shimmer, keep back to cover, flashlight/flare, keep moving |
| Pack role | Solo (sometimes pairs) |
| LOD notes | Far: stalks along A-Life route; very far: individual record (rare species) |

Approach points come from TQS `NotInTargetView` (target's believed view cone + LOS).

### 3. Territorial heavy (boar, bear, big mutant)

| Aspect | Definition |
|---|---|
| Senses | Smell good, hearing medium, vision poor |
| Drives | Aggression high near lair, Fear low, Hunger medium |
| Attacks | Display → committed Charge (big turn radius), Maul, Knockdown |
| Tells | Snorting, pawing ground, head lowered, charge roar |
| Counterplay | Sidestep at the right moment, put a tree between you, leave territory (it won't follow) |
| Pack role | Solo or small herd (boars) |
| LOD notes | Very far: population record bound to territory |

### 4. Swarm (rats, insects)

| Aspect | Definition |
|---|---|
| Senses | Swarm brain samples smell and sound at a few points |
| Drives | Hunger, Fear of fire/light |
| Attacks | Envelop + contact damage (density query) |
| Tells | Chittering, moving carpet, squeaking from vents |
| Counterplay | Fire, explosives, close doors, get high |
| Pack role | One brain per swarm (see [swarms.md](swarms.md)) |
| LOD notes | Far: single blob with damage radius; very far: counts in region |

### 5. Psi controller

| Aspect | Definition |
|---|---|
| Senses | Psi sense (minds through walls in radius), hearing |
| Drives | Self-preservation high, Aggression via minions |
| Attacks | Psi build-up, phantoms, control NPC, body effects, full player control |
| Tells | Psi build-up audio, screen warping, whispering |
| Counterplay | Break LOS, psi protection, kill fast, interrupt build-up with damage |
| Pack role | Commander of minions / controlled NPCs |
| LOD notes | Very far: individual record (rare) |

### 6. Poltergeist-like

| Aspect | Definition |
|---|---|
| Senses | Proximity + sound |
| Drives | Aggression, territorial to its building |
| Attacks | Throw physics objects (Box3D impulses), flicker lights |
| Tells | Floating objects, rattling, cold sounds |
| Counterplay | Locate the core (sound/light), avoid rooms with loose objects |
| Pack role | Solo, bound to interior |
| LOD notes | Far/very far: dormant hazard-like record |

### 7. Climber

| Aspect | Definition |
|---|---|
| Senses | Hearing excellent, vision short range |
| Drives | Hunger, Aggression in its interior |
| Attacks | Drop attack from ceiling, wall pounce |
| Tells | Scraping above, dust falling, clicking |
| Counterplay | Check ceilings, keep distance, light |
| Pack role | Solo or small group in labs/tunnels |
| LOD notes | Requires surface graph; far: interior-bound record |

### 8. Flier

| Aspect | Definition |
|---|---|
| Senses | Vision excellent (from above), hearing medium |
| Drives | Hunger, Fear medium |
| Attacks | Dive (committed), harass passes |
| Tells | Wing sounds, ground shadow, screech before dive |
| Counterplay | Overhead cover, shoot during dive recovery |
| Pack role | Flock (loose) |
| LOD notes | Altitude layers outdoors; SVO only where needed |

### 9. Burrower

| Aspect | Definition |
|---|---|
| Senses | Tremor sense (footstep vibrations) |
| Drives | Hunger, territorial |
| Attacks | Emerge strike, drag under (grab) |
| Tells | Ground rumble, dirt bulge moving toward you |
| Counterplay | Stand still, move to hard ground (rock, concrete) |
| Pack role | Solo |
| LOD notes | Soft-ground regions only |

### 10. Prey / herd

| Aspect | Definition |
|---|---|
| Senses | Wide FOV (~300°), hearing good, smell good |
| Drives | Fear high, Hunger (grazing) |
| Attacks | None (some kick when cornered) |
| Tells | Alarm calls, ears up, freezing |
| Counterplay | Approach downwind, slow |
| Pack role | Herd with sentinels |
| LOD notes | Population record; food source for predators |

## Data

```cpp
// Sketch
struct FArchetypeDef {
    FName Id;
    FSensesProfile Senses;
    FDriveProfile  Drives;
    FUtilityProfileRef Utility;
    FHtnDomainRef  Domain;              // optional (packs)
    TArray<FAttackDefRef> Attacks;
    TArray<FTell>  RequiredTells;       // cook-validated per attack
    TArray<FName>  Abilities;           // Invisibility, PsiControl, Throw, Climb, Dive, Burrow
    EPackRoleModel PackModel;           // Solo, Pack, Herd, Swarm, Commander
    FLodNotes      Lod;                 // far brain program, very-far representation
};
```

## Runtime

Species instantiate an archetype; abilities enable verbs (`Stalk`, `Lunge`, `Charge`, `ThrowObject`, `Dive`, `Emerge`, `PsiBuildUp`). Archetype defaults are overridden per species in `SpeciesDef`.

## Interfaces

Ability facts: `Invisible`, `Burrowed`, `Airborne`, `Climbing`, `PsiBuildingUp`.

## Parameters

Per species. Examples: boar charge turn radius 6 m; ambusher retreat health 0.4; climber drop height max 6 m.

## Budgets

Creature agent budget (≤ 35 µs avg); swarms separate.

## Failure modes & fallbacks

Missing tells → cook error; ability without locomotion support → disabled with warning.

## Debugging

Archetype badge on creature overlay, active ability, last tell emitted.

## Tests & KPIs

- Boar never pursues beyond territory; ambusher approach outside target's view ≥ 95%.
- Every attack preceded by its tell (property test).
- KPIs: player time-to-detect ambusher (learnable, not zero).

## Modding

New archetypes = data composition; exotic abilities via sandboxed scripts.

## Open questions

- Hybrid archetypes as composition or new archetype?

## See also

[pack-behaviour.md](pack-behaviour.md), [melee-and-grabs.md](melee-and-grabs.md), [psi-and-phantoms.md](psi-and-phantoms.md), [creature-locomotion.md](creature-locomotion.md), [swarms.md](swarms.md)
