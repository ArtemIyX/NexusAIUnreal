---
title: Editor live debug
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 14-tools/debugging/trace-system.md
  - 04-decision/hfsm/statetree-authoring.md
  - 14-tools/cooker-and-binary-formats.md
related-adrs:
  - adr-0002-statetree-editor-custom-runtime
---

# Editor live debug

## Purpose

Connect running agents (PIE, a standalone dev build, or a dedicated server via debug channel) back to their **authoring assets**, so designers see behaviour where they author it: active StateTree path, HTN method trace, live curve markers on utility profiles, TQS results in the viewport, scenes in the camp editor. Also supports hot reload of cooked assets into the running game.

## Users

Designers (main), AI programmers.

## Features

| Asset editor | Live view |
|---|---|
| StateTree (HFSM) | Active path highlighted, recent transitions fading, task status per node (Running/Succeeded/Failed/Waiting ticket) |
| HTN domain | Current method trace and step; rejected methods with explain values |
| Utility profile | Live markers on curves, ranking panel, freeze & tweak |
| TQS query | Last executions drawn in viewport, candidate scores |
| Activity / smart object | Scene participants, roles, phase |
| Blackboard layout | Live values for selected agent |
| Doctrine / faction | Live method usage counters per faction |

- **Agent picker** synchronized with in-game selection (both directions).
- **Breakpoints-lite**: pause game when agent enters state X, selects option Y, plans method Z, or a condition becomes true.
- **Hot reload**: saving an asset recooks it and swaps the program in the running AI.

### Mapping cooked → editor

The cooker emits **debug tables**: `cooked index → editor GUID + asset path`. Trace records carry cooked indices; the editor resolves them through the table. If the asset hash differs from the running cook, live debug shows "stale cook".

```cpp
// Sketch
struct FDebugTableEntry { uint32 CookedIndex; FGuid EditorId; uint32 AssetPathId; uint32 NameId; };
struct FDebugTable { uint64 AssetHash; TArray<FDebugTableEntry> Entries; };
```

### Hot reload rules

1. Recook asset → new program blob with same IDs where GUIDs match.
2. On the AI thread at a safe point (between ticks): for each agent running the program:
   - Call `Exit` on all active verbs (releases reservations, tickets, hands).
   - Remap active path by GUID; if a state no longer exists → restart at nearest surviving ancestor (or root).
   - Re-enter.
3. Log remaps and restarts in the trace.

## UI layout (text mock)

```
StateTree editor: ST_HumanCombat          [Debug: Agent 17 "Second" ▾] [⏸ on enter ☐]
  Root
  └ Combat ●                     ← active (green)
     ├ TakeCover                 (exited 0.8 s ago, fading)
     ├ Engage
     └ SquadJob ●
        └ Suppress ●   tasks: SuppressiveFire ▶ RUNNING 3.2 s · ScanSector ▶ RUNNING
                        transitions: OnEvent(Damaged) p9 · OnFailed → Combat

HTN editor: HTN_HumanSquad   [Debug: Squad 7 ▾]
  Combat ▸ ClearBuilding ● (step 6/8: Breach)
           Siege ✗ DangerAtEntrances (0.10) > 0.5

Breakpoints ┌───────────────────────────────────────────────┐
            │ ☑ Agent 17 enters Combat/Retreat             │
            │ ☐ Any agent selects ThrowBack                │
            │ ☑ Squad 7 plans Siege                         │
            └───────────────────────────────────────────────┘
```

## Data it edits / reads

| Reads | Edits |
|---|---|
| Trace stream (Focused for selection), debug tables, live blackboard values | Assets through normal editing; hot reload into running AI |

## Validation

| Check | Behaviour |
|---|---|
| Debug table hash ≠ running cook | "Stale cook — recook to debug" |
| Hot reload changes blackboard layout hash | Refused (requires restart) |
| Hot reload while verbs hold resources | Exit called first; leak detector must stay clean |

## Workflows

**Live-tune a combat tree**
1. PIE → select agent → inspector "Open StateTree".
2. Watch active path; set breakpoint on unexpected transition.
3. When paused, inspect blackboard live values and condition explain.
4. Edit transition condition, save → hot reload → resume.

**Debug a squad plan**
1. Select squad in overlay → HTN editor shows method trace.
2. Click rejected method → condition explain with values.

## Integration

Trace system, cooker debug tables, PIE/remote debug channel, inspectors (open asset buttons), leak detectors (anomaly-detectors).

## Tests

| Test | Expectation |
|---|---|
| Highlight correctness | Active path in editor equals runtime path for scripted scenario |
| Hot reload property test | Random edits + reloads → no leaked reservations/tickets, no crash |
| Breakpoint latency | Pause within 1 tick of condition |
| Stale cook detection | Always detected when hashes differ |

## Open questions

- Remote live debug for dedicated servers over WAN — security review; dev only.

## See also

- [trace-system.md](trace-system.md)
- [inspectors.md](inspectors.md)
- [../editors/htn-domain-editor.md](../editors/htn-domain-editor.md)
- [../editors/utility-profile-editor.md](../editors/utility-profile-editor.md)
