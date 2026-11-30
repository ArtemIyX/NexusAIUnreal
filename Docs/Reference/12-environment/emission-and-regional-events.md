---
title: Emission and regional events
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 12-environment/hazard-framework.md
  - 09-alife-lod/economy-population-events.md
  - 01-core-runtime/reservations-and-leases.md
related-adrs:
  - adr-0008-discrete-event-alife
---

# Emission and regional events

## Purpose

Define how regional events — primarily the **emission (blowout)** and storms — are represented as strategic hazards with phases and countdowns, and how all AI tiers react (shelter seeking, shelter competition, creature instinct, aftermath).

## Responsibilities / Non-goals

**Responsibilities**: event phases, awareness (radio, instinct, sky), shelter POIs and reservations, utility escalation, A-Life integration, aftermath goals.

**Non-goals**: VFX/sky, psi damage simulation (gameplay), weather simulation.

## Concepts

```
PRE-WARNING (instinct, radio rumours, sky/sound changes)
   → WARNING (countdown known to aware agents)
   → IMMINENT (last minutes)
   → EMISSION (lethal outside shelter)
   → AFTERMATH (new anomalies, artifacts, corpses, frenzied creatures)
```

- **Shelter**: POI with `Shelter` flag and capacity (slots, reservations).
- **Truce rule**: faction doctrine decides if shelters are truce zones.

## Data

```cpp
// Sketch
struct FRegionalEvent {
    uint16 DefId;             // Emission, Storm, PsiStorm (mod)
    EEventPhase Phase;
    float  PhaseEndTime;
    TArray<uint16> Regions;   // affected world-graph regions
};

struct FShelterSlot { uint32 PoiId; uint16 SlotIdx; FReservation Res; };
```

## Runtime

### Awareness

| Source | Who |
|---|---|
| Instinct (early) | Creatures (species data), some veteran humans (trait) |
| Radio warning | Agents with radio; faction broadcasts |
| Sky/sound signatures | Everyone perceiving outdoors |
| Told (callouts, rumours) | Squad / camp members |

### Utility escalation

- `SeekShelter` option: starts in Needs bucket, climbs to **Emergency** as `EmissionCountdown` shrinks (bucket switch at threshold).
- Considerations: countdown vs travel time to nearest available shelter (ratio like TimeToEffect/TimeToEscape), shelter faction access, squad together.

### Shelter competition

- Shelters have capacity; squads reserve slots (reservation table, leases).
- Full shelter or hostile-held shelter → negotiate (escalation ladder), fight for it, or run to another.
- **Emergent fights over shelter**; truce zones by doctrine.

### Tiers

| Tier | Behaviour |
|---|---|
| Near | Full: run to shelter, fights at entrances, panic barks |
| Far | Squad routes to shelter, simplified |
| Very far | Discrete events: route ETA vs countdown → shelter or casualties (capped per event, configurable) |

### Creatures

- Instinct gives early warning → flee to lairs.
- Some species frenzied after emission (aftermath aggression modifier).

### Aftermath

- New anomalies/artifacts → opportunity goals (artifact hunts).
- Corpses → scavengers, loot.
- Survivors outside (psi) → trauma (morale).

### Storms

- Thunder masks gunshots (noise floor spikes), lightning reveals, rain effects (see [ambient-conditions.md](ambient-conditions.md)).
- Doctrine: skilled squads time attacks with thunder.

## Interfaces

- Facts: `EmissionPhase`, `EmissionCountdown`, `ShelterReserved`, `ShelterAvailable`.
- Events: `EmissionPhaseChanged`.
- A-Life: event records, routing, casualty resolution.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Warning duration | min | 5 | 2–15 |
| Emergency switch threshold | s | 120 | 30–300 |
| Max casualties per emission (very far) | % population | 10 | 0–50 |
| Shelter lease | s | duration+60 | — |

## Budgets

- Emission with 2 000 agents seeking shelter: worst-case perf scenario; A-Life events processed within budget (deferred if over, exact catch-up).

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No shelter reachable | Seek best partial cover (indoors, underground), accept casualties |
| Shelter overfilled request | Reservation denies; squad replans |

## Debugging

- A-Life map overlay: shelters with occupancy, routes, countdown; casualty log.

## Tests & KPIs

- All aware agents reach shelter or die; capacity never exceeded.
- Factions without shelter access compete or perish.
- KPIs: shelter fights per emission, casualties per emission.

## Modding

New regional events via `HazardDef` (Regional class) + phase table; e.g. psi storm with phantom stimuli effect.

## Open questions

- Should player get shelter access through reputation only, or can they force entry (fight)? Proposed: both.

## See also

- [hazard-framework.md](hazard-framework.md)
- [../09-alife-lod/economy-population-events.md](../09-alife-lod/economy-population-events.md)
