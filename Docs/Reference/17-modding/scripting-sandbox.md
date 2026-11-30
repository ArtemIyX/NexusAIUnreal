---
title: AI Scripting Sandbox
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 17-modding/modding-overview.md
  - 16-performance/caps-and-degradation.md
related-adrs: []
---

# AI Scripting Sandbox

## Purpose

Give advanced modders a way to add **new logic** where data composition is not enough, without compromising performance, determinism, fairness or security.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Narrow hook points with defined rates | Per-tick scripts in hot loops (perception, TQS inner loops, aim) |
| API restricted to belief/ports-facing read and command interfaces | Access to ground truth, file system, network |
| Time and memory limits, deterministic execution | Native plugins |

## Concepts

### Language

Lua or WASM — decided at implementation. Requirements: embeddable, sandboxable, deterministic (no wall clock, seeded RNG only), instruction counting / fuel for time limits.

### Hook points

| Hook | Rate | Returns | Example |
|---|---|---|---|
| `Consideration.Evaluate(ctx)` | Cached, re-evaluated ≤ 1 Hz per agent | float [0,1] | "Superstitious: avoid fighting at night near graves" |
| `Precondition.Evaluate(ctx)` (HTN/activity) | On plan/selection only | bool | "Only if faction leader alive" |
| `Ability.OnActivate/OnHit(ctx)` | Event | Commands | Balalaika aura, custom psi effect |
| `ALifeGoal.Score(ctx)` | Very-far events | float | Custom faction ambition |
| `WorldEvent.OnTrigger(ctx)` | Event | Commands | Custom emission variant |
| `Hazard.OnEnter/OnTick(ctx)` | Event / ≤ 2 Hz | Effects | Acid swamp variant |

Scripts **never** run in perception, TQS inner loops, aim, or the HFSM 60 Hz path.

### API surface

- Read: belief facts (blackboard keys), own agent snapshot fields, squad facts, faction intel summaries, time of day, weather.
- Write: emit commands (same command types as verbs), post jobs/events, apply status effects defined in data, write own script-owned blackboard keys.
- **No truth access**: same belief API boundary as brain code.
- RNG: seeded per agent/hook call (deterministic).

## Data

```lua
-- Sketch (Lua flavour)
function Evaluate(ctx)
  if ctx.time.isNight and ctx.fact("NearGraveyard") then
    return 0.2      -- superstitious: much less willing
  end
  return 1.0
end
```

Scripts declare in `mod.json`: hooks used, max memory, required facts.

## Runtime

- Each call runs with **fuel** (instruction budget) equivalent to ≤ 50 µs; exceeding → aborted, default value used, violation logged.
- Per-frame script budget ≤ 0.3 ms min-spec; scheduler defers non-urgent hooks when exceeded.
- Results cached with TTL per hook type.
- Script state per agent stored in a small sandbox heap (bounded).

## Interfaces

`IAIScriptHost` with `Call(HookId, Ctx) → Result`, budget accounting, violation telemetry.

## Parameters

| Parameter | Min-spec | Server |
|---|---|---|
| Per call budget | 50 µs | 50 µs |
| Per frame budget | 0.3 ms | 1 ms |
| Memory per mod | 16 MB | 32 MB |
| Violations before disabling a script | 100 / minute | same |

## Budgets

Counted inside AI thread budget headroom; never above caps.

## Failure modes & fallbacks

| Situation | Behaviour |
|---|---|
| Script error | Logged; hook returns declared default |
| Timeout | Aborted; default; counted |
| Repeated violations | Script disabled for session; player notified in mod log |
| Nondeterminism attempt (time APIs) | Not available in API |

## Debugging

Script calls appear in the trace (hook, duration, result); modkit shows per-script cost.

## Tests & KPIs

Fuzz with hostile scripts (infinite loops, memory bombs): limits always enforced. KPI: script budget violations.

## Modding

This document.

## Open questions

- Lua vs WASM final decision; debugger support for modders.

## See also

- [modding-overview.md](modding-overview.md), [validation-and-versioning.md](validation-and-versioning.md)
