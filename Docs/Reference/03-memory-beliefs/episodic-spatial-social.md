---
title: Episodic, spatial and social memory
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [memory-overview.md, ../09-alife-lod/records-and-persistence.md]
related-adrs: [adr-0008-discrete-event-alife]
---

# Episodic, spatial and social memory

## Purpose

Long-term memory that gives the world consequences: what happened (episodes), what places mean (spatial maps), and how agents feel about specific individuals and factions (social memory, including witnesses).

## Responsibilities / Non-goals

**Responsible:** episode recording and promotion, danger/cleared/viewshed/known-places maps, relations, witness facts, persistence across LOD and saves.

**Not responsible:** reputation pricing/dialogue (social interaction layer), morale formulas (`10-psychology/`) — they consume this memory.

## Concepts

### Episodic memory

Ring buffer per agent; significant episodes promoted to squad and faction summaries.

Episode types: `ShotAt, Hit, TeammateKilled, LeaderKilled, CorpseFound, Explosion, Robbed, Helped, Traded, BattleHeard, AnomalyHit, Captured, Released, Executed(witnessed), Betrayed, PsiControlled, StashStolen`.

Feeds: danger map, morale (recent losses), trauma, social memory (who did it), grudges and revenge goals, learning observations, barks/rumours.

### Spatial memory

| Map | Level | Grid | Use |
|---|---|---|---|
| Danger | Squad + faction (per species for creatures) | Coarse 8–16 m (faction), 2–4 m (squad local) | Nav costs, TQS avoid, HTN method choice (siege vs enter) |
| Searched / cleared | Squad | Cells + rooms | Search skips cleared; CQB room state; **invalidated by sounds** |
| Viewshed | Squad | 2–4 m | Negative evidence, sector coverage |
| Known places | Faction (+ agent visited) | POI list | A-Life goals (traders, camps, loot, safe routes) |

### Social memory

Sparse relations to individuals that matter. **Recognition gates identity:** applies only when the observer reaches Recognized (face, voice, outfit, scent for creatures). Masks/outfit changes act as disguise until speech or characteristic action.

Witnesses: acts are remembered by agents who perceived them; spread via squad comms then faction with delays; if nobody survived, nobody knows.

## Data

```cpp
// Sketch
struct FEpisode {
    uint16    Type;
    FVector3f Pos;
    uint32    Tick;
    uint32    Actor;           // believed identity or descriptor id
    uint32    Victim;
    uint8     Magnitude;       // 0..255
    uint8     Flags;           // Witnessed, Reported, Promoted
};

struct FRelation {
    uint32 Individual;         // e.g. player handle / record id
    int8   Attitude;           // -100..100
    uint16 Flags;              // KnownFace, Betrayed, SavedMyLife, TradedWith, KilledFriend, RobbedMe, FedMe
    uint8  Fear, Grudge, Trust;// 0..255 (creatures use Fear/Trust for taming)
    uint32 LastSeenTick;
};

struct FDangerCell { float Value; uint32 LastEventTick; };   // decays
struct FClearedCell { uint32 ClearedTick; uint32 InvalidatedTick; };
```

## Runtime

- Episodes written on events (perception, damage, social acts). Promotion rules: magnitude ≥ threshold → squad; reported → faction (delay per comms doc).
- Danger map: `Value += f(episode)`; decay `exp(-dt/τ)`; repeated incidents slow decay.
- Cleared map: set on room/area cleared; invalidated immediately by unexplained sounds in the cell; time decay → uncleared.
- Relations: updated from episodes by `RelationRules`; attitude decays toward faction baseline slowly; big events (betrayal, saved life) decay very slowly.
- Witness path: act → witnesses' episodes → callout/radio → squad → faction (delay) → rumours (distorted).

### Decay

| Thing | Faster when | Slower when |
|---|---|---|
| Danger | Nothing happened since | Repeated incidents |
| Cleared | Many approaches | Doors closed and watched |
| Social | Small events | Betrayal, saved my life |

## Interfaces

- In: episode events, recognition results, comms, A-Life events.
- Out: facts (`DangerAtMyPosition`, `DangerAtObjective`, `RoomCleared`, `HasGrudge(target)`), nav cost layers, TQS tests, morale inputs, A-Life goals, learning observations.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| `EpisodeRing` | count | 64 | 16–128 |
| `PromoteSquadMagnitude` | 0–255 | 64 | 16–200 |
| `DangerTau.Squad` | min | 30 | 5–120 |
| `DangerTau.Faction` | h | 12 | 1–72 |
| `ClearedTau` | min | 10 | 2–60 |
| `RelationDecayToBaseline` | days | 7 | 1–60 |

## Budgets

Episodes 32 B each; relations sparse (≤32 per agent); faction maps coarse ~1–3 MB total.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Ring full | Overwrite lowest-magnitude old entry |
| Unknown actor | Store descriptor; merge when identified |

## Debugging

Episode list per agent/squad/faction; danger/cleared overlays; relation inspector with event history; witness chain view.

## Tests & KPIs

- Scenario: witness killed before reporting → no faction knowledge.
- Scenario: two deaths at a door → danger at door high → next squad picks other entry/siege.
- Scenario: sound in cleared room → room marked uncleared.
- KPI: danger map hit-rate predicting future deaths; witness spread latency.

## Modding

`RelationRules`, episode magnitudes, decay taus; new episode types via data.

## Open questions

- Max faction episode history in long saves (rolling summarization policy).

## See also

[squad-knowledge-and-comms.md](squad-knowledge-and-comms.md) · [learning-and-adaptation.md](learning-and-adaptation.md) · `10-psychology/`
