---
title: Anomaly detectors
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 14-tools/debugging/trace-system.md
  - 14-tools/debugging/timeline-and-aitrace.md
  - 15-testing-quality/kpi-catalogue.md
related-adrs: []
---

# Anomaly detectors

## Purpose

Automatic runtime detection of AI misbehaviour in dev builds, playtests and CI soak runs. Each detector emits an `Anomaly` trace record and **auto-captures an `.aitrace`**, so rare bugs become reproducible files with zero manual effort. (Not to be confused with in-game anomalies — these detect *AI* anomalies.)

## Users

AI programmers, QA, CI, producers (playtest health reports).

## Features

### Detector catalogue

| Detector | Rule (default, tunable) | Typical cause |
|---|---|---|
| Oscillation | > 6 transitions between the same two states in 10 s | Missing cooldown / hysteresis |
| Utility flicker | > 4 option switches in 5 s with margins < 5% | Inertia too low, near-tie |
| Stuck | Move intent active, speed < 0.2 m/s for > 4 s, not arrived | Nav corridor, blocked link |
| Leaked reservation | Claim owned by dead agent or agent not in a holding state > 1 s | Missing release in Exit |
| Leaked ticket | Ticket pending > 2 s with no waiter, or double release | Verb bug |
| Orphan job | Job unclaimed > 10 s while ≥ 1 eligible member idle | Utility/eligibility bug |
| Plan thrash | > 6 replans/min per squad | Commitment rules |
| Ticket starvation | Ticket pending > its budget (e.g. 500 ms) | Overload, port issue |
| Budget breach | AI tick > budget for 10 consecutive ticks | Perf regression |
| Omniscience | Decision correlates with truth beyond beliefs (e.g. moves to true player position when belief weight there < 5%) | Truth leak |
| Fire without visibility | Aimed shot at a body point not visible within 150 ms | Aim/VisPair coupling bug |
| Friendly-fire lane violation | Shot through reserved friendly lane | Fire control bug |
| Duty coverage gap | Roster duty uncovered > 30 s outside combat | Daily-life allocator |
| Shelter overfill | Occupancy > capacity | Reservation bug |
| Visible promotion | Materialized agent visible to a player at spawn | Placement query |
| Tier inventory mismatch | Items differ across promotion/demotion | Record sync |
| Determinism | Replay hash mismatch | Ordering / RNG |

### Detector contract

```cpp
// Sketch
class IAnomalyDetector {
public:
    virtual FName Id() const = 0;
    virtual ETickRate Rate() const = 0;                 // per tick, 1 Hz, on event
    virtual void Observe(const FAnomalyCtx& Ctx) = 0;   // reads snapshot, pools, trace stream
    virtual void Report(TArray<FAnomalyHit>& Out) = 0;  // hits since last report
};

struct FAnomalyHit {
    FName   DetectorId;
    uint32  Tick;
    uint32  Owner;        // agent / squad / poi / global
    uint8   Severity;     // Info, Warning, Error
    FString Summary;      // "Combat.TakeCover⇄Engage ×7 in 10 s"
};
```

On hit: trace record `Anomaly`, rate-limited auto-capture (per detector per owner), counter incremented for KPIs.

## UI layout (text mock)

```
┌ AI Anomalies (session) ──────────────────── filter: [All ▾] [Errors only ☐] ──────┐
│ time      detector        owner          summary                         action  │
│ 12:04:11  Oscillation     Agent 33       Combat.TakeCover⇄Engage ×7 /10s [open]  │
│ 12:07:52  Orphan job      Squad 7        Heal(Agent 31) unclaimed 14 s   [open]  │
│ 12:09:03  Budget breach   AI thread      12.8 ms ×10 ticks               [open]  │
│ 12:11:40  Visible promo   Squad 22       seen by Player1 at spawn        [open]  │
├──────────────────────────────────────────────────────────────────────────────────┤
│ Counts: Oscillation 3 · Stuck 1 · Orphan 1 · Budget 1 · Truth 0 · FF lane 0      │
└──────────────────────────────────────────────────────────────────────────────────┘
```

`[open]` opens the auto-captured `.aitrace` at the hit tick in the timeline/viewer.

## Data it edits / reads

| Reads | Writes |
|---|---|
| Trace stream, snapshot, reservation/ticket pools, perf counters, A-Life log, replay hashes | `Anomaly` records, captures, counters (telemetry, CI reports) |

## Validation

- Every detector has **positive tests** (synthetic scenario that must trigger it) and **negative tests** (clean scenario that must not).
- Thresholds are data (per project config), reviewed with KPI owners.
- Auto-capture rate limit: max 1 capture per detector per owner per 60 s; max 20 captures per session.

## Workflows

**Playtest health**
1. Playtest session ends → anomaly summary uploaded with telemetry.
2. Producer dashboard shows counts per build; spikes trigger triage.

**CI soak gate**
1. Nightly soak (accelerated A-Life + arenas).
2. Counts per detector vs thresholds → fail build if exceeded; captures attached to the failed job.

**Developer loop**
1. Run scenario locally; anomaly panel pops a hit.
2. Open capture → fix → re-run scenario.

## Integration

Trace system, timeline/viewer, deterministic replay (captures include inputs), CI KPI reports ([../../15-testing-quality/kpi-catalogue.md](../../15-testing-quality/kpi-catalogue.md)), telemetry.

## Tests

| Test | Expectation |
|---|---|
| Positive scenarios | Each detector triggers on its synthetic case |
| Negative scenarios | No hits on clean reference scenarios |
| Overhead | All detectors ≤ 0.2 ms AI thread in dev builds |
| Capture limits | Never exceed per-session limits |

## Open questions

- Ship cheap detectors (stuck, budget breach) as telemetry-only counters in release? Proposed: yes, counters only, no captures.

## See also

- [trace-system.md](trace-system.md)
- [timeline-and-aitrace.md](timeline-and-aitrace.md)
- [deterministic-replay.md](deterministic-replay.md)
- [../../15-testing-quality/](../../15-testing-quality/)
