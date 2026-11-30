---
title: Psi abilities and phantom stimuli
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../02-perception/stimulus-bus.md, ../03-memory-beliefs/memory-overview.md, ../10-psychology/morale-model.md]
related-adrs: []
---

# Psi abilities and phantom stimuli

## Purpose

Specify anomalous psi abilities: **phantom stimuli** (hallucinations that fool AI and player), **NPC control** (puppets), **player body effects**, and **full player control** (which can make the player kill teammates). All telegraphed and counterable.

## Responsibilities / Non-goals

**Responsibilities**: `PsiAbilityDef` model, phantom injection into the stimulus bus, puppet profile, squad response to controlled members, player control contract (server authority, attribution).
**Non-goals**: player screen effects implementation (player systems).

## Concepts

| Ability | Effect | Limits |
|---|---|---|
| **Phantoms** | Inject fake sounds/visuals/localisation distortion, flagged `Phantom` in truth only | Fail evidence checks over time |
| **Control NPC** | Puppet profile, faction override, attacks former allies | Breaks on controller death, LOS loss N s, distance |
| **Body effects** (player/NPC) | Stagger, blur, sway, stamina drain, forced look | Scaled by exposure and protection |
| **Full player control** | Forced walk/look, weapon lowered, possibly forced fire — **may kill teammates** | Build-up tells, duration cap, break conditions, cooldown |

## Data

```cpp
// Sketch
struct FPsiAbilityDef {
    EPsiType Type;                 // Phantom, ControlNpc, BodyEffect, FullPlayerControl
    float Range; bool NeedsLos;
    float BuildUpSec;              // telegraph phase
    FTellRef BuildUpTell;          // audio + screen warping cue
    float MaxDurationSec, CooldownSec;
    TArray<EPsiBreak> BreakOn;     // ControllerDamaged, LosLostSec, TeammateHitVictim, PsiProtection, Distance
    FPhantomSpec Phantoms;         // types, rate, believability
    FPlayerControlScope Scope;     // WalkOnly | WalkLook | Full (incl. fire) — per creature & difficulty
};
```

## Runtime

### Phantom stimuli

- Emitted into the stimulus bus like real events with `bPhantom` in the truth-only fields.
- **Human AI believes them**: phantom tracks, shooting at hallucinations, false callouts.
- Evidence checks discard phantoms: no scent, no impacts, VisPair rays hit nothing, no footsteps. Psi-protected/skilled agents get faster discard (confidence decay ×k).

```cpp
// Sketch
void UpdatePhantomSuspicion(FTrack& T, const FAgentCtx& C) {
    if (T.ConfirmingEvidenceSince(C.Now - 3.f) == 0 && T.ExpectedEvidence())
        T.Confidence *= FMath::Pow(0.5f, C.Dt / (C.PsiResist > 0.5f ? 1.f : 4.f));
}
```

### NPC control (puppets)

- Victim switches to **puppet profile**: slow walk, attacks nearest former allies, mumbling barks, accuracy ×0.6.
- Squad belief flips member identity to `Controlled`; utility penalty for shooting a teammate; squad HTN method `BreakControl` prioritises the controller; options: kill controller, restrain, non-lethal shot, shoot puppet.

### Player control

- **Server-authoritative** input override.
- Build-up phase with strong audio/visual tells; duration cap; break conditions (LOS loss, controller damaged, teammate hit on player wakes them, psi protection, resistance stat); cooldown.
- Damage while controlled is **attributed to the controller** (no reputation penalty; kill feed "Controller (via Player)").
- AI teammates treat a controlled player like a controlled NPC.
- Scope configurable per creature type and difficulty.

## Interfaces

Reads: LOS (physics port), protection gear, morale. Writes: phantom stimuli, puppet profile switch, input override (server), squad facts (`MemberControlled`), episodes (psi trauma).

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Control build-up | s | 3 | 1.5–6 |
| Control max duration | s | 8 | 3–20 |
| LOS-loss break time | s | 1.5 | 0.5–4 |
| Phantom rate | /s | 0.5 | 0–3 |
| Psi-protected discard multiplier | × | 4 | 1–10 |

## Budgets

Phantom injection limited by stimulus budget; ability brain ≤ 10 µs.

## Failure modes & fallbacks

Controller handle stale → immediate release; network desync → server state wins.

## Debugging

Phantom overlay (phantom vs real tracks), control state with break conditions, build-up timeline.

## Tests & KPIs

- No phantom track persists beyond X s without evidence.
- Controlled NPC → squad picks `BreakControl` within N s when controller visible.
- Player control always preceded by build-up tells.
- KPIs: control success rate, teammate kills while controlled, phantom shots fired.

## Modding

New psi abilities via data + sandboxed effect scripts.

## Open questions

- PvP: can a controlled player damage other players' reputations (attribution in MP)?

## See also

[archetypes.md](archetypes.md), [../10-psychology/long-term-psychology.md](../10-psychology/long-term-psychology.md)
