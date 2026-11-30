---
title: Utility profile editor
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 04-decision/utility/utility-ai.md
  - 04-decision/utility/weight-fitting.md
  - 04-decision/utility/consideration-library.md
related-adrs:
  - adr-0004-dual-utility-selection
---

# Utility profile editor

## Purpose

Author and tune dual-utility profiles (ranked buckets → options → considerations), the shared consideration library, personality modifiers and **decision fixtures**, with live preview, automatic weight fitting, in-game debugging, hot reload and CI regression hooks.

## Users

| User | Use |
|---|---|
| Designers | Create options, shape curves, write fixtures, tune weights |
| AI programmers | Add inputs/considerations, verify integration, review margins |
| QA | Check fixture results and KPI diffs |
| Modders | Add options/considerations to existing buckets, override curves/weights |

## Features

- Bucket/option tree, enter conditions (hard constraints) separated from considerations (preferences).
- Curve editor with physical units, presets, LUT preview.
- Profile preview with sliders (inputs → ranking).
- Live markers from a PIE agent; freeze & tweak.
- Decision fixtures + log-space weight fitting solver + conflict report.
- Personality/archetype preview.
- "Why not X" for any option.
- Counterfactual replay button (run against recorded traces).

## Asset fields edited

### `UAIUtilityProfile`

| Field | Notes |
|---|---|
| `Buckets[]` | Name, rank, activation threshold |
| `SwitchMargin` | Global switch margin |
| `SelectMode` | Best / WeightedRandomTopN (N, within X%) |
| `BlackboardLayout` | Input source |

### Option

| Field | Notes |
|---|---|
| `Name`, `Intent` (text, required) | Intent = why the option exists |
| `Bucket` | Rank group |
| `Weight` + declared range | Range enforced by cook |
| `EnterCondition` | Condition VM expression (hard constraint) |
| `Considerations[]` | References to library or inline |
| `TargetGenerator` | None / HostileTracks / Teammates / Jobs / Items / Hazards |
| `TargetConsiderations[]` | Per-target considerations |
| `MinDuration`, `Cooldown`, `InertiaBonus` | Commitment rules |
| `HfsmState` | Child state this option maps to |

### Consideration (`UAIConsideration`)

| Field | Notes |
|---|---|
| `Input` | Blackboard key or expression |
| `InMin`, `InMax` | Physical units from key |
| `Curve` | Preset + params or spline; baked to 64-sample LUT |
| `Description` | One question it answers |

### Fixture (`UAIDecisionFixture`)

| Field | Notes |
|---|---|
| `Facts` | Input values (others default) |
| `Expect` | Ordering constraints (A > B > C) or "winner = X" |
| `MinMargin` | Required margin |
| `Personality` | Optional archetype |

## UI layout (text mock)

### Main editor

```
┌ Utility Profile: UP_HumanCombat ─────────────────────────────────────────────────────────┐
│ Buckets            │ Option: Reload                       │ Curve: MagFraction             │
│ ▾ Emergency (5)    │ Bucket Combat  Weight 0.80 [0.4–1.2] │ 1.0 ┤▇▇▇▇▆▅▄▂                 │
│   • EscapeHazard   │ 🔒 lock weight                        │     │        ▂▁               │
│ ▾ Combat (4)       │ Intent: "Reload when low and safe"   │ 0.0 ┼──────────────▁▁▁─        │
│   • TakeCover      │ Enter: HasSpareMag && HandsAvailable │     0    MagFraction   1.0      │
│   • Engage(track)  │ Considerations:                      │ live: x=0.12 → 0.998           │
│   • Reload    ◄    │  ① MagFraction  [0,1]   1−x³          │ Preset [Power ▾] exp 3         │
│   • Heal           │  ② Exposure     [0,1]   1−x           │ [Spline edit] [Reset]          │
│ ▾ SquadJob (3)     │  ③ ThreatClosing [0,6] m/s logistic⁻  │                                │
│ ▾ Needs (2)        │ MinDuration: anim  Cooldown 1 s      │                                │
│ ▾ Idle (1)         │ Inertia +15%   HFSM: Combat.Reload   │                                │
├────────────────────┴──────────────────────────────────────┴────────────────────────────────┤
│ Preview ▸ inputs: MagFraction [0.10] Exposure [0.80] ThreatClosing [4.0] HasSpareMag ☑ ... │
│ Ranking: EmergencySidearm 0.62 | TakeCover 0.58 | Reload 0.11 | Engage 0.09                │
│ Fixtures: 14/15 pass  ✗ LowAmmoSafe (Reload 0.31 < TakeCover 0.35, need +0.05)  [Fit]      │
└────────────────────────────────────────────────────────────────────────────────────────────┘
```

### Fitting solver panel

```
┌ Weight fitting ──────────────────────────────────────────────────────────────┐
│ Fixtures: 15 (14 pass)   Locked: TakeCover, Engage                           │
│ Objective: maximize min margin  ☐ least-squares                              │
│ Result: Reload 0.80 → 0.93, Heal 0.85 → 0.82   min margin 0.06 ✓             │
│ Conflicts: none                                                              │
│ [Apply] [Apply + run scenarios] [Discard]                                    │
└──────────────────────────────────────────────────────────────────────────────┘
```

### Live / freeze & tweak

```
┌ Live: Agent 17 (paused) ─────────────────────────────────────────────────────┐
│ TakeCover 0.71 | Engage 0.48 | DoJob 0.44 | Reload 0.12                      │
│ Drag curve/weight → re-evaluated on frozen inputs: TakeCover 0.64 | Engage .51│
│ [Save to asset] [Revert] [Make fixture from this moment]                     │
└──────────────────────────────────────────────────────────────────────────────┘
```

## Validation

| Rule | Severity |
|---|---|
| Weight outside declared range | Error |
| Bucket without fallback (constant) option | Error |
| Consideration input not in blackboard layout | Error |
| Inertia bonus < max per-tick score noise (oscillation rule) | Error |
| Fixture conflicts unsolvable | Error (conflicting fixtures listed) |
| Option without HFSM mapping | Error |
| Option without intent text | Warning |
| Same input used twice in an option (double counting) | Warning |
| More than 5 considerations in an option | Warning |
| Boolean-only considerations | Info ("move to enter condition?") |
| Option never wins in fixtures/scenarios (dead option) | Warning |
| Fixture passes with margin < MinMargin | Warning |

## Workflows

**Designer: new option**
1. Select bucket → `+ Option` → write intent.
2. Set enter condition (constraints only).
3. Add 2–5 considerations from library; shape curves from a sentence ("matters below 60%, urgent below 25%").
4. Write 3+ fixtures describing expected behaviour.
5. Run Fit (lock known-good weights) → apply.
6. "Run scenarios" → KPI diff panel → save.

**Designer: tune from the game**
1. PIE → select agent → open profile → live markers show inputs.
2. Pause → freeze & tweak → adjust → "Make fixture from this moment".
3. Save → hot reload.

**Modder**
1. Create profile override layer referencing base profile.
2. Add option to bucket or override curve/weight by id.
3. Add fixtures; Validate; cook mod.

## Live preview / debug integration

- Live markers and ranking from trace (Focused level for selected agent).
- "Why not X" opens the decision record breakdown.
- Score timeline (from inspector) linkable from the option.

## Hot reload

- Saving recooks the profile; running agents switch at next evaluation (no state loss — options mapped by id).
- Option removed while active → agent re-evaluates immediately; HFSM exits gracefully.

## CI hooks

- Fixtures run as golden tests on every cook.
- Changed profile → dependency-selected scenarios + arenas → KPI diff on the merge request.
- Nightly sensitivity sweeps over declared weight ranges (cliff report).
- Counterfactual replay on the recorded playtest set (report attached).

## Integration

Cooker (`FUtilityProfile`: LUTs, bytecode, sorted options, upper bounds), trace system, inspectors, replay tool.

## Open questions

- Fixture authoring from trace captures in the standalone viewer too (not only PIE) — proposed yes.

## See also

- [blackboard-layout-editor.md](blackboard-layout-editor.md)
- [../debugging/inspectors.md](../debugging/inspectors.md)
- [../debugging/deterministic-replay.md](../debugging/deterministic-replay.md)
