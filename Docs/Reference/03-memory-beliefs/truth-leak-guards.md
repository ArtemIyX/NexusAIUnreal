---
title: Truth-leak guards
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [memory-overview.md, ../01-core-runtime/ports-and-contracts.md]
related-adrs: [adr-0001-ports-and-async-tickets]
---

# Truth-leak guards

## Purpose

AI cheating usually leaks in through convenience code ("just get the player's position here"). This document defines the structural guards that make reading ground truth from decision code hard, detectable and reviewable — including for mod scripts.

## Responsibilities / Non-goals

**Responsible:** module boundaries, API surface rules, review rules, the omniscience detector, debug ghost overlay.

**Not responsible:** self-knowledge (own body state is allowed), aim physics (bullets are real).

## Concepts

### What counts as truth

Positions, identities, health, inventory or intentions of **other** entities as stored in ECS/snapshot, hazard instances' true state, `FSoundEvent::SourceEntity`, phantom flags, true faction of disguised actors.

### Allowed truth

- Own body (health, ammo, hands, stance, position).
- Perception module (it converts truth to percepts with error).
- Physics ports (ray results are physical, not knowledge).
- Ballistics (bullets hit what they hit).

## Data

Module layout:

| Module | Truth access | Links against |
|---|---|---|
| `AIPerception` | Yes | Snapshot (full), stimulus bus, ports |
| `AIBeliefs` | No | Percept API only |
| `AIDecision` (utility, HFSM, HTN, TQS scoring) | No | Belief API, self snapshot view, ports (physical queries only) |
| `AIALife` | Records only (its own simulation state) | Belief summaries for promoted agents |
| Mod scripts | No | Belief API + ports (sandbox) |

```cpp
// Sketch — the self view decision code gets
struct FSelfView {                    // only the agent's own body
    FVector3f Pos, Vel; float Health; uint16 Ammo; EHandsState Hands; EStance Stance;
};
// The full snapshot type is not visible to AIDecision (private header in AIPerception).
```

## Runtime

### Build-time guards

- Private headers: `FWorldSnapshot` full type lives in `AIPerception/Private`.
- `Build.cs` dependency rules: `AIDecision` may not depend on `AIPerception` private or ECS world modules.
- CI include-check: fails on forbidden includes.

### Review rules

- Any consideration/verb needing "target position" reads it from a track.
- TQS contexts are belief-based (`ThreatHypotheses`), never entity handles of enemies.
- New ports must be physical queries (rays, paths, overlaps), not "where is X".

### Omniscience detector (dev, playtest)

Flags decisions correlated with truth beyond beliefs:

```cpp
// Sketch
void CheckOmniscience(const FDecisionRecord& D, const FTruthProbe& Truth, const FBeliefs& B) {
    // e.g. agent chose a move target close to true enemy position
    const float BeliefWeightAtTruth = B.ParticleWeightNear(Truth.EnemyPos, 3.f);
    if (D.MovesToward(Truth.EnemyPos, 5.f) && BeliefWeightAtTruth < 0.05f)
        LogAnomaly(EAnomaly::Omniscience, D, Truth, B);   // + auto .aitrace capture
}
```

Checks: moves toward true position with low belief weight; aims at true position without VisPair visibility; grenade on true position with no hypothesis there; avoids unperceived hazard.

### Ghost overlay

Debug overlay shows believed position (particles, σ) next to true position.

## Interfaces

- Belief API, Self view, Ports (physical).
- Truth probe API **only** in the detector (dev builds).

## Parameters

| Parameter | Default | Range |
|---|---|---|
| `OmniscienceWeightThreshold` | 0.05 | 0.01–0.2 |
| `OmniscienceDistance` | 5 m | 2–15 m |

## Budgets

Detector dev-only, ≤ 0.1 ms/tick sampled.

## Failure modes & fallbacks

A detected leak is a bug: log + trace capture + CI failure in scenario suites.

## Debugging

Ghost overlay; anomaly log with trace link.

## Tests & KPIs

- CI include-check passes.
- Scenario suites: omniscience anomalies = 0.
- Mod validation: scripts cannot call truth APIs (sandbox binding list).

## Modding

Script sandbox exposes only belief API and ports. Truth fields are not bound.

## Open questions

- Should hazard "instinct" knowledge for animals be treated as truth exception? Current: yes, explicitly via `KnowledgeRule` in `HazardDef`.

## See also

[memory-overview.md](memory-overview.md) · `14-tools/debugging/anomaly-detectors.md` · `17-modding/scripting-sandbox.md`
