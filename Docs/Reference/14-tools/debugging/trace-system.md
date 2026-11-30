---
title: Trace system
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 01-core-runtime/threading-and-frame-timeline.md
  - 01-core-runtime/condition-vm.md
related-adrs:
  - adr-0001-ports-and-async-tickets
---

# Trace system

## Purpose

The single source of debug truth for the AI. Every system writes compact binary **trace records** (decisions with reasons) into ring buffers; every debug view (overlay, inspectors, timeline, editor live debug, `.aitrace` files, Visual Logger bridge) reads the same records.

## Responsibilities / Non-goals

**Responsibilities**: record format, levels, per-agent/squad ring buffers, collector, `AI_TRACE` macro, explain mode hooks, name tables, shipping strip.

**Non-goals**: rendering of views (see other docs), general engine logging.

## Concepts

```
AI thread                          Debug collector (dev)               Views
Perception ─┐                                                     ┌─► In-game overlay
Utility    ─┤   per-agent ring     ┌─ live: selected agents ──────┼─► ImGui inspectors
HFSM       ─┼─► buffers (binary) ─►│                              ├─► Editor live highlight
HTN        ─┤                      ├─ recorder: last 60 s ────────┼─► .aitrace → timeline viewer
TQS/Jobs   ─┤                      └─ anomaly auto-capture        └─► Visual Logger bridge (optional)
Ports      ─┘
```

### Trace levels

| Level | Who | What |
|---|---|---|
| Off | — | Shipping |
| Summary | All agents | State changes, plan changes, job claims, anomalies |
| Focused | Selected agents/squad | + utility tables, condition explain, tickets, commands |
| Full | One agent or recording | + all TQS candidates, rays, perception samples |

## Data

```cpp
// Sketch
enum class ETrace : uint8 {
    Perception, BeliefUpdate, UtilityScore, Consideration, Transition, VerbStatus,
    TicketSubmit, TicketDone, PlanBuilt, MethodRejected, JobPosted, JobClaim,
    Reservation, TqsCandidate, CommandEmitted, HazardTrack, MoraleEvent, Anomaly
};

struct FTraceHeader {
    uint32 Tick;      // AI tick
    uint32 Owner;     // agent / squad id
    ETrace Type;
    uint8  Level;
    uint16 Size;      // payload bytes
};

#if AI_TRACE_ENABLED
  #define AI_TRACE(Ctx, Lvl, Type, ...) \
      if ((Ctx).Trace.Wants(ETraceLevel::Lvl)) (Ctx).Trace.Write(ETrace::Type, __VA_ARGS__)
#else
  #define AI_TRACE(...) ((void)0)
#endif

class FTraceRing {                    // single writer (AI thread or owning worker)
public:
    explicit FTraceRing(uint32 Bytes);
    template<class... A> void Write(ETrace T, const A&... Args);  // header + POD payload
    uint32 CopyNewSince(uint64 Cursor, TArray<uint8>& Out) const; // collector, lock-free read
private:
    TArray<uint8> Data; std::atomic<uint64> Head;
};
```

- Payloads are POD; strings are **name IDs** resolved through cooked debug tables (state names, option names, method names, verb names).
- Explain mode of the condition VM emits leaf values (`Outnumber (1.2) >= 1.5 ✗`) only at Focused+.

## Runtime

1. Writers check `Wants(level)` (bit test) — near-zero cost when not focused.
2. Collector thread copies new bytes from rings of selected owners (live) or all (recording) at 10–30 Hz.
3. Recorder keeps a rolling 60 s window in memory; dump on hotkey (F8), anomaly, or crash (dev).
4. Shipping: compiled out; optional tiny crash buffer (last ~50 decisions of agents near player).

## Interfaces

- Writer API: `AI_TRACE` macro, `FTraceCtx::Wants`.
- Reader API: `ITraceSource` (live or file) → decoded records for views.
- Determinism hash per tick (written as a record) for replay validation.

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Ring per agent (Summary) | 8 KB | 4–32 KB |
| Ring per focused agent | 256 KB | 64 KB–1 MB |
| Recorder window | 60 s | 10–300 s |
| Collector rate | 20 Hz | 5–60 Hz |

## Budgets

- Dev: ≤ 0.3 ms avg AI thread, ≤ 0.6 ms peak.
- Memory dev: 64–128 MB rings + recorder.
- Shipping: 0.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Ring overflow | Oldest overwritten; gap marker record |
| Collector too slow | Drops live frames (recording unaffected) |
| Unknown name ID (mod) | Show numeric id + asset path from mod debug table |

## Debugging

The trace system debugs itself with counters: bytes/s per type, dropped frames, ring utilization.

## Tests & KPIs

- Round-trip encode/decode property tests for every record type.
- Determinism: same replay → identical tick hashes.
- Perf gate: Summary level ≤ 0.3 ms with 100 near agents.

## Modding

Mod assets carry debug name tables; modkit builds enable overlay/inspectors with `-aidebug`.

## Open questions

- Use Unreal Insights trace channels as transport instead of own rings? Proposed: own rings, plus an Insights exporter.

## See also

- [in-game-overlay.md](in-game-overlay.md), [inspectors.md](inspectors.md), [timeline-and-aitrace.md](timeline-and-aitrace.md), [deterministic-replay.md](deterministic-replay.md)
