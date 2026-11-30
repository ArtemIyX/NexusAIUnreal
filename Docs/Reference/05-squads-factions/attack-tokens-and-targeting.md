---
title: Attack tokens and target allocation
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - job-board-and-claims.md
  - ../07-combat/engagement-decision.md
  - ../03-memory-beliefs/tracks.md
related-adrs: []
---

# Attack tokens and target allocation

## Purpose

Prevent the classic "everyone tunnels on the player" and "five bots rush at once" failures.
**Attack tokens** cap how many agents may actively push/lunge/close on one target at the same
time. **Target allocation** spreads fire across known enemies. Both are fairness and difficulty
knobs as well as realism tools.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Token pools per target (push, lunge, melee, grab) | Aim accuracy (aim model) |
| Squad target allocation (who engages whom) | Choosing to engage at all (engagement decision) |
| Fairness caps independent of weights | Individual survival choices |

## Concepts

| Term | Meaning |
|---|---|
| Token | Permission to perform an aggressive action class against a target |
| Token class | `Push` (close distance), `Engage` (active aimed fire), `Lunge` (creature), `Grab`, `Melee` |
| Pool | Per target × token class, size set by difficulty + doctrine + target state |
| Allocation | Squad-level assignment of primary targets to members |

## Data

```cpp
// Sketch
struct FTokenPool {
    uint32 Target;            // track-resolved entity (beliefs!) or player
    uint8  Class;             // Push, Engage, Lunge, Grab, Melee
    uint8  Capacity;          // computed each tick
    uint8  Held;
    uint32 Holders[6];
    uint32 LeaseUntil[6];
};
```

Capacity formula (per class):

```
Capacity = Base(difficulty, class)
         + Doctrine bonus (aggressive factions +1 Push)
         + Target state (grabbed victim: +1 Lunge for pile-on; target reloading: +1 Push)
         − Fairness cap clamp (hard max per class)
```

## Runtime

### Tokens

1. An option that needs a token (utility `Push(track)`, creature `Lunge`) has an **enter
   condition** `HasToken(class, target)` — a hard constraint.
2. Agents request tokens when the option scores high; the pool grants to the highest
   requester (score × fairness rotation) up to capacity.
3. Tokens are **leased** and returned on option exit, death, or lease timeout.
4. **Rotation:** packs rotate lunge tokens (realistic turn-taking + readable for the player).

### Target allocation

Squad tick builds an assignment:

```
For each member m, for each hostile track t:
  score(m,t) = Threat(t → m) × HitProbability(m,t) × RoleFit × Commitment(m,t) × SpreadPenalty(t)
Greedy assignment with SpreadPenalty increasing per already-assigned member on t.
```

- Writes `AssignedTarget` to blackboard; utility `Engage(track)` uses it as a consideration,
  not a hard rule (self-defence always allowed).
- **Switching costs re-acquisition time** (aim model), so allocation has a commitment term.
- Players don't get all the fire: overwatch watches its sector, assault takes the closest.

## Interfaces

| Direction | Data |
|---|---|
| In | Tracks (threat, visibility), member states, difficulty preset, doctrine |
| Out | `AssignedTarget`, token grants/denials, token events to trace |

## Parameters

| Parameter | Default (normal) | Hard max | Notes |
|---|---|---|---|
| Push tokens per target | 2 | 3 | +1 when target reloading/healing |
| Engage tokens vs player | 3 | 4 | Others suppress/flank/watch |
| Lunge tokens (pack) | 1–2 | 3 | +1 when victim grabbed (harsh rule) |
| Grab tokens per victim | 1 | 1 | Never two grabs at once on one victim (unless doctrine "harsh" + pack pile-on lunge) |
| Token lease | 2 | — | s |
| Spread penalty per assigned | 0.35 | — | multiplicative |

## Budgets

Pools and allocation: ≤ 0.05 ms per near squad tick.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Holder stuck (no progress) | Lease expiry |
| Target track lost | Pool dissolved, tokens returned |
| Misidentified target (two tracks one entity) | Pools merge on track merge |

## Debugging

Overlay: lines from holders to targets coloured by token class; pool capacity/held counters;
allocation matrix in squad inspector.

## Tests & KPIs

- Invariant: `Held ≤ Capacity ≤ HardMax` always.
- Scenario: pack encircles lone target → ≤ 2 simultaneous lunges (unless grabbed).
- KPI: simultaneous engaging agents vs player distribution per difficulty.

## Modding

Capacities per class/difficulty/doctrine are data. New token classes require registry entry.

## Open questions

- Should tokens apply between NPC factions too (NPC vs NPC fights) or only vs player? (Default:
  everywhere, for consistency and calibration.)

## See also

- [Job board and claims](job-board-and-claims.md)
- [Engagement decision](../07-combat/engagement-decision.md)
- [Difficulty and fairness](../07-combat/difficulty-and-fairness.md)
