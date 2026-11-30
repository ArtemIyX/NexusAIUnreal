---
title: Faction and doctrine editors
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 04-decision/htn/doctrine.md
  - 05-squads-factions/factions-and-relations.md
  - 10-psychology/faction-psych-doctrine.md
  - 09-alife-lod/economy-population-events.md
related-adrs: []
---

# Faction and doctrine editors

## Purpose

One place to define a faction's AI identity: relations, tactical doctrine, psychological doctrine, population and inflow, economy, culture and archetype mix — and, for creatures, species and ecology. Includes comparison views and accelerated A-Life / arena hooks so changes can be validated quickly.

## Users

| User | Use |
|---|---|
| Faction/world designers | Factions, relations, populations |
| Balance designers | Doctrine, economy, arenas |
| Ecology designers | Species, diets, lairs, legends |
| Modders | New factions/species |

## Features

- Tabs: Relations, Tactics, Psych, Population, Economy, Culture, Archetypes; Species/Ecology for creatures.
- Relations matrix grid with symmetric editing.
- Doctrine templates (Military, Bandit, Stalker, Zealot) to start from.
- Compare view (two factions) with diff highlights.
- Accelerated A-Life run and arena run buttons with result graphs.

## Asset fields edited

### `FactionDef`

| Field | Notes |
|---|---|
| `Name`, `Tags`, `Colors` | Identity |
| `Relations` | Row in matrix: base attitude per faction, wary thresholds, truce rules, shelter truce |
| `Doctrine` | Ref to `DoctrineDef` |
| `PsychDoctrine` | Ref to `FactionPsychDoctrine` |
| `Population`, `Economy`, `Culture` | Refs |
| `ArchetypeMix` | Archetypes with weights (rookie/average/veteran), personality ranges |
| `SquadTemplates` | Sizes, roles, weapon mix (MG/DMR share) |

### `DoctrineDef` (tactics)

Method weights / disabled methods, engagement range bands (preferred, max rifle range), ROE (hail, warning shot), patience (stalemate timers), smoke/grenade/molotov policies, light discipline, attack token limits, callout language, platoon usage.

### `FactionPsychDoctrine`

Surrender acceptance (conditions), prisoner handling (rob/release/escort/ransom/execute), rally strength, fanaticism floor, substance policy, player surrender outcome rules.

### `PopulationDef`

Inflow sources (entry points, bases), rates while active, regional caps, migration rules, **collapse threshold and re-emergence rule** (min dormant time, chance per review, triggers, seed squad/POI) — factions can be destroyed and may re-emerge (ADR-0013). Species (in `EcologyDef`) keep a **global minimum inflow**.

### `EconomyDef`

Resources, trader rules, price modifiers, counter-loadout capability (learning hooks limits).

### `SpeciesDef` / `EcologyDef` (creatures)

Body/size class, locomotion types, senses, drives baselines, attacks, tells, intimidation sensitivity; diet, prey/predator/rival lists, lair type, territory, activity schedule, population caps, respawn, migration, legends count (from world seed), legend trait pool.

## UI layout (text mock)

### Relations

```
┌ Relations matrix ───────────────────────────────────────────────────────────────┐
│            Military  Duty  Freedom  Bandits  Stalkers  Zealots  Mutants          │
│ Military      —      +40    −20      −80      +10      −100     −100            │
│ Duty         +40      —     −70      −80      +20      −100     −100            │
│ Bandits      −80     −80    −30       —       −40      −100     −100            │
│ cell detail: Military→Bandits −80 · wary < −20 · hostile < −60 · shelter truce ☐ │
│ [Symmetric edit ☑] [Show asymmetric only]                                        │
└──────────────────────────────────────────────────────────────────────────────────┘
```

### Tactics

```
┌ Faction: Military ── [Relations][Tactics][Psych][Population][Economy][Culture] ──┐
│ Template: Military (modified)                                                    │
│ Range bands: preferred 30–150 m · rifle max 200 m · DMR max 400 m                │
│ Methods: FlankAssault 1.0 · BoundingAdvance 0.9 · Siege 0.8 · Ambush 0.6 ·       │
│          Feint 0.5 · BreakContact 0.4                                            │
│ Patience: stalemate escalate after 180 s → flank → smoke → support → break       │
│ ROE: hail → warn → warning shot → fire · callout language: Russian               │
│ Smoke: crossings + break contact · Molotov: never · Light: NVG preferred         │
│ Attack tokens per target: 2 · Platoon ops ☑                                       │
└──────────────────────────────────────────────────────────────────────────────────┘
```

### Population & compare

```
┌ Population: Military ────────────────────────┬ Compare: Bandits ─────────────────┐
│ Inflow: Base_North 1 squad / 4 h             │ Inflow: map edge 1 squad / 2 h    │
│ Re-emerge: after 72 h · 5%/review ✓          │ Re-emerge: after 24 h · 15%/review│
│ Regional cap: 6 squads/region                │ Regional cap: 8                   │
│ Archetypes: rookie 20% avg 50% vet 30%       │ rookie 50% avg 40% vet 10%        │
│ [Run A-Life ×1000 for 100 h] → graphs        │                                   │
└──────────────────────────────────────────────┴───────────────────────────────────┘
```

## Validation

| Rule | Severity |
|---|---|
| Species global minimum inflow = 0 (species extinction possible) | Error |
| Faction re-emergence disabled (chance 0) | Warning (faction can be destroyed permanently) |
| Doctrine disables all methods of a compound | Error |
| Prey/predator list references unknown species | Error |
| Unknown HTN method names in doctrine | Error |
| Relations asymmetric without flag | Warning |
| Range band exceeds archetype weapon capabilities | Warning |
| Squad template roles impossible with weapon mix (MG role, no MG) | Warning |
| Legend count > species population cap | Warning |

## Workflows

**Designer: new faction**
1. Create from doctrine template; set relations row (symmetric edit).
2. Configure psych doctrine, population, economy, culture, archetype mix.
3. Run A-Life ×1000 for 100 h → population, territory, economy graphs.
4. Run arenas vs main rivals → win rate / casualty KPIs.

**Balance pass**
1. Compare two factions; adjust doctrine weights.
2. Run arenas; check KPI diff; commit.

**Modder: new species**
1. Create `SpeciesDef` + `EcologyDef` (diet, lairs, territory, schedule).
2. Validate references; run ecology simulation; cook mod.

## Live preview / debug integration

- A-Life map highlights faction/species selected in editor.
- Live method usage counters per faction (from trace) shown in Tactics tab.

## Hot reload

Doctrine/relations: applied on next replan/attitude evaluation. Population/economy: applied on next A-Life event. Species body changes: require respawn.

## CI hooks

- Nightly accelerated A-Life soak per faction set (population bands, no species extinction, active-faction count within band).
- Arena matrix (faction × faction) KPI diff on changes.
- Validation on cook.

## Integration

Cooked into faction tables consumed by HTN (doctrine), morale (psych), social, A-Life, economy, daily life, learning (counter-loadout limits).

## Open questions

- Per-base doctrine overrides (different commanders) — optional overrides proposed.

## See also

- [htn-domain-editor.md](htn-domain-editor.md)
- [activity-and-smart-object-editors.md](activity-and-smart-object-editors.md)
- [../debugging/alife-map.md](../debugging/alife-map.md)
