---
title: Domain — Break contact
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../squad-htn.md, ../doctrine.md]
related-adrs: [adr-0003]
---

# Domain — Break contact

## Intent

Orderly withdrawal from a losing or pointless fight: smoke, peel back with alternating suppression, rally, consolidate, report, decide what next. Distinct from individual **rout** (morale breakdown), which happens when squad morale itself breaks.

## World-state facts

| Fact | Source | Threshold / use |
|---|---|---|
| `Morale` (squad) | Morale model | < 0.3 selects; < 0.15 → individuals rout instead |
| `Casualties` | Engagement | ≥ doctrine.BreakPct |
| `ForceRatio` | Sensors | < 0.7 |
| `CounterSniperDefault` | Counter-sniper domain | selects |
| `RallyPoint` | Set during movement | required (else TQS) |
| `HaveSmoke` | Inventory | smoke first |
| `Pursued` | Hostile tracks following | → PursuitAmbush / Defend |
| `WoundedCount` | Members | carrying policy |
| `FanaticDoctrine` | Doctrine | disables domain |

## Decomposition

```
BreakContact
├─ SmokeWithdrawal   if HaveSmoke
│   → SmokeScreen(threat bearing, wind-aware) → PeelBack loop
├─ PeelBack          (default)
│   loop: element A Suppress(rapid, 3–5 s) while element B moves to next covered point (MinExposure); swap
│   until outside enemy viewshed || at RallyPoint
├─ ScatterAndRegroup if SquadSize ≤ 2 || no covered peel points
│   → each member individually to rally via own low-exposure path
then:
→ MoveTo(RallyPoint)
→ Consolidate: headcount, CasualtyCare, ammo redistribution, Callout/Radio report (episode + intel)
→ Decide: resume mission via other route | Hold | ReturnToBase | RequestSupport | PursuitAmbush (if Pursued)
```

## Doctrine variants

| Doctrine | Variant |
|---|---|
| Military | PeelBack with smoke; carry wounded; report by radio |
| Stalkers | SmokeWithdrawal or Scatter; leave heavy loot |
| Bandits | Early trigger; Scatter common; abandon wounded (Cruelty/Loyalty) |
| Zealots | Disabled |
| Creature pack | `Retreat`: flee to lair or regroup point; alpha howl; stalk later if hunger high |

## Jobs

| Job | Max | Claimant scoring | Lease |
|---|---|---|---|
| `Suppress(cover withdrawal)` | covering element | Ammo, weapon, position | 6 s |
| `Move(peel point)` | moving element | Element | 8 s |
| `SmokeScreen` | 1 | Has smoke, upwind | 6 s |
| `CarryWounded` | 1 per wounded | Strength, health, doctrine | 30 s |
| `CasualtyCare` | 1 | At rally | 8 s |

## TQS queries

| Query | Key tests (weight) |
|---|---|
| `FindPeelPoint` | Cover 1.0, away from threat 0.8, toward rally 0.6, InEnemyViewshed ≤ 0.3 (filter unless smoke) |
| `SmokeScreenPlacement` | Between threat and withdrawal route given wind |
| `SetRallyPoint` | Dead ground (filter), 100–300 m back |

## Hard rules

- At every moment ≥ 1 element covering while another moves (if squad ≥ 3).
- No withdrawal across enemy viewshed without smoke/cover.
- Wounded handling per doctrine (never silently dropped from records).

## Invariants and replan triggers

Triggers: pursuit detected (→ PursuitAmbush or Defend at rally), squad morale breaks (→ individual rout), route blocked, enemy disengages (→ Consolidate early).

## Failure handling

No covered peel points → smoke-only or Scatter. Rally compromised → secondary rally (TQS).

## Terrain notes

Forest: break contact easiest (short sightlines). Open: needs smoke or dead ground. Villages: buildings as successive peel points. Swamp: avoid water lanes.

## Example trace

```
t=0 Casualties 0.5 ≥ 0.5 (military) → BreakContact ; HaveSmoke → SmokeWithdrawal
t=3 smoke built ; A suppress, B peel 40 m ; t=11 swap
t=40 rally ; report "contact 2× with PKM at farm" ; Decide: RequestSupport
```

## Tests

- Property: covering-element invariant during peel back.
- Scenario: rally reached; report emitted; episode recorded.
- Zealot doctrine never selects BreakContact.

## KPIs

Casualties during withdrawal; time to rally; outcomes after rally.

## Hand-offs to other domains

| Situation | Next domain |
|---|---|
| Pursuers detected | `Ambush` (PursuitAmbush) or `Defend` at rally |
| Squad morale breaks | Individuals rout (psychology), squad dissolves |
| Support arrives | Root re-evaluates (`FixAndFlank` / `Defend`) |
| Enemy lost | `Search` only if doctrine and strength allow, else resume |

## See also

`counter-sniper.md`, `defend.md`, `../../../10-psychology/` (rout vs orderly retreat)
