---
title: Stances, cover usage, leaning and peeking
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [intents-and-body-channels.md, ../06-spatial-reasoning/tactical-data-generation.md]
related-adrs: []
---

# Stances, cover, leaning and peeking

## Purpose

Cover is **not a sticky cover system**. It is a combination of position + stance + facing + lean — the same tools the player has. This doc defines stance transitions, cover usage from cover-point data, the peek verb (with mandatory anti-exploit variation), how lean affects perception, hitboxes and ballistics, and how agents move between cover.

## Responsibilities / Non-goals

**Responsibilities**
- Stance transitions with clearance checks and timing.
- Mapping cover point data to arrival poses and allowed peeks.
- Peek verb state machine, variation rules, exposure control.
- Lean/stand-up exposure as real pose changes (eye, muzzle, hitboxes).
- Cover-to-cover movement conventions (bounds, drop-and-roll).

**Non-goals**
- Finding cover (TQS: FindCover, FindFiringPosition, BoundPoint).
- Aim error and trigger decisions (aim model).
- Choosing to take cover (utility).

## Concepts

| Term | Meaning |
|---|---|
| Stance | Stand, Crouch, Prone — changes capsule and animation set |
| Arrival pose | CoverLowL/R, CoverHighL/R, ProneAt, WindowAim |
| Peek | Expose → acquire → act → return cycle from a cover position |
| Shoulder peek | Very short expose to bait shots or gather information |
| Exposure fraction | Share of body points visible from the threat during a peek |

## Data

Sketch:

```cpp
struct FPeekParams { FTargetRef Target; float MaxExposeTime; bool bFire; uint8 AllowedPeeks; /* from cover flags */ };
struct FPeekMem {
    uint8 Phase;  int8 Side;  uint8 Height;   // Height: Crouch / Stand
    float PhaseTime; uint32 LeanIntentId; uint32 StanceIntentId;
    uint8 History[3];                         // last peek buckets (side+height+timing)
};
struct FStanceRequest { EStance Target; uint32 IntentId; bool bAllowClearanceFail; };
```

## Runtime

### Stances

- Stand ↔ Crouch ↔ Prone transitions take animation time and change the Box3D capsule.
- **Clearance check** before standing up or leaving prone: capsule sweep via physics port (ticket); blocked → request fails, verb adapts (stay low, crawl out).
- Prone constraints: slow turning (turn costs time), slope limits from ground normal, no prone in water.
- During transitions aim error is high and `CanFire` may be false. `SetStance` / `EnsureStance` wait on `StanceTransition01 == 1` with matching IntentId.

### Using cover point data

| Cover data | Behaviour |
|---|---|
| HeightClass Low | Crouch behind; peek over (stand/half-stand) |
| HeightClass High | Stand; lean left/right at the corner side |
| PeekLeft/Right/Over | Which peeks are valid |
| Normal | Arrival facing (back/side to cover) |
| Protection | Decides whether to stay (hard cover) or relocate after being spotted (soft) |

Arrival via cover-entry root-motion action warped to the point.

### Peek verb

```
Peek(target or expected point):
  1 Prepare: choose side/height (varied), HighReady, pre-aim direction
  2 Expose:  lean / stand (anim time) → head + weapon clear edge
  3 Acquire: perception from new eye pose; aim converges (pre-aimed → fast)
  4 Act:     fire burst / observe / callout   (bounded by MaxExposeTime)
  5 Return:  un-lean / crouch; schedule next peek (seeded interval)
```

Exit always resets lean and stance policy (even when interrupted).

### Anti-exploit variation (mandatory)

- Seeded randomisation of timing, side (if both valid) and height (crouch vs stand peek).
- **Never the same peek bucket (side + height + timing) three times in a row** — enforced via `History`.
- Occasionally reposition to a different cover point instead of re-peeking.
- Skilled agents peek wider and fire faster; shoulder peeks to bait.
- Learning hooks may bias peek choice against the player's habits, bounded by caps.

### Lean affects everything

- Eye and muzzle bones move with the lean → perception rays from the leaned eye, bullets from the leaned muzzle.
- Hitboxes follow the pose → a lean exposes the head partially; the player can hit what the AI exposes, and vice versa.

### Moving between cover

TQS `BoundPoint` / `FindCover` with `PathExposure`; crouch-run or sprint with weapon low; arrival slide; squad jobs coordinate ("cover me" → one suppresses while one moves). Bounds of 3–5 s with **drop-and-roll** to a slightly different position from where the agent went to ground (anti pre-aim).

## Interfaces

| Direction | Interface |
|---|---|
| In | Cover point data (reserved point), target/expected reappearance point, aim controller |
| Out | Stance, lean, aim, look intents; snapshot exposure (via pose) |
| Out | Trace: peek plan and exposure |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Peek expose time | 1.2 s | 0.6–2.0 (skill) |
| Min time between peeks | 2.0 s | 1.0–4.0 (seeded) |
| Repeat limit | 2 identical | 1–2 |
| Reposition chance per cycle | 0.25 | 0.15–0.35 |
| Shoulder peek time | 0.3 s | 0.2–0.5 |
| Stand↔Crouch / Crouch↔Prone | 0.35 / 0.8 s | weapon/gear dependent |

## Budgets

Peek verb ≤ 3 µs per tick; clearance sweeps through physics batch (counted in ray budget as sweeps).

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Lean blocked by geometry | Try other side / height; else reposition |
| Cover invalidated (destroyed) | Reservation released; immediate TakeCover re-evaluation |
| Stand-up clearance fails | Stay crouched, crawl out, or reposition |
| Taking hits while exposed | Abort expose, return; increase next interval; utility may relocate |

## Debugging

Peek plan (side/height/timing), history buffer, exposure fraction while peeking, eye/muzzle positions, stance transition progress, clearance sweep results.

## Tests & KPIs

- No three identical peeks in a row (property).
- Eye position during lean used by vision (unit test with mock pose).
- Prone agents never placed on slopes above limit or in water.
- KPI: exposure time per peek, hits taken while peeking, relocations per minute.

## Modding

Peek timing ranges, repeat limits and stance timings are data per archetype; cover arrival animations via anim sets.

## Open questions

- Blind fire as a peek variant for panicked agents (morale) — share this verb or separate?

## See also

[intents-and-body-channels.md](intents-and-body-channels.md), [../06-spatial-reasoning/tqs/query-catalogue.md](../06-spatial-reasoning/tqs/query-catalogue.md)
