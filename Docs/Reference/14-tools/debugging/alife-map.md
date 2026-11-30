---
title: A-Life map
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 09-alife-lod/world-graph.md
  - 09-alife-lod/discrete-event-simulation.md
  - 09-alife-lod/tier-transitions.md
  - 14-tools/debugging/trace-system.md
related-adrs:
  - adr-0008-discrete-event-alife
---

# A-Life map

## Purpose

A global debug view of the living world across **all LOD tiers**: squads, populations, legends, prisoners, hazards, events, faction control and economy, with time controls. It is how designers verify that the world lives sensibly without the player and how programmers verify tier transitions.

## Users

World/faction/ecology designers, AI programmers, QA, balance designers.

## Features

### Map content

| Element | Shown as | Details on click |
|---|---|---|
| Regions | Tinted cells by faction control; danger heat; population bars per species | Control history, danger sources, population records |
| POIs | Icons: base, camp, trader, shelter, jail, lair, loot site | Occupancy, slots, duty coverage, security level, prisoners |
| Travel network | Edges coloured by traffic and danger | Faction costs per edge |
| Squads | Dot coloured by faction, label = intent, route polyline, ETA | Members, goal utility breakdown, plan, memory summary, event history |
| Tiers | Ring style: solid near, dashed far, hollow very far; pin icon | Tier reason, relevance score |
| Legends | Diamond with name | Traits, scars, roaming pattern, kills, memory of player |
| Moving hazards | Icon + forecast corridor | Path, speed, casualties caused |
| Events | Encounter swords, combat rounds, emission countdown, migrations | Participants, round results, outcome |
| Rumours | Speech icon at origin | Content, spread path, distortion |

### Controls

- Pause / step one event / play ×1 / ×10 / ×100 / ×1000.
- Filters: faction, species, tier, event type; search by name/id.
- **Follow squad**: camera follows; as it approaches the player, normal tier promotion runs.
- Debug commands: force tier, spawn squad (faction/doctrine), trigger event (emission, migration), kill/teleport (debug only, logged).

### Graphs

- Faction sizes over time; deaths/hour by cause (combat, hazard, emission, creatures, starvation).
- Gear level and money in circulation per faction; trader stock.
- Legend count (seeded vs emergent); prisoners held.
- Inflow vs outflow per faction; faction lifecycle (Active / Collapsing / Destroyed / Re-emerging).

### Transition log

Every promotion/demotion: time, squad, from/to tier, reason, placement query result (candidates, chosen, "not visible to player" checks), delays and retries.

## UI layout (text mock)

```
┌ A-Life Map ──────────── day 3 14:32  [▮▮] [▶ ×100] [step ⏭] [Follow: Patrol-7] ───┐
│ Filters: Faction [All ▾] Species [All ▾] Tier [x]near [x]far [x]vfar  Events [All ▾]│
│                                                                                    │
│   ⌂ Duty base (12/16, sec .9)      ● Patrol-7 → Farm  ETA 14:51 [far]              │
│        ░░░░░ Duty                        ⚔ Bandits vs Stalkers  round 3 (2:1)        │
│   ▓▓▓ Bandits  ⌂ camp (7, sec .4 night)      ◆ One-Eyed Bear (legend, 3 kills)     │
│                       ☢ black hole → swamp road (forecast 20 min)                  │
│   ⛨ shelter A 14/20   ⛨ shelter B 20/20 (full)        emission in 06:12            │
├────────────────────────────────────────────────────────────────────────────────────┤
│ Graphs: [Population] [Deaths/h] [Economy] [Legends] [Inflow/Outflow]               │
│ Transition log (24) ▾  14:31:58 Patrol-7 vfar→far  relevance .41  placement ok      │
└────────────────────────────────────────────────────────────────────────────────────┘

Squad record panel:
  Patrol-7 (Military) · 4 members · Morale .7 · Intent Travel→Farm(slot Guard×2)
  Goal scores: Patrol .62 | Resupply .31 | HuntPlayer .12
  Memory: danger(Farm) .2 · player profile: sniper .6
  Events: 13:02 encounter Bandits (won, 1 wounded) · 13:40 trade at trader
```

## Data it edits / reads

| Reads | Source |
|---|---|
| Agent/squad/population/legend records | A-Life store |
| Event queue and history | Discrete-event sim (+ trace records) |
| World graph dynamic state | Faction control, danger, shelters, traders |
| Tier manager log | Relevance, transitions |

Edits only through debug commands (logged, dev only).

## Validation

Highlighted automatically:
- placement failures and promotions delayed > N s;
- inventory mismatch between tiers (must be zero);
- lifecycle events (faction collapsed / destroyed / re-emerged) and species extinction warnings;
- shelters over capacity;
- squads with no event scheduled (stuck in very far).

## Workflows

**Ecology sanity check**
1. Accelerate ×1000 for 100 game hours.
2. Check population and inflow/outflow graphs; no species extinction, no explosion; faction lifecycle events plausible.
3. Inspect regions with abnormal deaths.

**Emission test**
1. Trigger emission; watch shelter routing, fights at full shelters, casualties.

**Continuity test**
1. Follow a squad from very far into near.
2. Compare members, gear and intent before/after promotion (transition log).

## Integration

A-Life sim, tier manager, trace system (A-Life records), debug command channel, remote viewer for dedicated servers.

## Tests

| Test | Expectation |
|---|---|
| Accelerated 100 h soak | Populations within bands, no species extinction, active factions within band, no anomaly highlights |
| Follow-squad promotion | Zero inventory mismatches, no visible placement |
| Map performance | 5 000 records drawn at ≥ 30 fps in editor |
| Debug commands | Logged in trace; disabled in shipping |

## Open questions

- Web-based remote viewer for dedicated servers vs native viewer over debug socket — proposed native first.

## See also

- [trace-system.md](trace-system.md)
- [../../09-alife-lod/tier-transitions.md](../../09-alife-lod/tier-transitions.md)
- [../../11-creatures/](../../11-creatures/)
- [../../13-daily-life/](../../13-daily-life/)
