---
title: Hands and weapon handling
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../04-decision/hfsm/verbs.md
  - ../08-movement-animation/intents-and-body-channels.md
  - ../04-decision/utility/utility-ai.md
related-adrs: []
---

# Hands and weapon handling

## Purpose

Fix the Tarkov-style failures "reloads/heals in the open" and "rushes with a grenade in hand".
The body has **one hands channel** that every behaviour must arbitrate, plus a **safety window**
model for reloading and healing. Weapon readiness, malfunctions and tactical devices also live here.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Hands state machine and requirements per state/verb | Animation content |
| `EnsureHands` auto-insertion | Inventory data model |
| Reload/heal safety window considerations | |
| Malfunctions, sidearm switch, tactical devices | |

## Concepts

### Hands states

`PrimaryReady`, `PrimaryReloading`, `Sidearm`, `GrenadeArmed`, `Medical`, `Swapping`, `Lowered`,
`Prop` (guitar, cigarette — daily life), `Empty`.

| Behaviour | Required hands |
|---|---|
| Push / Assault / Engage | `PrimaryReady` or `Sidearm` |
| ThrowGrenade | `GrenadeArmed` |
| Heal | `Medical` |
| Activity loop | `Prop` |

Entering a state whose requirement isn't met **automatically inserts** `EnsureHands(required)`
(real ECS/animation swap time). Verb `Exit` **always restores hands** (interrupted grenade:
throw if cooked & safe, else re-pin and stow).

### Weapon readiness (animation-driven)

`Slung → Lowered → LowReady → HighReady → ADS`; sprint drops to `Lowered`. Aim cannot converge
until snapshot `WeaponReady` for the mode; `CanFire` false during reload, traversal, sprint,
stumble, interaction.

### Safety window (utility considerations)

| Consideration | Source |
|---|---|
| `ExposedToKnownThreats` | Reverse visibility from VisPairs + TQS cover mask |
| `ThreatClosing` | Track velocity toward me |
| `EnemyVulnerableWindow` | Heard enemy reload/heal |
| `SquadCoverAvailable` | Someone claimed "Cover me" |
| `MagFraction`, `BleedingRate`, `HealthPct` | Snapshot |

Resulting behaviour:

- **Tactical reload** (mag not empty): only in a lull (not exposed, no threat closing).
- **Emergency reload** (empty): cover first; if threat close & closing → **sidearm**.
- **Heal:** stop serious bleeding fast; full heal only unexposed; else request squad job
  **"Cover me"** (one member suppresses, then heal).
- **Grenade:** needs confident hypothesis + safe arc + hands; always back to primary before a push.

## Data

```cpp
// Sketch
enum class EHands : uint8 { PrimaryReady, PrimaryReloading, Sidearm, GrenadeArmed, Medical, Swapping, Lowered, Prop, Empty };

struct FHandsRequirement { uint16 StateOrVerbId; uint16 AllowedMask; };  // cooked table
```

## Runtime

- Hands are a **resource** in the HFSM runtime: enter checks the requirement; missing → insert
  `EnsureHands` sub-step; wait on snapshot flag.
- **Malfunctions:** jam → `ClearMalfunction` verb (time by skill) or sidearm if threat close;
  bark "Jammed!" (audible).
- **Tactical devices:** flashlight/laser on in dark CQB (reveals position: vision symmetric); off
  when sneaking or in stand-off; doctrine light discipline.
- **Fatigue from ADS hold:** error floor rises → AI lowers weapon between engagements (visible tell).

## Interfaces

| Direction | Data |
|---|---|
| In | Snapshot hands/weapon states, inventory, cover facts |
| Out | Hands commands (swap, reload, use item), barks |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Tactical reload min mag fraction | 0.35 | 0.1–0.6 |
| Sidearm switch threat distance | 10 m | 5–20 |
| Heal "safe" exposure threshold | 0.2 | 0–0.5 |
| ADS fatigue onset | 6 s | 3–15 |

## Budgets

Negligible; considerations read cached facts.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Swap interrupted | Exit restores previous safe state |
| No sidearm, empty, threat close | Melee / flee (utility) |

## Debugging

Hands timeline per agent; requirement violations (must be zero); reload/heal decisions with
safety-window values.

## Tests & KPIs

- Property: no Push/Assault entered while hands ≠ Primary/Sidearm ready.
- Scenario: emergency reload with threat at 6 m → sidearm.
- KPI: reloads/heals while exposed to known threats (target near zero).

## Modding

Requirements table and thresholds are data; new hands states need code.

## Open questions

- Melee weapons (knife) as a hands state for stealth kills and grab escapes.

## See also

- [Trigger control](trigger-control.md) · [Verbs](../04-decision/hfsm/verbs.md)
