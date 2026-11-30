---
title: Player squad and companions
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - squads-and-elements.md
  - job-board-and-claims.md
related-adrs: []
---

# Player squad and companions

## Purpose

Let AI teammates (companions, temporary helpers, tamed animals) fight **with** the player using
the same squad machinery as any other squad. The player is a squad member whose "brain" is a
human; the AI cannot assign jobs to the player, so it **infers player intent** and fills
complementary roles.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Player as element with unknown plan | Dialogue for recruiting (out of AI scope) |
| Intent inference from player movement/view/fire | UI for orders (game UI team) |
| Player orders → pinned high-priority jobs | |
| Companion morale (softened by loyalty), refusals | |
| Tamed creatures: pack with player as alpha | |

## Concepts

| Term | Meaning |
|---|---|
| Player element | Element containing the player; never receives jobs |
| Inferred intent | `Advancing`, `Holding(dir)`, `Flanking(side)`, `Retreating`, `Looting`, `Sneaking` |
| Pinned job | A job created from an explicit player order; top priority, maxClaimants per order |
| Loyalty | Companion trait that boosts morale and compliance toward the player |
| Temporary helper | Recruited prisoner/NPC with a time or task limit, low loyalty |

## Data

```cpp
// Sketch
struct FPlayerIntentEstimate {
    EPlayerIntent Intent; float Confidence;
    FVector3f FacingSector;       // where the player watches
    float     MoveSpeed;          // sneaking vs running
    bool      Firing, Reloading, Healing;
};
```

## Runtime

### Intent inference (squad sensor, 2 Hz)

| Signal | Inference |
|---|---|
| Player stops behind cover facing north | `Holding(north)` → AI takes flanks and rear sectors |
| Player moves toward enemy along cover | `Advancing` → AI provides base of fire |
| Player moves wide around | `Flanking(side)` → AI fixes the enemy from the front |
| Player crouched, slow, no firing | `Sneaking` → AI stops firing, follows quietly, no callouts |
| Player reloading / healing | AI covers player's sector (job `Cover(player sector)`) |

### Player orders

Orders (follow, hold here, attack target, suppress, cover me, stay quiet, go there) become
**pinned jobs** with high priority. Companion utility still evaluates survival:

- **Refusing suicidal orders:** order exposure (TQS path exposure, threat estimate) above
  `RefusalThreshold × Loyalty × Bravery` → refuse with bark and propose alternative
  ("Not through the door — I'll take the window").
- Pinned/panicked companions may fail to comply temporarily (softened morale model).

### Morale (softened)

Same model as other NPCs (see morale docs) plus a loyalty bonus. They can be pinned and panic,
**rarely rout** (only very low loyalty + extreme events). Loyalty rises with shared survival,
healing them, sharing loot; falls with being used as bait, abandonment, mistreatment.

### Tamed creatures

Pack system with **player as alpha**: pack roles, jobs and attack tokens all work. Orders map to
pack jobs (`Attack`, `Stay`, `Track`). Dogs track scent and lead the player.

### Temporary helpers

Recruited prisoners or hired NPCs: helper with time/task limit, low loyalty, leave at the end or
desert if mistreated.

## Interfaces

| Direction | Data |
|---|---|
| In | Player snapshot (position, view dir, stance, weapon state), player order commands |
| Out | Pinned jobs, companion barks (refusal, status), companion movement intents |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Intent inference rate | 2 Hz | 1–5 Hz |
| Refusal threshold (exposure) | 0.7 | 0.4–1.0 |
| Loyalty morale bonus | +0.2 | 0–0.5 |
| Follow distance (default) | 6 m | 2–20 m |
| Don't-block-player radius | 1.5 m | 1–3 m |

## Budgets

Companions are near agents; inference cost ≤ 20 µs per player squad tick.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Intent unclear (low confidence) | Default: follow + cover rear |
| Companion blocks player path | Avoidance priority to player (player non-reciprocal) + reposition job |
| Companion lost (too far) | Regroup to player using hypothesis-free direct knowledge (allies share position) |

## Debugging

Player-squad panel: inferred intent with confidence, pinned jobs, refusals with exposure values,
loyalty history.

## Tests & KPIs

- Scenario: player holds north → companions cover flanks/rear within 3 s.
- Scenario: suicidal order refused, alternative proposed.
- KPI: companion blocks-player events per hour (target ~0), friendly-fire on player (target 0).

## Modding

Any species with a `TameDef` can become a companion; companion abilities are data (verb
compositions). See creature docs.

## Open questions

- Co-op: several players in one squad — intent fusion across players.

## See also

- [Squads and elements](squads-and-elements.md)
- [Communication and leadership](communication-and-leadership.md)
