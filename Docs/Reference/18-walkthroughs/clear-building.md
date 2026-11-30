---
title: "Walkthrough: ClearBuilding (farmhouse)"
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../02-perception/hearing-propagation.md
  - ../02-perception/vision-detection-stages.md
  - ../03-memory-beliefs/navmesh-particle-filter.md
  - ../04-decision/htn/squad-htn.md
  - ../05-squads-factions/job-board-and-claims.md
  - ../06-spatial-reasoning/tqs/tqs-overview.md
  - ../08-movement-animation/stances-cover-peek.md
  - ../08-movement-animation/traversal-and-doors.md
  - ../07-combat/aim-model.md
  - ../10-psychology/morale-model.md
---

# Walkthrough: `ClearBuilding` (farmhouse)

One tactic, end to end, through every AI system. Use it to check that the system docs fit together, and as the reference scenario for integration tests.

---

## 1. Scenario setup

**Location:** a two-storey farmhouse in an open field, part of a procedurally generated POI.

```
            UPPER FLOOR                         GROUND FLOOR
   ┌──────────┬──────────┐            ┌──────────┬──────────┬────────┐
   │   U1     │   U2     │            │ Kitchen  │ Hallway  │ Living │
   │ (window  │          │            │   K      │   H      │  LR    │
   │  north)  │          │            │      D2 (back door)  │        │
   └────┬─────┴────┬─────┘            └────┬─────┴────┬─────┴───┬────┘
        └─ landing ┘                       └── stairs ┘         D1 (front door, north)
```

**Player:** in U1. Fires one shot from the north window at a military patrol on the road 120 m away, wounding one soldier, then ducks.

**Squad "Patrol-7"** (military doctrine):

| Call sign | Archetype | Gear | Notes |
|---|---|---|---|
| Lead | Veteran | AK, 2 frags | Squad leader, radio |
| Point | Veteran | AK, 1 frag, 1 flashbang | CQB-capable |
| Second | Average | PKM | Wounded (arm, light) |
| Rear | Average | AK + scope | |

All times are relative to the player's shot (t = 0).

---

## 2. Phase 1 — Contact (t = 0 → 2 s)

### Stimuli (ECS → stimulus event system)
- `Gunshot` at the U1 window: Loudness1m ≈ 155 dB, RoomId = U1.
- `BulletImpact` on Second.
- Muzzle-flash light stimulus at the window.

### Propagation and reception ([hearing-propagation](../02-perception/hearing-propagation.md))
- Portal table: the sound leaves U1 through the north window (−6 dB), then straight-line attenuation outdoors.
- Arrival ≈ 120 / 343 ≈ **0.35 s**. Noise floor low (quiet patrol), high SNR for all four.

### Attention and reflexes ([attention-salience-reflexes](../02-perception/attention-salience-reflexes.md))

| Agent | Reflex (~0.15–0.25 s after arrival) |
|---|---|
| Second | **Hit** → startle override: flinch, stumble, crouch; pain sound event |
| Lead | Gunshot, unexplained → orienting: head and torso to the north-east, weapon up |
| Point | Same; its scan sector included the farmhouse (primed) |
| Rear | Rear sector, lower salience, still above orient threshold: head turns |

### Cognition and beliefs (t ≈ 0.6–1.2 s) ([vision-detection-stages](../02-perception/vision-detection-stages.md), [tracks](../03-memory-beliefs/tracks.md))
- **Point** had the window in its fovea at the muzzle flash: Glimpse → Noticed. Its track is a tight hypothesis cluster in U1.
- **Lead and Rear** have sound only: wedge toward the farmhouse, ±8° azimuth, 70–180 m.
- **Second** knows roughly where the shot came from (hit direction).
- t ≈ 1.2 s, Point calls out *"Contact! Farmhouse, upper window!"* — a sound event, fused with delay ([squad-knowledge-and-comms](../03-memory-beliefs/squad-knowledge-and-comms.md)).
- **Triangulation** in the squad picture: particles collapse to U1 0.7, U2 0.2, landing 0.1.

### Squad facts published
```
EnemyKnown=1 EnemyInBuilding=1 EnemyCountEstimate=1 (low conf)
MemberWounded=1 UnderFire=1 Outnumber=4.0
HaveGrenades=1 HaveFlashbang=1 DangerAtEntrances(B)=0
PlayerProfile: unknown
```

---

## 3. Phase 2 — Squad decision (t ≈ 1.5 s) ([squad-htn](../04-decision/htn/squad-htn.md))

A new threat and a wounded member trigger an immediate replan.

```
SquadRoot
├─ HandleEmergency   if MemberDown || GrenadeNear                     ✗
├─ Combat            if EnemyKnown                                    ✓
│   ├─ BreakContact  if Morale<0.3 || Casualties>=50%                 ✗
│   ├─ Ambush        if EnemyUnaware                                  ✗
│   ├─ Siege         if EnemyInBuilding && DangerAtEntrances>0.5      ✗
│   ├─ ClearBuilding if EnemyInBuilding && Outnumber>=2 && Small     ✓ 0.78
│   └─ HoldAndFight  (fallback)                                       0.41
```

Method trace: `Combat[4] → ClearBuilding` (domain: [clear-building](../04-decision/htn/domains/clear-building.md)).

```
ClearBuilding(B)
  Method "Standard" if HaveGrenades || HaveFlashbang
    → SplitElements(Entry={Point,Lead}, Support={Second}, Security={Rear})
    → SetupCordon(B)
    → SuppressThreatWindow(B)
    → ApproachBuilding(B, Entry)
    → SelectEntry(B)
    → StackUp(Entry, entry)
    → Breach(entry)
    → ClearRooms(B, from entry)
```

---

## 4. Phase 3 — Cordon and suppression (t ≈ 2 → 6 s)

### Jobs posted ([job-board-and-claims](../05-squads-factions/job-board-and-claims.md))

| Job | Max claimants | Claimed by | Why |
|---|---|---|---|
| `Overwatch(D2, west windows)` | 1 | Rear | Scoped rifle, Security element |
| `Suppress(U1 window, 6 s, ≤ 1 belt burst)` | 1 | Second | PKM, wounded arm, low mobility |
| `Move(Entry → approach point)` | 2 | Point, Lead | Entry element |
| `CasualtyCare(Second)` | 1 | **unclaimed** | Light wound; care utility < 0.3 under fire |

### TQS ([tqs-overview](../06-spatial-reasoning/tqs/tqs-overview.md), [query-catalogue](../06-spatial-reasoning/tqs/query-catalogue.md))
- **Rear `FindOverwatch(exits)`**: TerrainSamples + CoverPoints; `CoversFrom(U1 hypotheses)`, LOS to D2 and west windows (top 8 rays), 60–120 m, avoid skyline → low stone wall south-west.
- **Second `FindFiringPosition(U1 window)`**: roadside ditch (dead ground) with line of fire to the window.

### Second's fire ([aim-model](../07-combat/aim-model.md), [trigger-control](../07-combat/trigger-control.md))
- `SuppressiveFire`: no visible body points → aim at the window **area**, deliberate spread, bursts of 4–6.
- PKM recoil + arm wound → error floor ×1.5. Bullets hit frame and wall; the player hears cracks and impacts.

### Player reaction
- Player moves U1 → U2. Upstairs wooden footsteps are emitted, but the squad's noise floor is high (own PKM fire) and the source is behind walls 100+ m away → **nobody hears it**. Beliefs still say U1 0.7. That's fine.

---

## 5. Phase 4 — Approach (t ≈ 6 → 25 s)

```
MoveElement(Entry, FindApproachPoint, MinExposure)
WaitUntil(Entry.Arrived || UnderFire, 20 s)
```

- **TQS `FindApproachPoint`**, `DistinctSpaced(2, 3 m)`: south-west corner, blind to U1, close to D2. `PathExposure` from one bounded Dijkstra with MinExposure profile: ditch + hedge.

**Point's HFSM** ([hfsm-runtime](../04-decision/hfsm/hfsm-runtime.md)):
```
Root
└─ Combat                       (UpdateThreatFocus)
   └─ SquadJob                  (Role=Entry)
      └─ TacticalMove
         MoveToTacticalPoint(query=FindApproachPoint, Run, Crouch, MinExposure, CoverHighR)
         ScanSector(building north/west faces, POIs = windows)
```

**Movement** ([locomotion-and-avoidance](../08-movement-animation/locomotion-and-avoidance.md)): crouch-run, low ready, head scanning; footsteps on grass/mud (quiet) — the player at a south window could hear them (symmetric perception). Arrival blends into cover entry `CoverHighR` ([stances-cover-peek](../08-movement-animation/stances-cover-peek.md)).

---

## 6. Phase 5 — Entry selection and stack-up (t ≈ 25 → 32 s)

### TQS `SelectEntry(B)` (generator `PortalPoints`)

| Candidate | Exposure to U1/U2 | Distance | State | Danger memory | Score |
|---|---|---|---|---|---|
| **D2 back door** | Low | 6 m | Closed | 0 | **0.81** |
| D1 front door | High (under U1) | 25 m | Closed | 0 | 0.32 |
| West window | Medium, climb (traversal vulnerability) | 9 m | — | 0 | 0.44 |

### StackUp(Entry, D2)
- `StackPositions(D2)`, `DistinctSpaced(2, 0.8 m)`, hinge side. Point slot 1, Lead slot 2.
- Nav-link reservation on the D2 door link ([traversal-and-doors](../08-movement-animation/traversal-and-doors.md)).

### Perception at the door
- Squad quiet now → noise floor drops.
- Player walks in U2 toward the landing. Portal path U2 → landing → stairs → H → D2 (closed, −20 dB) → audible to Point (veteran).
- Percept: "footsteps (wood), inside, close-ish", confidence 0.6, **direction = through the door**.
- Particles reweight to rooms reachable beyond D2 ([navmesh-particle-filter](../03-memory-beliefs/navmesh-particle-filter.md)); U1 drops, landing/stairs rise. Point whispers "Movement inside".

---

## 7. Phase 6 — Breach (t ≈ 32 → 36 s)

```
Breach(entry)
├─ FlashbangEntry  if HaveFlashbang && RoomBeyondUnknown       ✓ 0.70
├─ GrenadeEntry    if EnemyBelievedInFirstRoom > 0.5           ✗ (0.15)
├─ QuietEntry      if EnemyUnaware                             ✗
└─ KickEntry       (fallback)
```

Job `ThrowFlashbang(D2 → H)`, max 1 → Point.

```
EnsureHands(Flashbang)    anim swap ≈0.8 s → HandsState=GrenadeArmed
OpenDoor(mode=Crack)      door opens 20 cm, door sound event
ThrowItem(target=H)
EnsureHands(Primary)      → WeaponReady
WaitUntil(FlashDetonated, 2 s)
```

- `Exit` guarantees hands restored ([hands-and-weapon-handling](../07-combat/hands-and-weapon-handling.md)). Lead holds the angle through the gap.
- Detonation: indoor `Explosion` + light. The player on the landing hears it via the stairwell. **The squad's noise floor spikes for ~2 s** — they can't hear the player either ([hearing-reception-masking](../02-perception/hearing-reception-masking.md)).

---

## 8. Phase 7 — Room clearing (t ≈ 36 → 60 s)

```
ClearRooms(B, frontier)
  Method "NextRoom" if UnclearedRoomsReachable
    → PickNextRoom → ClearRoom(room) → MarkCleared(room) → ClearRooms(...)
  Method "Stairs"   if NextIsStairs → ClearStairs
  Method "Done"     if NoUnclearedRooms → Search/Exit
```

### ClearRoom(H)
- Jobs `EnterRoom(H, First)` → Point, `EnterRoom(H, Second)` → Lead.
- Point: `SlicePie(door)` → enter, dominate deep corner → `ScanSector(H)` (POIs: stair base, K door, LR door) → callout.
- Negative evidence kills H's particles.
- Point hears a floor creak **from the stairwell portal** ([cqb-room-portal-graph](../06-spatial-reasoning/cqb-room-portal-graph.md)): landing 0.55, U2 0.25, U1 0.20.

### Stairs before K/LR
- `PickNextRoom`: K/LR close but low weight; stairs high weight + chokepoint value.
- Lead gets `HoldAngle(K + LR doors)`; Second gets `JoinEntry(H)` (suppression no longer needed).

```
ClearStairs
├─ GrenadeStairs if HaveGrenades && LandingWeight>0.4 && !TeammatesAbove   ✓
└─ CoveredClimb
```

`ThrowGrenade(landing)`, max 1: Point 0.74, Lead 0.31 (HoldAngle role penalty) → Point.
- `EnsureHands(Frag)` → TQS `GrenadeArc(landing)` (physics sweep along arc, ticket) → callout **"Frag out!"** (audible to the player) → throw → `EnsureHands(Primary)`.

---

## 9. Cross-section trace (t = 47.20 s)

```
[SQUAD]  plan: ClearBuilding > ClearRooms > ClearStairs > GrenadeStairs  step 1/3
         jobs: ThrowGrenade(landing) open → Point 0.74, Lead 0.31 (role penalty)
[BELIEF] track#3 (anon, hostile, conf 0.82): landing 0.55 | U2 0.25 | U1 0.20
         evidence: footsteps(wood) via stairwell portal @46.9 s, az 12° ±9°, heard by Point
[PERCEP] Point noise floor 34 dB (flash masking decayed); focus: stairs (0.8)
[HFSM]   Point: Root/Combat/SquadJob/ClearStairs/ThrowGrenade
         EnsureHands(Frag) RUNNING (swap 62%), HoldAngle(landing) RUNNING
[TQS]    GrenadeArc#118: 24 arcs → 6 pass ceiling sweep (ticket 9921), best: bank off wall
[MOVE]   Point Crouch, lean 0, weapon Swapping, CanFire=0 (Lead covers)
[AIM]    Lead: HoldAngle K door, error converged 0.9°, wander σ 0.8°
[COMMS]  Callout("Frag out!") 85 dB → reaches player via portal (−8 dB) ✓
```

See [trace-system](../14-tools/debugging/trace-system.md) for the record format.

---

## 10. Branches

### A — Player retreats into U1 and holds the doorway
- Grenade on the landing; player behind the U1 wall survives.
- Point slices up the stairs; negative evidence kills landing particles → U1 0.55, U2 0.45.
- Expected reappearance points: U1/U2 door frames. Point and Second hold them (pre-aimed).
- Player peeks the U1 frame; the lean exposes head (T ≈ 0.9). Identified in ~150 ms; first shot ~250–300 ms later. Fair: the player peeked a held angle.

### B — Player kills Point at the top of the stairs
- Episode `TeammateKilled(landing)`; danger map at stairs spikes; Morale −0.2.
```
Combat
├─ Siege          ✓ 0.81  (now valid: DangerAtEntrances 0.9)
├─ ClearBuilding  ✓ 0.44  (failed method, commitment lost)
```
- No second funnel: Lead and Second pull back covering stair base and D2; Rear keeps exterior windows; Lead radios `RequestSupport(Reinforce)`; grenade through an upper window from outside ([siege](../04-decision/htn/domains/siege.md)).
- Point's body and gear become a corpse record.

### C — Player jumped out of the U2 window during the flashbang
- Drop-down traversal noise masked by the flashbang. Rear's sector covered D2/west, not south-east.
- Rooms cleared one by one → total particle weight collapses → reinjection outside → `Search` ([search](../04-decision/htn/domains/search.md)).
- Search fails → track Stale, squad episode, danger map up, faction player profile: *"ambusher, uses buildings, escapes through windows"* ([learning-and-adaptation](../03-memory-beliefs/learning-and-adaptation.md)) → next time: Siege + cordon covering all windows.

---

## 11. Afterwards

| System | What persists |
|---|---|
| Episodic memory | Squad and faction: "farmhouse ambush", casualties, who ([episodic-spatial-social](../03-memory-beliefs/episodic-spatial-social.md)) |
| Danger map | Farmhouse and stairs raised for the faction |
| Player profile | Ambusher, building user, window escape |
| Social memory | Relation hit with the military if the player was Recognized |
| A-Life | Second needs healing → ReturnToBase/Heal; corpse records; reinforcements maybe dispatched |
| Cleared map | Rooms marked cleared, decaying, invalidated by any sound inside |

---

## 12. What this demonstrates

| Concern | Handled by |
|---|---|
| Which tactic | Squad HTN + doctrine + world-state facts |
| Who does what | Job board + claims + individual utility (one grenade, one suppressor, nobody treats a light wound under fire) |
| How | HFSM subtrees + verbs (hands, stance, doors, slicing, peeking) |
| Where | TQS (overwatch, approach, entry, stack, grenade arcs) |
| Knowledge | Portals, masking, muzzle flash → particles, negative evidence, triangulation |
| Fairness | Visibility-gated aim, held angles both ways, symmetric sound, audible callouts |
| Adaptation | Danger memory → Siege instead of funnel; player profile → different tactics next time |

---

## 13. Related tests

- Scenario `ClearBuilding_Farmhouse_Seeds64`: the plan reaches `ClearRooms` in ≥ 90 % of seeds when the player stays upstairs ([scenario-dsl](../15-testing-quality/scenario-dsl.md)).
- `KillZone_NoThirdEntry`: after two deaths at a portal, no third agent enters it (branch B).
- Invariant: exactly one claimant on `ThrowFlashbang` / `ThrowGrenade` jobs.
- Invariant: `EnsureHands` always restores `PrimaryReady` before `EnterRoom` (no entry with grenade in hand).
- Invariant: no aimed shot on a body point not visible in the shooter's VisPair.
- Truth guard: particle weights never use the player's true room (branch C must reach Search).
