---
title: Verb catalogue
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [verbs.md]
related-adrs: [adr-0002]
---

# Verb catalogue

## Purpose

The designed set of verbs: parameters, what each waits on, resources held, and failure reasons. The authoritative list is generated from the registry into `reference/verbs.md`; this document is the design intent.

Legend — **Res**: holds reservations; **Hands**: needs/changes hands state; **Tk**: uses tickets; **Far**: has a far-tier implementation.

## Responsibilities / Non-goals

Catalogue only; contract in `verbs.md`.

## Concepts

Verbs are grouped by domain. Each row: name — purpose — key params — waits on — flags — failure reasons.

## Data

### Movement and body

| Verb | Purpose | Key params | Waits on | Flags | Fails when |
|---|---|---|---|---|---|
| `MoveToTacticalPoint` | TQS → reserve → path → move | Query, gait, stance, cost profile, arrive pose, accept radius | TQS ticket, path ticket, `Arrived` | Res, Tk, Far | No point, no path, stuck, blocked |
| `MoveToPosition` | Move to a blackboard point | Target, gait, stance, cost profile | Path ticket, `Arrived` | Tk, Far | No path, stuck |
| `MoveToSlot` | Go to reserved activity slot with arrive pose | Slot | Path, `Arrived` | Res, Tk | Slot invalid |
| `FollowEntity` | Follow / keep formation slot | Entity, offset, gait | `Arrived` (continuous) | Far | Target lost |
| `TravelCorridor` | Far-tier coarse movement | Route | Time | Far only | — |
| `EnsureStance` | Reach stance (clearance checked) | Stance | `StanceReached` | — | Clearance blocked |
| `EnsureHands` | Ready weapon / item | Hands state | `HandsState` | Hands | No such item |
| `SetLean` | Lean left/right | Side, amount | Anim flag | — | — |
| `Traverse` | Explicit nav link (door/window/vault) | Link | `InTraversal` end | Res | Requirements unmet |
| `OpenDoor` | Normal / crack / slow+peek / kick | Door, mode | Door state | Res | Locked |
| `Stop` | Stop movement | — | Speed ≈ 0 | — | — |

### Perception and attention

| Verb | Purpose | Params | Flags |
|---|---|---|---|
| `ScanSector` | Head/weapon scan with POI dwell | Sector, POI source, dwell | — |
| `LookAt` | Fixed look intent | Target | — |
| `HoldAngle` | Face + ADS + pre-converged aim at point | Point / expected reappearance | — |
| `Observe` | Patient observation (binocular gain), negative evidence | Area, duration | Far |
| `Listen` | Listening halt (raises hearing attention) | Duration | — |
| `ProbeAnomaly` | Throw bolt, watch reaction, classify | Hazard track | Hands |

### Combat

| Verb | Purpose | Params | Waits on | Flags | Fails when |
|---|---|---|---|---|---|
| `AimAt` | Drive aim controller on target/point | Target, mode (low/high/ADS/hip) | `WeaponReady` | Hands | Target lost |
| `FireBurst` | Trigger control for aimed fire | Burst policy | `CanFire` | Hands | Not visible / lane blocked |
| `SuppressArea` | Suppressive fire at hypothesis area | Area, duration, ammo budget | `CanFire` | Hands | Ammo budget exhausted |
| `Peek` | Expose → acquire → act → return, with variation | Target, side policy | Anim + perception | Res (cover) | Cover lost |
| `Reload` | Tactical/emergency reload | Type | Anim events | Hands | No mag |
| `SwapWeapon` | Primary ↔ sidearm | Slot | `HandsState` | Hands | — |
| `ThrowItem` | Grenade/smoke/molotov/flash with TQS arc | Item, target, arc query | TQS + anim + projectile | Hands, Tk | No safe arc |
| `ClearMalfunction` | Clear jam | — | Anim | Hands | — |
| `Melee` | Melee attack (humans: butt-stroke, knife) | Target | Anim window | Hands | Out of range |
| `ShootAndMove` | Burst then relocate | Burst, relocation query | Sub-phases | Res, Tk | — |
| `EngageFar` | Far-tier sampled shots | Target | Time | Far only | — |

### Squad, communication, social

| Verb | Purpose | Params |
|---|---|---|
| `Callout` | Emit callout sound event with content | Type (Contact, Grenade, FragOut, Clear, CoverMe...), loudness |
| `ClaimJob` / `ReleaseJob` | Explicit job handling | Job id |
| `Rally` | Leader rally (callout + presence) | Radius |
| `IssueCommand` | Voice command to others ("Drop it!") | Command, addressee |
| `HandleCaptive` | Order captive (kneel, follow) | Captive, command |
| `Surrender` / `PlayDead` | Breakdown outcomes | — |
| `Escort` | Escort prisoner to POI | Prisoner, destination |
| `Rescue` | Shoot/stagger attacker off grabbed teammate | Teammate, attacker |

### Hazards

| Verb | Purpose | Params | Flags |
|---|---|---|---|
| `EscapeHazard` | TQS `HazardEscape` → urgent move, dive at end | Hazard track | Tk (top priority) |
| `DiveProne` | Root-motion dive + prone | Direction | — |
| `ThrowBack` | Pick up and throw grenade back | Hazard track | Hands |
| `ExitFire` / `ExitGas` | Step out of area, upwind for gas | Hazard | — |
| `SeekShelter` | Reserve shelter slot and travel | Shelter POI | Res, Tk, Far |
| `UseConsumable` | Meds, anti-rad, stims, vodka | Item | Hands |

### Daily life

| Verb | Purpose | Params |
|---|---|---|
| `AttachProp` / `DetachProp` | Attach item/prop to hand or slot | Prop |
| `PlayLoop` | Looping activity animation with idle variations | Anim set, variation policy |
| `PlayGesture` | One-shot gesture/emote | Gesture |
| `Chat` | Ambient conversation exchange (barks) | Topic source |
| `UseSmartObject` | Change smart object state (light fire, cook) | Object, interaction |
| `WaitSceneEvent` | Sync with scene clock | Event id |
| `Harvest` | Harvest parts from corpse (inventory transfer) | Corpse |
| `Loot` | Loot body/container | Target |
| `Trade` | Execute trade with NPC/trader | Partner, deal |
| `Sleep` | Sleep in slot; wake on salience | Slot |

### Creatures

| Verb | Purpose | Params | Flags |
|---|---|---|---|
| `Stalk` | Low-exposure approach (downwind, outside view) | Target, query | Tk |
| `Circle` | Hold an encircle slot, move around target | Slot | Res |
| `Lunge` | Attack with windup tell, warp to predicted pos | AttackDef, target | Res (attack token) |
| `Bite` / `Claw` | Short melee attack | AttackDef | — |
| `Charge` | Committed straight charge | AttackDef | Res (token) |
| `Grab` | Grab state machine with victim | GrabDef | Res |
| `EscapeGrab` | Victim struggle | — | — |
| `FollowScent` | Cast-and-surge / trail following | Scent track | — |
| `Sniff` | Sample scent (idle/investigate) | — | — |
| `Howl` | Pack call (sound event) | Call type | — |
| `Display` | Threat display (growl, pawing) | Duration | — |
| `Flee` | TQS flee query + run | Threat | Tk, Far |
| `Eat` | Consume corpse/bait | Target | Res |
| `Climb` / `FlyTo` / `Burrow` / `Phase` | Locomotion-specific moves | Target | Tk |
| `PsiAttack` / `ControlTarget` / `InjectPhantom` | Psi abilities | PsiAbilityDef, target | — |
| `ThrowObject` | Poltergeist physics throw | Object, target | — |

### Utility / misc

| Verb | Purpose |
|---|---|
| `Wait` | Wait duration or event |
| `SetBlackboard` | Write a key (cooked offset) |
| `PostJob` | Post a job to the squad/POI board |
| `RunScriptEffect` | Mod script hook with budget |

## Runtime

All verbs follow `verbs.md`. Far-capable verbs have a coarse implementation selected by the far program.

## Interfaces

Generated reference: `reference/verbs.md` (names, param layouts, flags, registry hash).

## Parameters

Per-verb parameters documented in the generated reference.

## Budgets

Verb tick ≤ 2 µs; tickets carry heavy work.

## Failure modes & fallbacks

Each verb lists failure reasons; HFSM `OnFailed` transitions and utility cooldowns handle them.

## Debugging

Verb failure-rate dashboard by reason; per-verb trace filters.

## Tests & KPIs

Each verb: success test, each failure reason test, interrupt-at-each-phase test (mock ports).

## Modding

Mods compose these; `RunScriptEffect` for custom effects.

## Open questions

- Split `ThrowItem` into per-item verbs for clarity of params (current: one verb, item-driven).

## See also

`verbs.md`, `hfsm-runtime.md`, `../../08-movement-animation/`, `../../07-combat/`
