---
title: Memory and beliefs — overview
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../00-overview/principles.md, ../02-perception/perception-overview.md, ../01-core-runtime/blackboard-layout.md]
related-adrs: [adr-0007-navmesh-particle-beliefs]
---

# Memory and beliefs — overview

## Purpose

Defines how an agent knows things. Perception is the **only** system that reads ground truth; it writes **beliefs**. Every decision layer (utility, HFSM, squad HTN, TQS, aim, A-Life) reads beliefs only. This folder describes the memory layers, their lifetimes, owners, budgets and how they flow between individual, squad and faction.

## Responsibilities / Non-goals

**Responsible for**
- Representing what agents believe about entities (tracks), hazards (hazard tracks), events (episodes), places (spatial maps) and people (social memory).
- Explicit uncertainty, ageing and forgetting.
- Sharing knowledge through communication (lossy, delayed) with provenance.
- Deriving compact **facts** for decision layers.
- Persisting memory across LOD tiers and save games.
- Learning player tendencies (see [learning-and-adaptation.md](learning-and-adaptation.md)).

**Not responsible for**
- Sensing (see `02-perception/`).
- Deciding (see `04-decision/`).
- Reputation scoring rules (social layer consumes social memory; out of core AI scope).

## Concepts

### Core principles

1. **Brain acts on beliefs, never truth.** Enforced by module boundaries ([truth-leak-guards.md](truth-leak-guards.md)).
2. **Uncertainty is explicit.** Not "player at X", but "probably in these places, with these weights".
3. **Beliefs age.** Confidence decays; positions spread at plausible speeds.
4. **Beliefs can be wrong.** Decoys, flanking and stealth depend on it.
5. **Bounded.** Fixed capacities per agent and per tier; compression on demotion.
6. **Shared by communication, not telepathy.** Callouts and radio with delay, range and loss of detail.

### Memory layers

| Layer | Holds | Lifetime | Owner | Doc |
|---|---|---|---|---|
| Sensory buffer | Delayed raw percepts | 0.1–1 s | Agent | `02-perception/` |
| Working memory: entity tracks | Threats, allies, neutrals, unknown contacts | Seconds–minutes | Agent (+ squad picture) | [tracks.md](tracks.md) |
| Working memory: hazard tracks | Grenades, fire, gas, anomalies | Seconds–minutes | Agent | `12-environment/` |
| Episodic memory | Notable events | Minutes–days | Agent → squad → faction | [episodic-spatial-social.md](episodic-spatial-social.md) |
| Spatial memory | Danger, cleared, viewshed, known places | Minutes–permanent | Squad / faction | [episodic-spatial-social.md](episodic-spatial-social.md) |
| Social memory | Relations to individuals and factions | Long-term, saved | Agent + faction | [episodic-spatial-social.md](episodic-spatial-social.md) |
| Squad picture | Fused tracks from members' reports | While squad exists | Squad | [squad-knowledge-and-comms.md](squad-knowledge-and-comms.md) |
| Faction intel | Coarse regions, rumours, player profile | Long-term | Faction | [squad-knowledge-and-comms.md](squad-knowledge-and-comms.md) |
| Player profile (learning) | Tendencies with confidence | Fight / days / weeks | Squad / individual / faction | [learning-and-adaptation.md](learning-and-adaptation.md) |

### Data flow

```
Perception (truth access) ──percepts──► Data association ──► Tracks (entity / hazard)
                                                                │
                           Particle filter (predict / update / negative evidence)
                                                                │
          Callouts / radio (lossy, delayed, provenance) ◄───────┤──────► Squad picture ──► Faction intel
                                                                │
                              Episodes / spatial maps / social memory / learning observations
                                                                │
                                                     Derived facts (cached per tick)
                                                                │
                         Utility · HFSM conditions · Squad sensors · TQS contexts · Aim
```

## Data

Each near agent owns a fixed-size **memory block** in the AI-owned SoA pools (keyed by generation-safe entity handle; see `01-core-runtime/`):

| Pool | Capacity (near) | Capacity (far) |
|---|---|---|
| Entity tracks | 16 | 4 (Gaussian only) |
| Particles | 256 (≤ 64 per track) | 0 |
| Hazard tracks | 8 | 2 |
| Episodes (ring) | 64 | 16 |
| Relations (sparse) | 32 | 32 |

Squads own: squad picture tracks (16), particle pool (512), viewshed grid, danger and cleared maps (local high-res), fight-scope learning profile.

Factions own: intel summaries, danger maps (coarse), known places, faction learning profiles, rumours.

## Runtime

| Process | Rate | Thread |
|---|---|---|
| Percept intake → association → track update | 30 Hz (with perception) | AI thread |
| Track ageing, state transitions | 30 Hz | AI thread |
| Particle predict | 2–5 Hz | Workers (batched) |
| Particle update (evidence, negative evidence) | On evidence / viewshed refresh | Workers |
| Squad picture fusion | On callout arrival | AI thread |
| Derived facts | Per tick, cached, only dirty agents | AI thread |
| Episodic promotion to squad/faction | Event-driven | AI thread |
| Faction intel integration | Event-driven, delayed | AI thread (very-far budget) |

## Interfaces

**Inputs:** percepts (sound, vision, smell, damage, callouts, special senses), evidence events (corpse found, stash empty), squad viewshed, faction reports.

**Outputs:** facts on blackboard (cooked offsets), `ThreatHypotheses` TQS context, squad world-state facts, A-Life knowledge updates, learning observations, trace records.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| `MaxTracksNear` | count | 16 | 8–32 |
| `ParticlesPerTrackMax` | count | 64 | 8–128 |
| `TrackRecentTimeout` | s | 2 | 1–5 |
| `TrackLostTimeout` | s | 20 | 10–60 |
| `EpisodeRingSize` | count | 64 | 16–128 |
| `FactionReportDelay` | s | 60 | 10–600 |

Per-component parameters live in each sub-document.

## Budgets

- Memory per agent: near ~12–14 KB, far ~2–3 KB, very far a few hundred bytes.
- AI thread: beliefs ≤ 0.5 ms avg / 0.9 ms peak at 100 near (see `16-performance/`).
- Workers: particle batches ≤ 0.2 ms core-time avg.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Track pool full | Evict lowest `importance`; write episodic note if it mattered |
| Particle pool exhausted | Fall back to Gaussian for lowest-importance tracks |
| Particle weights collapse | Reinject wide (see filter doc) |
| Stale entity handle | Unbind body from track; keep belief |
| Callout lost (masked, out of range) | Recipients keep stale info — intended |

## Debugging

- Belief vs truth "ghost" overlay.
- Particles coloured by weight, modes, expected reappearance points.
- Track timeline with provenance chain.
- Danger / cleared / viewshed overlays.
- Per-agent "what do I believe" inspector.

## Tests & KPIs

- Property: no decision-layer module links to truth APIs (build check).
- Scenario: lost target → hypothesis search finds target in ≥ X% when reachable.
- KPI: belief error distance vs time since seen; search success rate; omniscience-detector hits (target 0).

## Modding

Capacities, decay rates and motion priors are data (`MemoryProfile`, `TargetMotionModel`, `CommProfile`). Mod scripts only read the belief API.

## Open questions

- Should creatures use the same particle filter or a cheaper scent-driven variant?
- Save-game size cap for faction episodes over very long playthroughs.

## See also

[tracks.md](tracks.md) · [navmesh-particle-filter.md](navmesh-particle-filter.md) · [data-association.md](data-association.md) · [squad-knowledge-and-comms.md](squad-knowledge-and-comms.md) · [episodic-spatial-social.md](episodic-spatial-social.md) · [derived-facts.md](derived-facts.md) · [truth-leak-guards.md](truth-leak-guards.md) · [learning-and-adaptation.md](learning-and-adaptation.md)
