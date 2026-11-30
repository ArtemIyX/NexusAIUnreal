---
title: A-Life goals and routing
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [world-graph.md, discrete-event-simulation.md, ../13-daily-life/needs-and-agendas.md]
related-adrs: [adr-0008-discrete-event-alife, adr-0004-dual-utility-selection]
---

# A-Life goals and routing

## Purpose

How very-far (and far) squads decide **what they want** (goals) and **how to get there** (plans/routes on the
world graph). It is the long-horizon brain of the sandbox.

## Responsibilities / Non-goals

**Responsibilities**
- Goal selection by utility over needs, faction tasks, opportunities, personal agendas, survival.
- Short GOAP-style plans over abstract actions (travel, activity, trade, hunt, loot).
- Faction-specific routing over the world graph.
- Same needs model as near-tier daily life (consistency across tiers).

**Non-goals**
- Near-tier tactics (squad HTN), daily-life slot assignment at loaded POIs (`13-daily-life`).

## Concepts

| Goal family | Examples |
|---|---|
| Needs | Rest, eat, heal, resupply ammo, sell loot, buy gear |
| Faction tasks | Patrol region, guard POI, capture region, raid camp, escort trader, hunt mutants, hunt the player (bounty) |
| Opportunity | Loot a battle site, explore unexplored POI, artifact rumour, systemic task from board |
| Personal / agenda | Revenge (episode), get rich, rise in faction, desert |
| Survival | Flee danger, seek shelter (emission), retreat after losses |

Goal selection uses **dual utility**: Survival > Faction orders > Needs/Agenda > Opportunity > Idle.

## Data

```cpp
// Sketch
struct FALifeGoalDef {
    FName Id; uint8 Bucket;
    FTagQuery Requirements;                 // faction, role, squad composition
    TArray<FConsideration> Considerations;  // needs, money, danger, distance, doctrine weights
    FName PlanTemplate;                     // GOAP action set or fixed recipe
};

struct FALifeAction {                       // GOAP primitive (abstract, very-far)
    FName Id;
    FWorldStateMask Pre, Eff;               // HasMoney, AtPoi(Trader), HasLoot, Rested...
    float BaseCost;
    // execution: schedules events (travel ETA, activity duration)
};
```

## Runtime

1. On `NeedThreshold`, `ActivityEnd`, `WorldEvent` or plan failure → **Replan**.
2. Score goals (dual utility, doctrine weights, personality of leader, learning profile for player-hunt goals).
3. Build plan:
   - Simple goals = fixed recipes (Patrol: route list; Guard: claim slot).
   - Open-ended goals = **GOAP** over abstract actions (≤ 8 steps, cost-bounded search).
4. Route each Travel step via world-graph A* with faction costs (`world-graph.md`).
5. Schedule first event (`ArriveNode` ETA).

### Routing costs (faction view)

| Term | Effect |
|---|---|
| Danger memory | Avoid regions with recent deaths for this faction |
| Hostile control | Avoid enemy territory |
| Known hazards / moving hazards forecast | Avoid forecast corridors (e.g. wandering black hole) |
| Checkpoints / tolls | Cost depends on relation and money |
| Player intel | Avoid regions where the player is known strong (fear) or target them (grudge/bounty) |

### Consistency with daily life

The same `FNeeds` drive goals here and activities near-tier. A squad that "rested" abstractly for 6 h has the
same fatigue delta as one that slept in slots while the player watched.

## Interfaces

| Direction | Interface |
|---|---|
| In | Records (needs, agenda, knowledge), faction intel, task board, world graph |
| Out | Squad intent, scheduled events, slot reservations |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `GoapMaxDepth` | 8 | 4–12 | steps |
| `GoapMaxNodes` | 256 | 64–1024 | nodes |
| `ReplanCooldown` | 20 | 5–120 | game min |
| `RouteCacheTTL` | 60 | 10–240 | game min |

## Budgets

- Goal scoring ≤ 15 µs per squad; GOAP ≤ 100 µs worst case; executed only on events.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No goal above threshold | Idle goal (stay/rest at current POI) |
| Plan fails (route blocked, slot taken) | Replan with failed action penalized (cooldown) |
| GOAP budget exceeded | Use best partial plan or fixed fallback recipe |

## Debugging

- A-Life map: click squad → goal scores breakdown, plan, route, ETA, event history.
- "Why this goal?" — consideration values.

## Tests & KPIs

- Needs satisfaction: over 100 accelerated hours, average needs stay in healthy band per faction.
- Routing: Duty never routes through Freedom-controlled regions when alternative cost < 2×.
- KPI: goal distribution per faction, plan failure rate, average route length.

## Modding

Goals, GOAP actions, considerations and doctrine weights are data; custom goal scoring via sandboxed script
(low rate).

## Open questions

- Should squads split temporarily for parallel goals (one member sells loot while others rest)?

## See also

- `discrete-event-simulation.md`, `encounters-and-statistical-combat.md`, `13-daily-life/needs-and-agendas.md`
