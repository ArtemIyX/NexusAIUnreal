---
title: Covert agendas
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [needs-and-agendas.md, ../02-perception/vision-detection-stages.md, ../03-memory-beliefs/episodic-spatial-social.md]
related-adrs: []
---

# Covert agendas

## Purpose

Spying, theft, assassination, sabotage, desertion and betrayal **emerge systemically** from agendas
(grudge, greed, rivalry, loyalty) and are detected by others through normal perception and witnesses.

## Responsibilities / Non-goals

**Responsibilities**: agenda → covert goal, covert plan (GOAP), "am I unobserved" reasoning, detection
consequences, spies, rate limits.

**Non-goals**: faction-level covert ops (user chose systemic agendas).

## Concepts

| Source | Covert activity |
|---|---|
| Grudge (relations, episodes) | Assassination of a specific person |
| Greed | Theft from stashes, robbing sleeping comrades |
| Ambition / rivalry | Sabotage, framing a rival |
| Low loyalty + low morale | Desertion (steal supplies, sneak out at night) |
| Rival faction offer (A-Life bribe event) | Spying, letting enemies in, betrayal |

## Data

```cpp
// Sketch
struct FCovertPlanAction {              // GOAP actions
    FName Id;                           // WaitUnobserved, GoTo, TakeFromStash, Kill, Sabotage, Leave, Report
    FWorldStateMask Pre, Eff; float Cost;
};
struct FObservationEstimate {           // the agent's belief of who can see it
    float MaxWatcherProbability;        // reverse VisPair estimate from own tracks
    uint8 AwakeNearby; uint8 BusyNearby;// sleeping / in scene (narrowed attention)
};
```

## Runtime

1. Agenda strength > threshold and **rate limit** (per POI/faction budget) → covert goal.
2. GOAP plan, e.g. *WaitUnobserved → GoTo(stash) → TakeFromStash → Leave*.
3. `WaitUnobserved` evaluates the agent's **own beliefs** about others' attention: who can see me (reverse
   VisPair), who sleeps, who is busy in a card game. Same stealth logic the player uses.
4. Act; normal stimuli emitted (sounds, visual).
5. **Detection** via others' perception + witness system → accusation scene, fight, expulsion or execution
   (doctrine), reputation/relations change, rumours.
6. **Spies** embedded via disguise; uncovered by odd behaviour signals (wrong place, radio at night, meeting
   strangers) accumulated by observers.

### Example: theft from a stash

```
Agenda: Greed(strength 0.8) on agent Vasya, camp "Old Farm" (bandits)
Goal:   HasStolenGoods
Plan:   WaitUnobserved(night) → GoTo(stash#3) → TakeFromStash(valuables) → GoTo(own bedroll) → Hide
Checks: owner asleep (belief), guard at gate facing outward (belief), card game in progress (narrowed attention)
Risk:   if any watcher probability > UnobservedThreshold during TakeFromStash → abort/delay
Detection paths:
  - direct witness (guard turned around) → crime event → accusation scene
  - later discovery: owner checks stash in morning routine → missing items → suspicion of recent visitors
```

### Example: desertion

```
Trigger: Loyalty < 0.2 && Morale state Wavering for > 2 game days
Plan:    WaitUnobserved(night) → TakeFromStash(food, ammo) → GoTo(POI exit away from guard post) → Leave
Result:  becomes loner record (A-Life), faction episode "deserter", possible bounty task
```

### Consequences by doctrine

| Doctrine | Theft caught | Spy uncovered | Murder |
|---|---|---|---|
| Bandits | Beating, item return, grudge | Execution | Feud / revenge agenda |
| Military | Arrest (jail POI) | Arrest + interrogation scene | Arrest / execution |
| Stalkers | Expulsion from camp | Expulsion, rumour | Hunt by camp members |

## Interfaces

| Direction | Interface |
|---|---|
| In | Agendas, beliefs about others, schedule (night), stash ownership |
| Out | Covert actions, social events (crimes) for witness system |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| Covert events per POI per game day (cap) | 0.5 | 0–3 | events |
| `UnobservedThreshold` | 0.15 | 0.05–0.5 | probability |

## Budgets

- Covert planning rare; ≤ 100 µs per plan.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Never unobserved | Plan times out; agenda decays or waits for night |
| Caught mid-act | Flee/fight by personality; social consequences |

## Debugging

- Agenda panel: agenda, plan, observation estimate, rate-limit budget; "force agenda" debug.

## Tests & KPIs

- Theft succeeds only when thief believes unobserved; detected when actually perceived.
- Rate within band over 100 accelerated hours.
- KPI: covert events and detection rates per culture.

## Modding

Agenda types and GOAP actions data; custom logic via scripts.

## Open questions

- Player-targeted covert agendas (NPC robs sleeping player) — enable?

## See also

- `needs-and-agendas.md`, `10-psychology/`, `03-memory-beliefs/episodic-spatial-social.md`
