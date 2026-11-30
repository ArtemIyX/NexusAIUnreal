---
title: Timeline and .aitrace files
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 14-tools/debugging/trace-system.md
  - 14-tools/debugging/deterministic-replay.md
related-adrs: []
---

# Timeline and `.aitrace` files

## Purpose

Make AI behaviour **rewindable and shareable**: scrub the last 60 s in-game, or open a captured `.aitrace` file offline and see the same overlay and inspectors at any tick. `.aitrace` files turn "it happened once in a playtest" into a reproducible bug attached to a Jira ticket.

## Users

AI programmers, designers, QA (bug reports), modders, CI (anomaly captures).

## Features

- In-game **timeline bar**: pause, scrub, step ±1 tick, play at 0.25×–4×.
- Event markers: transitions, plan changes, job claims, deaths, anomalies, hazard events, tier changes.
- Per-agent **lanes**: HFSM state, utility option, morale state, ticket activity, perception stage per track.
- Overlay and inspectors draw from recorded data at tick t.
- **F8 capture**: writes `.aitrace` (records + snapshot keyframes + optional replay inputs) + screenshot + text note.
- **Standalone viewer**: same views on a top-down map + 3D from snapshot keyframes; works without the game.
- Search and filter: "all transitions of agent 17", "all MethodRejected for squad 7", "all anomalies".
- Export: selected interval to Visual Logger format (optional), CSV of chosen lanes.

## UI layout (text mock)

```
┌ Timeline ──────────────────────────────────────────────────────────────────────────┐
│ ◀◀  ◀  ▮▮  ▶  ▶▶   t = 18342  (−12.4 s)   speed 1×   [Live ⦿] [Capture F8]        │
│ markers: ■ transitions ■ plans ■ claims ■ deaths ■ anomalies ■ hazards ■ tiers      │
│ |-------■----|---■■-------|----■-----|------▲------|--------■----|                   │
│ Lanes                                                                              │
│  17 Second  state  ├Patrol──────┤Combat/TakeCover──┤SquadJob/Suppress──────────     │
│             option ├Idle────────┤TakeCover .71────┤DoJob .44──────────────────     │
│             morale ├Steady──────────────┤Shaken──────────────────────────────      │
│  Squad 7    plan   ├Move───────┤ClearBuilding/Approach──┤StackUp┤Breach┤          │
└────────────────────────────────────────────────────────────────────────────────────┘

┌ AI Trace Viewer — capture_2026-11-25_1412.aitrace ─────────────────────────────────┐
│ Build 0.7.4123 ✓   Assets hash ✓   Seed 0x51A2…   Duration 60 s   Agents 84         │
│ [Map] [3D] [Search: type=MethodRejected owner=squad:7 ]                             │
│ Results (12): t=18301 Siege rejected · t=18340 Siege rejected · ...                 │
│ Note: "Squad walked into funnel at stairs"  Screenshot ▸                            │
│ [Open in replay debugger] [Export CSV] [Export VisLog]                              │
└─────────────────────────────────────────────────────────────────────────────────────┘
```

## Data: `.aitrace` format

```
FileHeader
  magic      'AITR'
  version    uint16
  buildId    uint64              // exact binary for replay
  assetsHash uint64              // cooked AI assets
  worldSeed  uint64
  startTick  uint32, endTick uint32
  flags      HasReplayInputs | Compressed | AnomalyCapture

Section table (offset, size, type)
  NameTables          cooked debug names: states, options, methods, verbs, keys, queries
  SnapshotKeyframes   every 1 s: compressed positions/orientation/stance/health per agent
  SnapshotDeltas      per tick deltas (optional, for smooth playback)
  TraceRecords        raw ring contents merged, ordered by (tick, owner, seq)
  TickHashes          per-tick decision hash (determinism check)
  ReplayInputs        optional: snapshots, stimuli, ticket results, A-Life events, seeds
  Attachments         screenshot (PNG), note (UTF-8), anomaly id, Jira key
```

```cpp
// Sketch
struct FAiTraceSection { uint32 Type; uint64 Offset; uint64 Size; uint32 Codec; };
struct FAiTraceHeader {
    uint32 Magic = 'AITR'; uint16 Version; uint16 Flags;
    uint64 BuildId, AssetsHash, WorldSeed;
    uint32 StartTick, EndTick, NumSections;
};
```

Compression: zstd per section; target ≤ 50 MB for 60 s with 100 near agents at Summary level + focused selection.

## Validation

| Check | Behaviour |
|---|---|
| Build id differs | Viewing allowed; replay disabled with warning |
| Assets hash differs | Names may be wrong → warning; replay disabled |
| Missing NameTables | Numeric ids shown |
| Corrupted section | Section skipped, others shown |
| Gap markers in records (ring overflow) | Timeline shows hatched gap |

## Workflows

**QA bug report**
1. Notice odd behaviour → press F8 → type note.
2. File appears in captures folder; attach to Jira (or auto-upload in playtests).

**Programmer triage**
1. Open file in viewer → jump to latest marker before the note time.
2. Inspect decision; follow provenance links.
3. If code-level detail needed → "Open in replay debugger" ([deterministic-replay.md](deterministic-replay.md)).

**Designer review**
1. Scrub a fight; compare option lanes across squad members.
2. Export CSV of utility scores for a tuning discussion.

## Integration

- Source: trace system recorder, anomaly detectors (auto-captures).
- Consumers: overlay/inspectors (in-game scrub), viewer, replay, CI (attach captures to failed soak runs).

## Tests

| Test | Expectation |
|---|---|
| Write/read round trip | All sections decode identically |
| Scrub determinism | Drawing at tick t equals live drawing at tick t |
| Size | ≤ target for reference scenario |
| Corruption fuzz | Viewer never crashes on mutated files |

## Open questions

- Retention for auto-captures in long playtests (proposed: last 20, ≤ 50 MB each).
- Upload channel for external playtests (privacy review needed).

## See also

- [trace-system.md](trace-system.md)
- [deterministic-replay.md](deterministic-replay.md)
- [anomaly-detectors.md](anomaly-detectors.md)
