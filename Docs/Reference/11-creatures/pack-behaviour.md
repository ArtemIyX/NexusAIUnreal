---
title: Pack behaviour
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../04-decision/htn/squad-htn.md, ../05-squads-factions/job-board-and-claims.md, ../06-spatial-reasoning/tqs/tqs-overview.md, drives-and-courage.md]
related-adrs: [adr-0003-htn-for-squads]
---

# Pack behaviour

## Purpose

Coordinate packs (dogs, wolves, mutant packs) and herds (prey) using the **squad machinery**: squad record, pack HTN domain, job board, reservations, attack tokens.

## Responsibilities / Non-goals

**Responsibilities**: roles, pack HTN domain, encircle slots, rotating lunges, opportunity triggers, herd behaviour, alpha effects.
**Non-goals**: individual attacks ([melee-and-grabs.md](melee-and-grabs.md)).

## Concepts

| Role | Behaviour |
|---|---|
| Alpha | Decides pack goal, initiates attacks; death → scatter (most) or frenzy (some species) |
| Flankers | Circle to sides and rear |
| Harassers | Feint lunges from front, keep attention |
| Followers / young | Hang back; join when target down or vulnerable |

Calls (howls, barks) are **sound events** coordinating the pack — humans and the player hear them as warnings.

## Data

```cpp
// Sketch
struct FPackRecord : FSquadRecord {
    uint32 Alpha;
    TArray<EPackRole> Roles;
    float  PackCohesion;
    EPackGoal Goal;            // Hunt, Patrol, Rest, Migrate, DefendLair
};
```

## Runtime

### Pack HTN domain

```
PackHunt(target)
├─ Ambush       if target unaware && downwind approach exists  → stalk (low exposure + downwind), encircle, rush
├─ Encircle     if Outnumber >= 2                               → ring slots, harass front, attack from rear
├─ TestPrey     if Courage ≈ Threat                             → circle at distance, feint lunges, observe
├─ SeparateWeak if group target && one isolated/wounded         → drive group, cut off weak one
├─ Chase        if target fleeing && faster
└─ Abort        if losses >= 30% || alpha hurt || Fear > Courage → retreat, regroup, maybe stalk later
```

### Encircle slots

TQS `DistinctSpaced` ring around the target belief at species radius; slots reserved per member; slots re-evaluated as target moves.

### Attack tokens

Only 1–2 members lunge at once, rotating; +1 token allowed on a grabbed target (pile-on is part of "harsh"). Tokens make packs realistic and readable.

### Opportunity triggers (from perception)

Target reloading, back turned, sprinting away, fell, grabbed by another member, bleeding → token granted immediately to best-placed member.

```cpp
// Sketch
void PackTick(FPackRecord& P, FPackCtx& C) {
    if (C.Facts.TargetVulnerable && C.Tokens.Available(P.Target))
        C.JobBoard.Post(EJob::Lunge, P.Target, /*maxClaimants*/1, /*urgency*/1.f);
    for (auto& M : P.Members)
        if (M.Role == EPackRole::Flanker && !M.HasSlot) C.Tqs.Request(RingSlotQuery(P.Target, M));
}
```

### Herds (prey)

Same machinery, simpler domain: flock, sentinel watches, alarm call → group flee away from threat. Predators exploit with `SeparateWeak`.

### Alpha death

Pack morale event; species data decides scatter vs frenzy; survivors may later regroup under a new alpha (or a legend alpha with grudge).

## Interfaces

Reads: beliefs, drives, scent, TQS. Writes: jobs, reservations, tokens, call sound events, A-Life pack records.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Max simultaneous lungers | count | 2 | 1–4 |
| Encircle radius (wolf) | m | 6 | 3–12 |
| Abort losses | fraction | 0.3 | 0.1–0.6 |
| Test duration | s | 10 | 3–30 |

## Budgets

Pack HTN at 1–2 Hz ≤ 20 µs/pack; ring query normal priority.

## Failure modes & fallbacks

No ring slots (tight terrain) → line approach with harass; target indoors → `SiegeExit` (wait outside).

## Debugging

Pack overlay: roles, ring slots, tokens, current method, alpha marker.

## Tests & KPIs

- No more than 2 lunge simultaneously unless target grabbed (property test).
- Alpha death → scatter/frenzy per species.
- KPIs: lunges/min, pack success rate, abort rate.

## Modding

Pack domains, roles, token counts per species in data.

## Open questions

- Cross-species packs (dogs led by a mutant controller)?

## See also

[drives-and-courage.md](drives-and-courage.md), [archetypes.md](archetypes.md), [melee-and-grabs.md](melee-and-grabs.md)
