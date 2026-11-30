---
title: Activity and smart object editors
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 13-daily-life/activities-and-slots.md
  - 13-daily-life/duty-rosters-and-schedules.md
  - 04-decision/hfsm/statetree-authoring.md
related-adrs:
  - adr-0002-statetree-editor-custom-runtime
---

# Activity and smart object editors

## Purpose

Author daily-life content — activities with role subtrees, smart objects with slots, duty rosters, schedules and faction cultures — and **simulate a camp** in the editor with time acceleration and injected interrupts, so designers can see camps live before the game runs.

## Users

| User | Use |
|---|---|
| Designers (daily life, POIs) | Activities, cultures, rosters |
| Animators | Activity animation loops, props attachment |
| World/generation designers | POI templates and smart object placement |
| Modders | New activities, objects, cultures |

## Features

- **Activity editor** (`ActivityDef` + role StateTree subtrees from the skeleton template).
- **Smart object editor** with slot gizmos and preview mannequins.
- **Duty roster & schedule editor** (timeline).
- **Culture editor** (activity sets per faction).
- **Camp simulator** (time-of-day, acceleration, interrupts, per-agent breakdown).

## Asset fields edited

### `ActivityDef`

| Field | Notes |
|---|---|
| `Id`, `Category` | Social / Duty / Expedition / Covert / Need |
| `Requirements` | Tag query: faction culture, role, traits (Musician, Smoker), items (Guitar) |
| `Windows` | Allowed/preferred hours, weather conditions |
| `MaxArousal` | Can't start when alert |
| `Roles[]` | Name, min/max, slot type, StateTree subtree, props |
| `SceneEvents[]` | Named sync events (SongStart, SongEnd, Round, StoryBeat) |
| `Duration` | Range |
| `NeedEffects`, `WorldEffects`, `SocialEffects` | Applied on Exit / per minute |
| `Signatures` | Music dB, talk, light, smell |
| `ActorPerception` | Sleeping / NarrowedAttention / Vigilant |
| `Interrupts` | Thresholds per layer (glance/pause/ready/combat), resumable, prop drop time |
| `Utility` | Considerations (needs, personality fit, friends present, novelty) |

### `SmartObjectDef`

| Field | Notes |
|---|---|
| `Activities[]` | Advertised activities and which slots/roles |
| `Slots[]` | Local transform, pose, clearance, capacity, facing |
| `State` | Default (lit/out, stocked/empty, open/closed) |
| `Props[]` | Prop items, attach points |

### `DutyRosterDef`, `ScheduleDef`, `CultureDef`

| Asset | Fields |
|---|---|
| Roster | Duty activity, count per time window, shift length, min rank, handover scene |
| Schedule | Meals, curfew, lights out, gate times, weather overrides |
| Culture | Activity set per POI type, roster, schedule, substance policy |

## UI layout (text mock)

### Activity editor

```
┌ Activity: PlayGuitar ─────────────────────────────────────────────────────────────────┐
│ Category Social   Window 18:00–03:00 (pref 20–24)   Weather: not raining outdoors      │
│ Requirements: trait Musician · item Guitar · culture ∈ {Bandit, Stalker}               │
│ Roles: Player   1     slot Seat   subtree ST_Guitar_Player   props: Guitar            │
│        Listener 0–5   slot Seat   subtree ST_Guitar_Listener                          │
│ Scene events: SongStart · SongEnd · Request                                           │
│ Effects: fun +0.3/min · social +0.2/min · cohesion +0.05                              │
│ Signatures: music 70 dB (noise floor +8 dB within 15 m) · laughter                    │
│ Interrupts: glance <.3 · pause <.5 · ready <.8 · combat ≥.8 · resumable ☑ · drop 1.5 s │
│ Utility: Fun need ×1.0 · Musician trait ×1.2 · friends present ×0.8 · novelty ×0.5    │
│ [Open subtree] [Simulate in camp…] [Validate]                                         │
└───────────────────────────────────────────────────────────────────────────────────────┘
```

### Smart object editor (viewport)

```
┌ Smart Object: Campfire_Large ─────────────────────────────────────────────────────────┐
│ Slots: 6 Seat · 1 Cook · 1 Music   capacity 8   state: [lit ▾]                         │
│ Viewport: ○ seat1 (mannequin sitting) ○ seat2 ... ⊕ cook (stirring pot)               │
│ Advertised: SitAndChat(seat) · PlayGuitar(music+seat) · Cook(cook) · Story(seat)      │
│ Clearance ✓ all · reachable (test nav) ✓ 7/8 ✗ seat6 blocked by log                   │
└───────────────────────────────────────────────────────────────────────────────────────┘
```

### Roster timeline

```
┌ Roster: Military_Checkpoint ───────────────────────────────────────────────────────────┐
│ hour   00 02 04 06 08 10 12 14 16 18 20 22                                              │
│ Gate    3  3  3  2  2  2  2  2  2  2  3  3   shift 4 h  handover: ShiftChange          │
│ Patrol  1  1  1  1  1  1  1  1  1  1  1  1   route PR_Perimeter                        │
│ Radio   1  1  1  1  1  1  1  1  1  1  1  1   shift 6 h                                 │
└────────────────────────────────────────────────────────────────────────────────────────┘
```

### Camp simulator

```
┌ Camp Simulator: BanditCamp_A  culture Bandit  agents 7 ─────────────────────────────────┐
│ Time 22:40 [◀][▶ ×20][▮▮]  Weather [Clear ▾]  Needs override [—]                       │
│ Scenes: PlayGuitar (1+4) · Cards (3)        Duty: gate 1/1 ✓ · patrol 0/1 ✗ (grumble)   │
│ Inject: [Gunshot 300 m] [Gunshot 30 m] [Stranger approaches] [Rain] [Thief agenda]      │
│ Agent Vasya: Listener   fun .70 social .62 → chose Listener (friends present ×0.8)       │
│ Agent Kolya: Guard      vigilance .54 ↓ (2.5 h on duty, lazy)                            │
│ Interrupt log: 22:31 gunshot 300 m → glance ×5, pause ×1, resume 100%                    │
│ KPIs (24 h): variety entropy 2.4 · duty coverage 98% · scenes/h 1.6                      │
└─────────────────────────────────────────────────────────────────────────────────────────┘
```

## Validation

| Rule | Severity |
|---|---|
| Role subtree missing Exit path / not releasing slot | Error |
| Referenced animation/prop missing | Error |
| Scene min roles > available slots on any advertising object | Error |
| Interrupt thresholds not monotonic | Error |
| Slot unreachable or no clearance (in validation map) | Error |
| Roster requirement > typical POI population | Warning |
| Activity without effects | Warning |
| Activity never chosen in 24 h simulation | Warning |

## Workflows

**Designer: new ambient activity**
1. Create `ActivityDef` from template; fill requirements/effects/signatures.
2. "Open subtree" → skeleton (Approach → Setup → Loop → Teardown → Exit); plug anim loops/props.
3. Add to smart objects or culture set.
4. Camp simulator: run 24 h ×100; inject interrupts; check resume and KPIs.

**World designer: POI template**
1. Place smart objects in POI template; check slot reachability overlay.
2. Assign culture defaults; simulate.

**Modder**
1. Add activities/objects/cultures as data; optional script for agenda logic.
2. Validate; simulate; cook.

## Live preview / debug integration

- PIE camp overview panel links to activity/roster assets; scene participants highlighted in editor.
- "Why this activity" breakdown from utility trace.

## Hot reload

Activity/roster edits recook; agents finish current activity loop then pick up new definitions; slot layout changes require POI reload.

## CI hooks

- 24 h accelerated camp simulations per culture: duty coverage ≥ target, variety entropy ≥ target, no slot double occupancy, no leaked props.
- Validation on cook.

## Integration

Cooked into daily-life runtime; POI templates reference smart objects; A-Life very-far uses activity effects abstractly.

## Open questions

- Procedural slot placement helper (geometry analysis) — later.

## See also

- [faction-doctrine-editors.md](faction-doctrine-editors.md)
- [utility-profile-editor.md](utility-profile-editor.md)
