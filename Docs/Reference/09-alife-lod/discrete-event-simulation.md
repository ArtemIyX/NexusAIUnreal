---
title: Discrete-event simulation (very-far tier)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [records-and-persistence.md, world-graph.md]
related-adrs: [adr-0008-discrete-event-alife]
---

# Discrete-event simulation

## Purpose

The very-far tier is simulated with a **discrete-event queue**: squads and populations do not tick; each
schedules its next event. Idle squads cost nothing; running late is harmless because time is exact.

## Responsibilities / Non-goals

**Responsibilities**
- Priority queue of time-stamped events; budgeted processing per AI tick.
- Event handlers: arrivals, activity ends, need thresholds, encounters, combat rounds, world events.
- Exact catch-up when processing is deferred.

**Non-goals**
- Goal choice logic (`goals-and-routing.md`), encounter/combat math (`encounters-and-statistical-combat.md`).

## Concepts

| Event | Generated when |
|---|---|
| `ArriveNode` | ETA along current edge |
| `ActivityEnd` | Slot duration ends (sleep 6 h, guard 2 h) |
| `NeedThreshold` | Predicted time when hunger/fatigue/ammo crosses threshold |
| `EncounterCheck` | Entering a region with other squads present |
| `WorldEvent` | Emission warning, faction order, rumour received |
| `CombatRound` | Ongoing statistical fight |
| `PopulationTick` | Low-rate breeding / migration evaluation per population |

**Position is a function of time**: `Pos(t) = Lerp(edge, (t − t0) / duration)` → no ticking needed to know
where a squad is; no teleporting.

## Data

```cpp
// Sketch
enum class ESimEventType : uint8 { ArriveNode, ActivityEnd, NeedThreshold, EncounterCheck,
                                   WorldEvent, CombatRound, PopulationTick };
struct FSimEvent {
    uint64 Time;          // game time, ms
    uint32 Owner;         // squad / population / combat id
    ESimEventType Type;
    uint32 Payload;       // event-specific index
    uint32 Seq;           // tie-break → deterministic order
};
struct FSimEventLess { bool operator()(const FSimEvent& a, const FSimEvent& b) const
    { return a.Time != b.Time ? a.Time > b.Time : a.Seq > b.Seq; } };
```

## Runtime

```cpp
// Sketch
void FALifeSim::Advance(uint64 Now, float BudgetMs)
{
    FBudgetTimer Budget(BudgetMs);
    while (!Queue.IsEmpty() && Queue.Top().Time <= Now && Budget.HasTime()) {
        FSimEvent E = Queue.Pop();
        FSquadRecord* S = Squads.Find(E.Owner);
        if (S && S->Tier != ESimTier::VeryFar) continue;     // owned by another tier now
        switch (E.Type) {
            case ESimEventType::ArriveNode:     OnArrive(*S, E.Time); break;
            case ESimEventType::ActivityEnd:    OnActivityEnd(*S, E.Time); break;
            case ESimEventType::NeedThreshold:  Replan(*S, E.Time); break;
            case ESimEventType::EncounterCheck: ResolveEncounters(*S, E.Time); break;
            case ESimEventType::CombatRound:    StepCombat(E.Payload, E.Time); break;
            case ESimEventType::WorldEvent:     OnWorldEvent(*S, E); break;
            case ESimEventType::PopulationTick: TickPopulation(E.Owner, E.Time); break;
        }
        // every handler schedules the owner's next event (exactly one outstanding per owner)
    }
}
```

- **Handlers use event time, not wall time** → deferred events produce identical results.
- **One outstanding event per owner** (plus combat rounds); replacing an event bumps a generation counter;
  stale events are skipped.
- Seeded RNG from `(OwnerSeed, EventTime)` → deterministic.

### Interaction with Far/Near

When a squad promotes, its pending event is ignored (tier check). On demotion, a new event is scheduled from the
current intent. Combats that were near-tier and demote become statistical with carried-over state.

### Time acceleration

Debug tool: advance game time ×10/×100/×1000; the queue simply processes more events per tick (budget lifted in
debug mode).

## Interfaces

| Direction | Interface |
|---|---|
| In | Records, world graph, goal planner, combat resolver |
| Out | Record updates, world events, rumours, corpse/prisoner records |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `VeryFarBudget` | 0.6 avg / 1.0 cap | 0.2–2 | ms per AI tick |
| `PopulationTickInterval` | 30 | 5–240 | game min |
| `MaxEventsPerTick` | 2000 | — | safety cap |

## Budgets

- ≤ 20 µs per event on average; ~2,000 squads + 2,000 populations → a few events/s → well under budget.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Budget exhausted repeatedly | Events remain queued (exact catch-up); overload counter; first in degradation order |
| Owner deleted | Event skipped (lookup fails) |
| Queue growth (bug: multiple events/owner) | Invariant check in dev: ≤ 1 outstanding per owner (+ combats) |

## Debugging

- Event log (filter by owner/type), queue depth graph, events/sec, "step one event" control.
- Per squad: next event, ETA, intent.

## Tests & KPIs

- Determinism: same seed + same time span → identical record hashes regardless of per-tick budget.
- Catch-up: processing with budget 0.1 ms vs unlimited → identical final state.
- Invariant: ≤ 1 outstanding non-combat event per owner.
- KPI: average event latency (Now − Time), queue depth.

## Modding

Mods can add `WorldEvent` types and script handlers (low rate, budgeted); core event types are fixed.

## Open questions

- Should populations use a separate coarser queue (daily ticks) to reduce event count further?

## See also

- `goals-and-routing.md`, `encounters-and-statistical-combat.md`, `economy-population-events.md`
