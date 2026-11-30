---
title: Duty rosters
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../05-squads-factions/job-board-and-claims.md, activities-and-smart-objects.md]
related-adrs: [adr-0004-dual-utility-selection]
---

# Duty rosters

## Purpose

Guarantees that bases and camps are **manned**: guards on posts, patrols walking, radio watch, shift changes —
posted as jobs on the POI job board and allocated before leisure.

## Responsibilities / Non-goals

**Responsibilities**: roster definitions, duty posting by time window, allocation with fairness, shift
handover, reposting after losses, vigilance tracking.

**Non-goals**: leisure choice (`needs-and-agendas.md`).

## Concepts

- **Duty manager** per occupied POI: posts roster requirements for the current window as jobs.
- **Allocator** (single writer) guarantees coverage.
- **Shift** with fixed length; **handover scene**: new guard arrives before old leaves.
- **Vigilance**: starts high, decays with time on duty (personality/discipline), resets on handover.

## Data

```cpp
// Sketch
struct FDutyRequirement {
    FName Activity;                    // GuardPost, Patrol, RadioWatch, GateKeeper, JailGuard
    TArray<FCountByWindow> Counts;     // e.g. 2 by day, 3 at night
    float ShiftLengthHours;
    uint8 MinRank;
    FName HandoverScene;
    FName SlotOrRoute;                 // post slot or patrol route id
};
struct FDutyRosterDef { FName Culture; FName PoiType; TArray<FDutyRequirement> Duties; };
```

## Runtime

1. On window change / shift end / loss → duty manager computes required vs current, posts jobs.
2. Eligible agents score duties: role & rank match, fatigue, **hours worked (fair rotation)**, diligence vs
   laziness, injuries.
3. Allocator assigns; leisure agents pulled if necessary (grumble barks).
4. **Handover**: new guard walks to post → `ShiftChange` scene (exchange, bark, gesture) → old guard released.
5. Combat: duties suspended; POI defence handled by squad HTN; after combat, roster reposts.

### Vigilance

```
Vigilance(t) = 1 − DecayRate × TimeOnDuty × (1 − Discipline) × (Lazy ? 1.5 : 1)
             (+ night, + boredom, − coffee/smoke break effects)
```
Affects perception attention gain → bored guards late in shift are a stealth opportunity.

### Jails

Jail POIs use rosters for jail guards and cell checks; missing prisoner → alert, hypothesis search, lockdown
squad HTN domain.

### Example roster (military checkpoint)

| Duty | Day (06–20) | Night (20–06) | Shift | Handover |
|---|---|---|---|---|
| Gate guard | 2 | 3 | 4 h | `ShiftChange` |
| Tower sentry (DMR) | 1 | 1 | 3 h | `ShiftChange` |
| Perimeter patrol (route A) | 2 | 2 | 2 h | Meet at gate |
| Radio watch | 1 | 1 | 6 h | Desk handover |
| Jail guard (if jail POI) | 1 | 2 | 4 h | Cell check scene |

### Allocation scoring (Sketch)

```cpp
// Sketch
float ScoreDuty(const FAgentView& A, const FDutyJob& J)
{
    if (!A.MeetsRank(J.MinRank) || A.IsInjuredSeverely()) return 0.f;
    float S = 1.f;
    S *= Curve_Fatigue.Sample(A.Fatigue);                 // tired → lower
    S *= Curve_HoursWorked.Sample(A.HoursWorkedToday);    // fair rotation
    S *= A.HasRole(J.PreferredRole) ? 1.2f : 1.f;
    S *= FMath::Lerp(0.7f, 1.2f, A.Trait(ETrait::Diligence));
    return S;
}
```

## Interfaces

| Direction | Interface |
|---|---|
| In | Roster assets, time of day, POI population, combat state |
| Out | Jobs on POI board, vigilance values to perception |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `ShiftLengthHours` | 4 | 1–12 | game h |
| `RepostDelay` | 10 | 1–60 | s |
| `VigilanceDecayRate` | 0.1 | 0–0.5 | per hour |

## Budgets

- Duty manager ≤ 5 µs per POI per event; event-driven.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Roster > population | Fill by priority order; validation warning at cook |
| Guard dies | Repost within `RepostDelay` |

## Debugging

- Camp panel: coverage per duty, shift timers, hours worked, vigilance bars.

## Tests & KPIs

- Coverage ≥ requirement at all times except combat/after deaths (reposted within delay).
- Handover never leaves post empty.
- KPI: duty fairness (hours spread), vigilance distribution.

## Modding

Rosters per culture/POI type are data.

## Open questions

- Officer inspections (military) as a roster duty?

## See also

- `scenes.md`, `schedules-and-culture.md`, `interrupts-and-resume.md`
