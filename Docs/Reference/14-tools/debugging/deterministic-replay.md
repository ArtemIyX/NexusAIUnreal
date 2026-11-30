---
title: Deterministic replay
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 01-core-runtime/determinism-and-rng.md
  - 01-core-runtime/snapshot-and-commands.md
  - 01-core-runtime/tickets.md
  - 14-tools/debugging/timeline-and-aitrace.md
related-adrs:
  - adr-0001-ports-and-async-tickets
---

# Deterministic replay

## Purpose

Re-run the AI thread offline from recorded inputs and get **identical decisions**, so that:
- programmers can put C++ breakpoints inside a decision that happened in a playtest;
- designers can evaluate tuning changes against real recorded situations (**counterfactual replay**);
- CI can prove the AI is deterministic (hash gate).

## Users

AI programmers, designers, CI.

## Concepts

The AI thread is treated as a pure function:

```
Decisions(t) = F( Snapshot(t), Stimuli(t), TicketResults(t), ALifeEvents(t), Seeds, CookedAssets )
```

All world access goes through ports; in replay the ports are swapped for **replay ports** that return recorded results in recorded order. Nothing else may influence the AI thread.

### Determinism requirements (enforced from day one)

| Requirement | How |
|---|---|
| Seeded RNG per agent/squad | `FAiRng(Seed ^ AgentId ^ Purpose)`; no global RNG |
| Stable iteration order | Snapshot rows sorted by entity id |
| Stable merges | Command buffers merged by agent id; ticket completions processed sorted by ticket id |
| No wall clock | Only simulation tick time |
| No external reads | Only ports and snapshot |
| Same binary | Build id stored in recording |
| Thread-count independence | Parallel phases write to per-agent memory only; merges ordered |

## Data

```cpp
// Sketch
struct FReplayFrame {
    uint32 Tick;
    FCompressedSnapshot Snapshot;                 // or delta vs keyframe
    TArray<FStimulusEvent> Stimuli;               // sorted (time, source id)
    TArray<FTicketResultRecord> TicketResults;    // sorted by ticket id
    TArray<FALifeEventRecord> ALifeEvents;
    uint64 ExpectedDecisionHash;
};

class FReplayPhysicsPort final : public IPhysicsQuery {
public:
    explicit FReplayPhysicsPort(FReplayReader& R) : Reader(R) {}
    FTicket SubmitRays(TConstArrayView<FRayReq> Reqs) override {
        const FTicket T = Tickets.Alloc(/*agent*/ Reqs[0].Agent);
        Reader.ExpectRequest(T, Reqs);           // validates same request as recorded
        return T;                                 // completion injected when frame's results arrive
    }
private:
    FReplayReader& Reader; FTicketPool& Tickets = GetTicketPool();
};

uint64 HashDecisions(const FAiTickOutput& Out) {   // commands + transitions + plan steps
    uint64 H = 1469598103934665603ull;
    for (const FCommand& C : Out.Commands) H = Fnv1a(H, &C, sizeof(C));
    for (const FTransitionRecord& Tr : Out.Transitions) H = Fnv1a(H, &Tr, sizeof(Tr));
    return H;
}
```

Recording cost target: ≤ 5 MB/min for 100 near agents (keyframes + deltas + ticket results), to validate in the perf milestone.

## Features

- **Record mode** (dev/playtest flag): writes ReplayInputs into the rolling recorder; included in F8 captures and anomaly captures.
- **Replay mode**: headless `AiReplay.exe <file> [--until-tick N] [--agent A]`.
- **Hash compare**: reports first divergent tick and the subsystem whose output differs (commands vs transitions vs plans).
- **Counterfactual replay**: `--assets <modified cook>`; produces a decision diff report.
- IDE integration: launch config with conditional breakpoint helpers (`AI_BREAK_IF(Tick==X && Agent==Y)`).

## UI layout (text mock)

```
$ AiReplay capture_1412.aitrace --until-tick 18342 --agent 17
[replay] build 0.7.4123 ✓ assets ✓ seed 0x51A2…
[replay] ticks 17742..18342  hash OK ×600
[replay] break: Tick 18342 Agent 17 (Combat/TakeCover selected)

Counterfactual report (UP_HumanCombat v12 → v13), 412 recorded fights:
  decisions changed: 37
   31 × ClearBuilding → Siege   (DangerAtEntrances weight)
    6 × ThrowGrenade earlier    (GrenadeArc tolerance)
  [open first case in viewer]
```

## Validation

| Check | Behaviour |
|---|---|
| Build id mismatch | Refuse to replay (viewer only) |
| Request mismatch (port receives a different request than recorded) | Stop with divergence report at that tick |
| Missing ticket result | Stop with "recording gap" at that tick |
| Hash mismatch | Report first divergent tick + subsystem |

## Workflows

**Debug a playtest bug**
1. Open `.aitrace` → "Open in replay debugger".
2. IDE starts replay with breakpoint at tick/agent.
3. Step through utility/HFSM code with exact inputs.

**Counterfactual tuning**
1. Designer selects a set of recordings (e.g. last week's playtests).
2. Cooks modified assets, runs counterfactual.
3. Reviews changed decisions sample; accepts or iterates.

**CI determinism gate**
1. Nightly soak produces recordings.
2. Replay with 1, 4 and 16 worker threads.
3. All tick hashes must match the recording.

## Integration

Trace system and `.aitrace`, ports (replay implementations for every port), CI, utility/HTN editors (counterfactual button).

## Tests

| Test | Expectation |
|---|---|
| Record → replay reference scenarios | 100% hash match |
| Thread count variation | Identical hashes |
| Injected nondeterminism (test build reading wall clock) | Detected at first tick |
| Counterfactual with unchanged assets | 0 decisions changed |

## Open questions

- Partial replay (single squad) without full snapshot — proposed later, needs dependency slicing.

## See also

- [timeline-and-aitrace.md](timeline-and-aitrace.md)
- [trace-system.md](trace-system.md)
- [../../15-testing-quality/sensitivity-and-regression.md](../../15-testing-quality/sensitivity-and-regression.md)
