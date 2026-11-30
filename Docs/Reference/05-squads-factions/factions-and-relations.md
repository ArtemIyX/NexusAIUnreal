---
title: Factions and relations
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../03-memory-beliefs/episodic-spatial-social.md
  - ../09-alife-lod/world-graph.md
related-adrs: []
---

# Factions and relations

## Purpose

Define who is friend, neutral, wary or enemy — for humans, creatures and the player — in a way
the AI can use for **attitude, targeting, ROE and A-Life goals**. Only the parts AI needs are
covered here; social interaction content (dialogue, trade UI) lives outside the AI layer.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Faction relation matrix (base) | Dialogue, quest text |
| Per-squad attitudes and temporary modifiers (truces) | Economy pricing details |
| Reputation inputs to attitude (faction + personal + descriptor) | Witness spreading mechanics (memory docs) |
| Doctrine data per faction (combat style, surrender rules) | |
| Species relations for creatures (prey/threat/rival/ignore) | |
| Population inflow rules (region can fall, faction can't vanish globally) | |

## Concepts

| Term | Meaning |
|---|---|
| Relation matrix | `Relation[A][B] ∈ [−100..100]` base between factions |
| Attitude | Computed per encounter: Friendly / Neutral / **Wary** / Hostile |
| Wary | Weapons low but ready, keep distance, warning shouts |
| Temporary modifier | "They shot near us", "common enemy → truce", decays |
| Reputation | Player standing per faction (score + flags), personal relations, descriptor reputation |
| Doctrine | Faction data: tactics weights, ROE, surrender acceptance, prisoner handling, fanaticism |
| Species relation | `EcologyDef`: prey, threat, rival, ignore |

## Data

```cpp
// Sketch
struct FFactionDef {
    FName Id;
    TMap<FName, int8> BaseRelations;
    FDoctrineRef Doctrine;            // HTN method weights, ROE, surrender, rally ability
    FPopulationFlow Inflow;           // entry points, recruitment rate, global minimum
};

struct FAttitudeInputs {
    int8  FactionRelation;            // their faction → believed faction of other
    int8  PersonalRelation;           // if individual identified
    int8  DescriptorReputation;       // if unidentified but matches a descriptor
    float TemporaryModifiers;
};
```

Attitude:

```
Score = FactionRelation + PersonalRelation + DescriptorReputation + TemporaryModifiers
Hostile ≤ −50 < Wary ≤ −10 < Neutral < 30 ≤ Friendly   (thresholds per doctrine)
```

## Runtime

- Attitude is computed from **beliefs about identity** (track `FactionGuess`, recognized
  individual, descriptor). Misidentification (disguise, framing) is possible by design.
- Hostile → combat; Neutral/Wary → escalation ladder (handled by squad `Standoff` domain);
  Friendly → ignore/greet.
- **Truces:** common enemy nearby adds a temporary positive modifier between hostile factions.
- **Shelter truces:** doctrine decides whether emission shelters are truce zones.
- **Creatures:** each species lists prey/threat/rival per other species and humans; regional
  boldness ("humans are prey here") from species-regional memory.

### Reputation effects on AI (what AI consumes)

| Reputation fact | AI effect |
|---|---|
| Faction score | Attitude baseline |
| Flag `KillsPrisoners` | Enemies of that faction stop surrendering (morale) |
| Flag `RobsTravellers` | Higher tension in encounters |
| Grudge (faction/individual) | Fear → anger, revenge goals, bounty hunts in A-Life |
| Fear of player (kill count) | Pre-contact morale drop |

### Population flow (decided)

Inflow is continuous; everyone kills each other; **regions can fall**. **Factions can be destroyed
globally and may re-emerge through events**; creature species keep a global minimum inflow. Entity budgets
throttle inflow technically. See [economy-population-events](../09-alife-lod/economy-population-events.md) and
[ADR-0013](../00-overview/decisions/adr-0013-faction-destruction-and-reemergence.md).

> The full faction and reputation system (hierarchy, multi-axis reputation, faction strategy brains with leaders
> and councils, membership and ranks, diplomacy, intel) is documented in the separate doc set
> `ClaudeNotes/factions`. This page covers only what the AI layer consumes from it.

## Interfaces

| Direction | Data |
|---|---|
| In | Identity beliefs, reputation store, faction intel, episodes |
| Out | Attitude per track, ROE flags, doctrine parameters to HTN/utility/morale |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Hostile threshold | −50 | −100..0 |
| Wary threshold | −10 | −50..10 |
| Friendly threshold | 30 | 0..100 |
| Temporary modifier decay | 10 min | 1–60 min |
| Inflow per faction (while active) | 1 squad / 2 h | data |

## Budgets

Attitude evaluation is cached per (observer faction, track identity) and refreshed on identity
change: negligible.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Unknown faction id (mod) | Treated as Neutral, cook warning |
| Contradicting identity cues | Lower-confidence identity → Wary |

## Debugging

Relation matrix view, attitude explanation per track (which term dominated), reputation flags.

## Tests & KPIs

- Disguise: outfit faction guess changes attitude; close inspection breaks it.
- Destroyed faction: AI stops treating it as an active relation source; archived grudges still drive individual
  memories; re-emerged faction restores relations from the archive with modifiers.
- KPI: false-hostile rate (fired without warning on neutral) = 0 except designed cases.

## Modding

Factions, relations, doctrine, inflow rules, species relations are data with layered merge.

## Open questions

- Dynamic diplomacy between factions (alliances changing over weeks) — scope for later.

## See also

- [Squads and elements](squads-and-elements.md)
- [Platoon coordination](platoon-coordination.md)
- [Memory: episodic, spatial, social](../03-memory-beliefs/episodic-spatial-social.md)
