---
title: AI inspectors
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 14-tools/debugging/trace-system.md
  - 14-tools/debugging/in-game-overlay.md
  - 01-core-runtime/condition-vm.md
related-adrs: []
---

# AI inspectors

## Purpose

ImGui panels (in-game, dev builds and modkit) that show the internal state and **reasons** of an agent, squad, query or subsystem. The overlay shows *what*, inspectors show *why*. Every "why did he do that?" question must be answerable from an inspector without attaching a debugger.

## Users

AI programmers, designers, QA, modders.

## Features

| Inspector | Contents |
|---|---|
| **Agent** | HFSM active path + task statuses, blackboard values, tracks and hazard tracks, utility summary, verb memory state, pending tickets with age, hands/stance/weapon readiness, morale/stress, needs, current activity, LOD tier |
| **Utility** | Full decision record (buckets, options, scores, weights, inertia, considerations raw→normalized→curve), enter-condition failures, **score timeline**, "Why not X", freeze & tweak |
| **Squad** | Plan + current step, method trace, rejected methods with explain, job board (jobs, claimants, leases), elements/roles, squad world state, tactical picture (fire superiority, range band, force ratio, stalemate timer) |
| **TQS** | Recent queries: generators, candidate counts per stage, top candidates with per-test scores, filter reasons, rays used, latency in ticks |
| **Perception** | Hearing: received dB, noise floor, SNR, salience, attention gain, band fired. Vision: VisPairs (stage, accumulator, gain breakdown, points tested, ages). Smell: concentration, wind |
| **Memory** | Track timeline, provenance chain, episodes, relations, learning profile tendencies with confidence |
| **Aim** | Per-shot error breakdown (acquisition, floor, tracking, stress, recoil residual, range estimate), chosen point + visibility age, lead/holdover |
| **Morale** | Morale timeline with annotated events, state transitions, contagion graph, compliance decisions |
| **Activity** | Scene, role, phase, needs satisfaction, interrupt layer history |
| **Performance** | ms per system, rays used vs budget, TQS queue depth, overload steps, per-tier counts |

### "Why not X" algorithm

1. Find option X in the last decision record.
2. If enter condition failed → show failed condition with explain values.
3. Else show its final score, the winner's score, margin, and the **limiting consideration** (lowest curve output) plus inertia contribution of the current option.
4. Offer "what would make X win": smallest single input change (search over inputs ±range) — informative only.

## UI layout (text mock)

```
┌ Agent 17 "Second" [NEAR] [Military · Average] ─────────── [pin] [capture] [x] ┐
│ HFSM  Root/Combat/SquadJob/Suppress                                            │
│       tasks: SuppressiveFire RUNNING (3.2 s) · ScanSector RUNNING              │
│ Utility t=18342  bucket Combat (Emergency best .04 < .20)                      │
│   TakeCover   0.71 ███████▏ +15% inertia                                       │
│      Exposure  .82 → .90   Health .55 → .62   Suppression .40 → .55            │
│   DoJob(Supp) 0.44 ████▍  limiting: MySafety .25                               │
│   Engage(T3)  0.48 ████▊                                                       │
│   Heal        ✗ enter: HasMeds = false                                         │
│ Beliefs  T#3 hostile conf .82 · modes: landing .55 | U2 .25 | U1 .20          │
│ Tickets  TQS#118 ready · Path#4410 pending 2 ticks                             │
│ Body     Crouch · Hands PrimaryReady · CanFire 1 · Lean 0                      │
│ Morale   Shaken .42  (−.15 teammate wounded, 12 s)  Stress .63                 │
│ [Why not ▾] [Freeze & tweak] [Open StateTree] [Open profile] [Timeline]        │
└────────────────────────────────────────────────────────────────────────────────┘

┌ Squad Patrol-7 ─────────────────────────────────────────────────────────────────┐
│ Plan  ClearBuilding > ClearRooms > ClearStairs > GrenadeStairs   step 1/3       │
│ Trace Combat[4] → ClearBuilding[Standard]                                       │
│ Rejected  Siege: DangerAtEntrances (0.1) > 0.5 ✗                                 │
│ Jobs  ThrowGrenade(landing) → Point 0.74 (lease 3.1 s)  HoldAngle(K) → Lead     │
│ Picture  FireSup +0.2 · Range Short · Force 4.0 · Stalemate 0:42                 │
└─────────────────────────────────────────────────────────────────────────────────┘
```

## Data it edits / reads

| Reads | From |
|---|---|
| Decision records, explain values, tickets, claims | Trace system (Focused level for selection) |
| Positions, body state | Snapshot |
| Names | Cooked debug tables |

Edits: only via **Freeze & tweak** (utility weights/curves, TQS weights) which are forwarded to editor assets in PIE and hot-reloaded.

## Validation

- Inspector requests Focused trace level for its owner automatically; shows "warming up" until a full record exists.
- Values from recordings are tagged "recorded".
- Mismatch of debug table hash → "stale names" banner.

## Workflows

**Answer "why didn't he heal?"**
1. Click agent → Agent inspector → Utility → "Why not Heal".
2. Result: `enter: HasMeds = false` or limiting consideration with margin.

**Find a squad bug**
1. Squad inspector → rejected method → explain values.
2. "Open in HTN editor" jumps to the method.

**Bug report**
1. "Capture" → `.aitrace` with focus on this owner + note.

## Integration

Trace system, overlay (selection), timeline (scrub), editors (open asset at element), replay (open capture in debugger).

## Tests

| Test | Expectation |
|---|---|
| Decision record completeness | Every option in a profile appears in record (scored or rejected with reason) |
| Why-not correctness | Synthetic fixtures with known limiting factor → reported correctly |
| Freeze & tweak | Re-evaluation equals cooked runtime result for same inputs |
| Cost | Inspector open on 4 agents ≤ 0.2 ms AI thread extra |

## Open questions

- Standalone inspector for dedicated servers: use `.aitrace` viewer with live socket (proposed).

## See also

- [trace-system.md](trace-system.md)
- [in-game-overlay.md](in-game-overlay.md)
- [editor-live-debug.md](editor-live-debug.md)
