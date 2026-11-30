---
title: Interrupts and resume
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../02-perception/attention-salience-reflexes.md, activities-and-smart-objects.md]
related-adrs: []
---

# Interrupts and resume

## Purpose

Activities react to the world **gracefully and in layers**: a glance at a distant shot, a pause at a strange
sound, readying weapons when danger grows, full combat only when needed — and resuming afterwards.

## Responsibilities / Non-goals

**Responsibilities**: interrupt profile per activity, layer selection, prop handling, slot lease, resume rules,
sleep/wake behaviour.

**Non-goals**: combat behaviour after layer 4.

## Concepts

| Layer | Trigger (examples) | Behaviour | Activity |
|---|---|---|---|
| **0 Ignore** | Below notice, habituated sounds | Nothing | Continues |
| **1 Glance** | Distant shot (relaxed), someone walking by | Head-look (additive), maybe a comment | Continues |
| **2 Pause & watch** | Closer unexplained sound, stranger approaching at low tension | Stop loop, keep prop, watch, "Did you hear that?" | Paused, resume if nothing |
| **3 Ready** | Near gunshot, rising tension, squadmate alarm | **Put prop down** (time), weapon ready, stand up, maybe investigate job | Suspended, **slot leased** |
| **4 Combat** | Attacked, hostile confirmed | Full combat | Abandoned, slot released after timeout |

## Data

```cpp
// Sketch
struct FInterruptProfile {
    float Thresholds[4];        // salience×threat needed for layers 1..4
    float Sensitivity;          // duty > leisure; sleep special
    bool  bResumable;
    float LeaseSeconds;
    float PropDropTime;         // guitar → weapon ready
    bool  bSleep;               // eyes closed, hearing threshold ↑, startle + grogginess
};
```

## Runtime

```
Layer = f(salience, threat classification, arousal, activity sensitivity, personality, culture)
```
- Duty profiles escalate faster; leisure slower; drunk agents slower and sloppier.
- **Prop costs time**: guitarist needs ~1–2 s to ready weapon → real ambush window.
- **Sleep**: no vision; higher hearing threshold; high-salience → startled wake → **grogginess** (perception
  and aim penalties for several seconds).
- **Resume**: when arousal decays and nothing happened, interrupted activity gets **inertia bonus**; agents
  return, pick prop back up, grumble about false alarm. Lease expiry → slot released.
- Player approach uses the social escalation ladder for layer choice (low tension → glance/greet).

### Layer selection (Sketch)

```cpp
// Sketch
uint8 SelectInterruptLayer(const FInterruptProfile& P, const FInterruptInput& In)
{
    if (In.bUnderAttack || In.bHostileConfirmed) return 4;
    const float X = In.Salience * In.ThreatWeight * P.Sensitivity
                  * (1.f + In.Arousal) * In.PersonalityMul * In.SubstanceMul;   // drunk < 1
    for (int L = 3; L >= 1; --L) if (X >= P.Thresholds[L - 1]) return uint8(L);
    return 0;
}
```

### Example reactions

| Stimulus | Relaxed bandit at campfire | Guard on duty | Sleeping stalker |
|---|---|---|---|
| Distant gunshot (500 m) | Glance | Pause & watch | Nothing (below wake threshold) |
| Footsteps 20 m, unknown | Pause & watch | Ready + hail | Nothing / light stir |
| Gunshot 40 m | Ready (prop down 1.5 s) | Combat-ready, alarm callout | Startled wake + grogginess |
| Grenade bounce nearby | Combat (emergency bucket overrides) | Combat | Wake → emergency |

## Interfaces

| Direction | Interface |
|---|---|
| In | Perception events, arousal, tension, squad alarms |
| Out | HFSM interrupt events, hands commands (drop prop, ready weapon), slot lease |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `LeaseSeconds` | 120 | 10–600 | s |
| `PropDropTime` | 1.5 | 0.5–3 | s |
| `GrogginessDuration` | 6 | 2–15 | s |
| `ResumeInertia` | 0.3 | 0–1 | utility |

## Budgets

- Interrupt evaluation is part of perception cognitive stage; no extra budget.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Repeated false alarms | Habituation lowers layer for same source category |
| Slot taken during lease | Choose another activity |

## Debugging

- Per agent: last interrupt layer, trigger stimulus, resume timer, lease state.

## Tests & KPIs

- Distant gunshot → relaxed bandits glance (layer 1), not combat.
- Close gunshot → ready within reaction time.
- After false alarm, most resume within N s.
- Sleeping guard wakes on high salience; grogginess applied.
- KPI: interrupt & resume rates, mean prop-drop window.

## Modding

Interrupt profiles per activity are data.

## Open questions

- Should habituation be per camp (shared) or per agent?

## See also

- `activities-and-smart-objects.md`, `duty-rosters.md`, `02-perception/attention-salience-reflexes.md`
