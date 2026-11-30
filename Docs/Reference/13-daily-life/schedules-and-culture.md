---
title: Schedules and culture
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [duty-rosters.md, needs-and-agendas.md]
related-adrs: []
---

# Schedules and culture

## Purpose

Factions live differently. **Culture** defines which activities a POI offers and how a faction spends its
day; **schedules** define time windows (mealtimes, curfew, lights out, gates) that bias utility and rosters.

## Responsibilities / Non-goals

**Responsibilities**: culture definitions, POI schedules, weather influence, LOD abstraction of daily life.

**Non-goals**: specific activity behaviour.

## Concepts

| Culture | Lifestyle |
|---|---|
| **Bandits** | Sleep late, drink and play at night, lax guard duty, gambling, smoking, guitar |
| **Military** | Strict schedule, drills, inspections, disciplined shifts, curfew, weapon cleaning, radio watch |
| **Stalkers** | Flexible, expeditions by day, campfire stories at night |
| **Zealots** | Rituals and prayers (custom activities) |

Schedules **bias** utility and roster requirements; only duties are hard.
Weather: rain moves leisure under roofs; cold pulls everyone to fires; fog raises guard requirements
(doctrine).

## Data

```cpp
// Sketch
struct FCultureDef {
    FName Id;
    TArray<FName> ActivitySet;          // offered activities at occupied POIs
    TArray<FName> Rosters;              // per POI type
    FNeedRates NeedRates;               // e.g. bandit drinking need
    TArray<FScheduleWindow> Schedule;   // name, hours, utility modifiers, roster modifiers
    FAgendaRates AgendaRates;           // covert propensity
};
struct FScheduleWindow { FName Name; float StartHour, EndHour; TArray<FUtilityModifier> Mods; };
```

## Runtime

- A conquered POI **changes its life**: new culture loads its activity set and rosters.
- Time of day (global) + POI schedule window → modifiers applied to utility and roster counts.
- Night: rosters increase guards (doctrine), lights out for military, drinking for bandits.

### LOD

| Tier | Daily life |
|---|---|
| Near | Full subtrees, scenes, props, chatter, signatures, interrupts |
| Far | Agents occupy slots without animation; **signatures still emitted** (campfire light, music) |
| Very far | Abstract time blocks with need/economy/world/social deltas (seeded); **duty coverage → POI security level** (sleeping guards at 3 a.m. = raid bonus in statistical combat); covert agendas → statistical events |

Promotion materializes agents **mid-activity** in slot with props attached and random animation phase.

### Example schedules

| Window | Bandits | Military | Stalkers |
|---|---|---|---|
| 06–09 | Sleep (most) | Wake, drill, breakfast | Wake, prepare expedition |
| 09–13 | Lazy chores, cards | Duties, patrols, maintenance | Expeditions out |
| 13–14 | Meal | Meal (communal) | Meal (wherever) |
| 14–19 | Scavenging, drinking starts | Duties, training, inspection | Expeditions return, trade |
| 19–23 | Guitar, drinking, cards | Meal, weapon cleaning, curfew 22:00 | Campfire stories |
| 23–06 | Drinking late, few guards | Lights out, night shifts | Sleep, 1 watch |

### Window modifiers (Sketch)

```cpp
// Sketch
float ApplyScheduleModifiers(float Score, FName Activity, const FCultureDef& C, float Hour, const FWeather& W)
{
    for (const FScheduleWindow& Win : C.Schedule)
        if (Win.Contains(Hour))
            for (const FUtilityModifier& M : Win.Mods) if (M.Activity == Activity) Score *= M.Multiplier;
    if (W.bRaining && IsOutdoorActivity(Activity)) Score *= 0.5f;
    return Score;
}
```

## Interfaces

| Direction | Interface |
|---|---|
| In | Global time, weather, POI ownership |
| Out | Utility modifiers, roster modifiers, POI security level |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| Night guard multiplier (military) | 1.5 | 1–3 | factor |
| Rain indoor bias | 0.5 | 0–1 | utility |

## Budgets

- Negligible (event-driven window changes).

## Failure modes & fallbacks

- Culture missing for faction → default stalker culture + warning.

## Debugging

- Camp simulator: time-of-day slider, culture switch, weather toggle, time acceleration.

## Tests & KPIs

- Conquered POI switches activity set within one schedule window.
- Very-far security level matches near duty coverage statistics.
- KPI: time share per activity category per culture.

## Modding

Cultures, schedules and activity sets are data; new cultures for new factions.

## Open questions

- Seasonal schedules (winter) if seasons are added.

## See also

- `duty-rosters.md`, `daily-life-overview.md`, `09-alife-lod/encounters-and-statistical-combat.md`
