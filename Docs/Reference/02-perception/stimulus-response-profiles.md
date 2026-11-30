---
title: Stimulus response profiles
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - attention-salience-reflexes.md
  - ../04-decision/utility/utility-ai.md
  - ../05-squads-factions/
related-adrs: []
---

# Stimulus response profiles

## Purpose

Map interpreted percepts to **outputs** (arousal deltas, HFSM events, belief facts, squad facts, callouts) as **data**, so designers tune "how an agent reacts to what it perceived" without code.

## Responsibilities / Non-goals

**Responsibilities:** percept → output rules; personality/skill modifiers; species variants.

**Non-goals:** choosing behaviours (utility/HTN read the facts produced here).

## Concepts

A rule matches on: category, distance class (near/mid/far), relation to focus (inside/outside), arousal band, explained/unexplained, source relation (ally/enemy/unknown). It emits outputs.

### Reference rules

| Percept | Outputs |
|---|---|
| Gunshot, near, unexplained, Relaxed | Arousal → Danger; event `HeardGunfire`; fact `ThreatNearUnknown`; callout "Contact!"; squad fact `UnderThreat` |
| Gunshot, far, unexplained, Relaxed | Arousal +0.3; event `HeardDistantGunfire`; squad fact `CombatInArea(dir)` |
| Gunshot, rear, unexplained, Combat + high focus | Fact `RearThreatProbability↑`; squad fact `FlankRisk(dir)` (no arousal change) |
| Footsteps close, unexplained, Alert | Event `HeardMovementClose`; investigate priority high |
| Bullet crack | Suppression↑; event `UnderFire`; direction from crack–thump if skilled |
| Reload / dry fire of known enemy track | Fact `EnemyVulnerableWindow` (decays) |
| Grenade bounce / pin pull close | Critical: `GrenadeNear` → hazard track (see environment docs) |
| Scream/pain of ally | Fact `AllyHurt(id)`; morale event |
| Corpse seen | Strong unexplained percept → `Investigate`, squad alert |
| Muzzle flash in foliage | Hypotheses in foliage; `ConcealedShooter` fact |

### Modifiers

- **Personality:** rookies startle more, misclassify more; veterans use crack–thump, recognize weapon class; trigger-happy may blind-fire at high-confidence wedges.
- **Species:** creature profiles map gunshots to fear/flee for some species, curiosity for others.
- **Faction doctrine:** callout policy (loud vs quiet during stealth phases).

## Data

```cpp
// Sketch — cooked StimulusResponseProfile
struct FResponseMatch  { uint16 Category; uint8 DistClassMask; uint8 FocusMask; uint8 ArousalMask; uint8 ExplainedMask; uint8 RelationMask; };
struct FResponseOutput {
    float   ArousalDelta; float ArousalSetMin;
    uint32  HfsmEventBits;
    TArray<FFactWrite>   Facts;        // blackboard key, value expr (VM bytecode), decay
    TArray<FFactWrite>   SquadFacts;
    uint16  CalloutId;  uint8 CalloutLoudness;
    float   SuppressionDelta;
};
struct FResponseRule { FResponseMatch Match; FResponseOutput Out; uint8 Priority; };
struct FStimulusResponseProfile { TArray<FResponseRule> Rules; };   // first match by priority, or accumulate flagged rules
```

## Runtime

On cognitive interpretation of a percept: find matching rules (indexed by category), apply personality multipliers, write outputs through cooked blackboard offsets, emit callouts as stimuli (sound events with content). Deterministic rule order.

```cpp
// Sketch
void ApplyResponses(const FStimulusResponseProfile& P, const FPercept& Pc, FAgentCtx& C)
{
    const FPerceptKey K = Classify(Pc, C);                      // dist class, focus, arousal band, explained, relation
    for (const FResponseRule* R : P.RulesForCategory(Pc.Category)) {   // pre-sorted by priority
        if (!R->Match.Matches(K)) continue;
        const float Mul = C.Personality().ResponseMul(R->Out);
        C.Attention.Arousal = FMath::Max(C.Attention.Arousal + R->Out.ArousalDelta * Mul, R->Out.ArousalSetMin);
        C.Hfsm.RaiseEvents(R->Out.HfsmEventBits);
        for (auto& F : R->Out.Facts)      C.Blackboard.Write(F, Vm.Eval(F.Value, C, Pc));
        for (auto& F : R->Out.SquadFacts) C.Squad.WriteFact(F, Vm.Eval(F.Value, C, Pc));
        if (R->Out.CalloutId && C.CanCallout()) C.EmitCallout(R->Out.CalloutId, Pc);
        C.Trace.Response(R, Mul);
        if (!R->bAdditive) break;
    }
}
```

### Fact lifetimes

Facts written by responses carry a decay (e.g. `EnemyVulnerableWindow` 3 s, `RearThreatProbability` decays toward 0 over 20 s unless refreshed). Decay is applied by the derived-facts updater, not by the profile.

### Callout throttling

Callouts are throttled per agent (min interval) and per squad (one callout of the same type per 2 s) to avoid choruses; squad leader callouts have priority.

## Interfaces

- In: percepts, attention state, track relation, personality.
- Out: blackboard facts, HFSM event bits, squad world state facts, callout stimuli.

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| DistClassNear | m | 30 | 10–50 |
| DistClassFar | m | 150 | 80–400 |
| VulnerableWindowDecay | s | 3 | 1–6 |
| SuppressionPerCrack | units | 0.15 | 0.05–0.4 |

## Budgets

Part of cognitive budget; rule lookup O(rules per category).

## LOD

Far: reduced rule set (arousal, squad facts). Very far: region events only.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No matching rule | Default: arousal small bump + `UnknownStimulus` fact |
| Fact key missing in blackboard layout | Cook error (never at runtime) |
| Callout throttled | Fact still written; callout skipped |
| Personality multiplier out of range | Clamped by schema range |

Cook validates every category has at least default coverage per species class, and that no rule writes a fact reserved for another system (e.g. truth-derived keys).

### Additional parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| CalloutMinIntervalAgent | s | 2.5 | 1–6 |
| CalloutSameTypeSquad | s | 2 | 1–5 |
| RearThreatDecay | s | 20 | 5–60 |

## Debugging

Trace: matched rule id, outputs applied, personality multipliers.

## Tests & KPIs

- Golden tests: percept fixture → expected outputs.
- Coverage: all categories have rules per species class.
- Scenario: shot behind idle vs focused (matrix in attention doc) produces the listed facts.
- Callout chorus test: 6 agents perceive the same event → ≤ 2 callouts in 2 s.
- KPI: rule hit distribution (dead rules flagged), callouts per minute in combat.

## Modding

Mods add rules and categories; validation ensures keys exist in blackboard layout. Rules can be injected into existing profiles with a priority (same layering as HTN method injection); overrides by rule id replace whole rules.

## Open questions

- Allow rules to accumulate (multiple matches) for complex events? Current: priority first-match + explicitly "additive" rules.

## See also

[attention-salience-reflexes.md](attention-salience-reflexes.md) · [other-stimuli.md](other-stimuli.md) · [../03-memory-beliefs/derived-facts.md](../03-memory-beliefs/derived-facts.md)
