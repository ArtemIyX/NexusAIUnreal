---
title: Daily life overview
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../05-squads-factions/job-board-and-claims.md, ../04-decision/utility/utility-ai.md, ../04-decision/hfsm/hfsm-runtime.md]
related-adrs: [adr-0004-dual-utility-selection, adr-0002-statetree-editor-custom-runtime]
---

# Daily life overview

## Purpose

Daily life is the peaceful half of the sandbox: bandits smoking and playing guitar at the campfire, military
guards on posts and patrols, roamers going on expeditions, sleepers, drinkers — and occasionally someone
trying to steal, spy or kill. Designers author **activities**; the system **assigns** agents to them.

## Decisions (from design interview)

| Topic | Decision |
|---|---|
| Structure | **Activities + slots**; designers author, system assigns |
| Activity types | Social/ambient, duty, expeditions, covert/conflict |
| Group activities | **Role-based scenes** (guitar + listeners, storyteller + audience, cards, shift handover) |
| Interrupts | **Graceful & layered**: glance → pause → ready → combat; resume later |
| Assignment | **Faction duty roster + utility**, same job board as combat |
| Needs | Physical, psychological, economic, ambition/agenda |
| Covert | **Systemic agendas** (grudge, greed, rivalry, loyalty) |
| LOD | **Abstract far, detailed near** |
| Authoring | Activity = **HFSM subtree** (StateTree-authored) |
| Slots | **POI templates + smart objects** |
| Consequences | World state, perception, social, economy |

## Responsibilities / Non-goals

**Responsibilities**: activities, slots, smart objects, duty rosters, scenes, needs & agendas, covert
activities, interrupts & resume, schedules & culture, LOD abstraction.

**Non-goals**: dialogue with the player, barks content (separate), combat (other folders).

## Concepts

| Concept | Meaning | Doc |
|---|---|---|
| Activity | Something to do, with requirements, roles, behaviour, effects | `activities-and-smart-objects.md` |
| Smart object | World object advertising activities and slots | `activities-and-smart-objects.md` |
| Slot | Reservable place + pose for one role | `activities-and-smart-objects.md` |
| Duty | Required activity posted by POI roster | `duty-rosters.md` |
| Scene | Multi-actor activity with synced roles | `scenes.md` |
| Needs / Agenda | Drivers of free time and long-term goals | `needs-and-agendas.md` |
| Covert activity | Theft, spying, assassination, desertion | `covert-agendas.md` |
| Interrupt profile | Layered reaction + resume rules | `interrupts-and-resume.md` |
| Schedule / culture | Time windows, faction lifestyle | `schedules-and-culture.md` |

## Architecture

```
POI (occupied by faction culture)
 ├─ Smart objects + slots (from POI template, refined on stream-in)
 ├─ Duty manager ── posts duties (roster × time window) ──► POI job board ──► allocator
 ├─ Scene hosts (campfire, table) ── run scene coordinators
 └─ Agents
      ├─ on duty   → duty activity subtree
      ├─ free time → utility (Needs / Leisure buckets) → activity subtree
      ├─ expedition→ A-Life goal (leave POI)
      └─ agenda    → covert planner (rate-limited)
Every activity subtree: Approach → Setup → Loop → Teardown → Exit (always releases slot/props)
```

## Data

See linked docs; core assets: `FActivityDef`, `FSmartObjectDef`, `FDutyRosterDef`, `FSceneDef`,
`FCultureDef`, `FAgendaDef`.

## Runtime

- Duty layer first (coverage guaranteed by allocator), free-time layer by utility, scenes coordinate groups.
- Agents in activity loops are cheap (waiting on animation events); perception continues for interrupts.

### A day in a bandit camp (illustration)

| Time | What the system does |
|---|---|
| 08:00 | Roster posts 1 gate guard (lax culture); most agents sleep (fatigue high, culture sleeps late) |
| 12:00 | Hunger rises → communal meal scene forms at campfire (cook + diners) |
| 14:00 | Money need of 2 agents → expedition goal (scavenge battle site heard yesterday) → leave POI |
| 18:00 | Guitar starter claims music slot → listeners join (JoinableBonus + friends) |
| 21:00 | Drinking round + card game scene; one argument (temper + alcohol) → fistfight |
| 02:00 | Gate guard vigilance low; greedy agent's theft agenda fires (`covert-agendas.md`) |
| 02:30 | Distant gunshot → layer 1 glance for sleepers? no (asleep); guard → layer 2 pause & watch |

## Interfaces

| Direction | Interface |
|---|---|
| In | Needs, personality, schedule, perception (interrupts), A-Life goals |
| Out | Slot reservations, HFSM subtree selection, world/social/economy effects, stimuli (music, light, smell) |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| Leisure re-evaluation rate | 0.5 | 0.2–1 | Hz |
| Variety penalty half-life | 2 | 0.5–8 | game h |

## Budgets

- Idle camp agent in loop ≤ 15 µs/tick; daily-life systems total ≤ 0.2 ms/tick AI thread.

## Failure modes & fallbacks

- No valid activity → Idle fallback (stand/wander near POI).
- Slot invalid after stream-in → alternate slot.

## Debugging

- Camp overview panel: who is where, needs bars, duty coverage, scene states, vigilance, agendas,
  "why this activity" utility breakdown. Camp simulator in editor (time slider, interrupts).

## Tests & KPIs

- Duty coverage, no double-occupied slots, scenes start only with min roles, layered interrupts, variety entropy.

## Modding

Activities, smart objects, rosters, cultures and agenda types are data; scripts for unusual agenda logic.

## Open questions

- Should players be able to join scenes (sit at campfire, play cards)? (Interaction topic, out of AI scope.)

## See also

- All files in `13-daily-life/`, `09-alife-lod/goals-and-routing.md`, `10-psychology/`
