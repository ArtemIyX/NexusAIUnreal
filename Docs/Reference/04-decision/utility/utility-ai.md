---
title: Utility AI (dual utility)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../decision-stack-overview.md, ../../01-core-runtime/condition-vm.md, ../../01-core-runtime/blackboard-layout.md]
related-adrs: [adr-0004]
---

# Utility AI (dual utility)

## Purpose

Utility answers **"what should I do right now?"** for an individual (human or creature) by scoring options against the current situation. It sits between the squad HTN (what the squad wants) and the HFSM (how to do it). The same machinery is reused for target selection, job bidding, HTN method choice among valid methods, A-Life goal selection and daily-life activity choice.

## Responsibilities / Non-goals

**Responsible for**
- Scoring options with curves over blackboard facts.
- Choosing within ranked buckets (dual utility).
- Commitment: inertia, switch margin, minimum duration, cooldowns.
- Per-target option evaluation (Engage(track), Heal(teammate), DoJob(job)).

**Not responsible for**
- Safety. Safety is in **enter conditions** (hard constraints), never in weights.
- Expensive queries. Utility never casts rays or runs paths; it reads cached facts produced by beliefs and TQS.
- Executing anything (HFSM does).

## Concepts

```
Profile
 └─ Bucket (rank)                Emergency > Combat > Squad/Pack > Needs > Leisure > Idle
     └─ Option                    maps to an HFSM child state (or method / job / goal)
         ├─ Enter conditions      hard constraints (bytecode)
         ├─ Weight                importance within bucket
         ├─ Target generator      tracks / teammates / jobs / items / slots (optional)
         └─ Considerations (2–5)  input → normalize(range) → curve(LUT) → [0..1]
```

### Considerations

One question each. Input in physical units, normalized with an **absolute** range, shaped by a curve baked to a 64-sample LUT. Curves: linear, power, logistic, inverse, step, spline. See `consideration-library.md`.

### Combination: product with compensation

```
raw   = Π c_i
mod   = 1 − 1/n
score = raw + (1 − raw) · mod · raw
final = score × Weight × PersonalityMul × Jitter × (1 + Inertia if current)
```

Any consideration = 0 vetoes the option (soft "makes no sense now"). Compensation prevents options with more considerations from being unfairly crushed.

### Dual utility (buckets)

1. Take the highest-rank bucket whose best option scores above the bucket's activation threshold.
2. Choose only within that bucket (best, or weighted random among top N within X% of best).

Weights can never move an option across ranks. This is the main robustness property.

### Commitment

| Mechanism | Effect |
|---|---|
| Inertia bonus | Current option ×(1 + bonus) |
| Switch margin | Switch only if new best > current × (1 + margin) or higher rank |
| Minimum duration | Option declares min run time unless a higher rank interrupts |
| Cooldown | After success/failure, option suppressed for N s |
| Completion-aware | Subtree `Succeeded` removes inertia → immediate re-evaluation |

### Randomness

- Seeded per-agent weight jitter (±5%) for individuality.
- `WeightedRandomTopN` for variety where options are near-equal (anti-exploit). Deterministic per seed.

## Data

```cpp
// Sketch
struct FUtilityConsideration {
    uint32 InputBytecode;   // condition VM program producing a float (fact read)
    float  InMin, InMax;    // absolute normalization range (physical units)
    uint16 Lut;             // 64-sample curve
    uint16 DebugNameId;
};

struct FUtilityOption {
    uint16 OptionId;        // HFSM child / method / job type / goal id
    uint8  Bucket;
    float  Weight;
    uint32 EnterCondition;  // hard constraints
    uint16 FirstConsideration, NumConsiderations;
    uint16 TargetGenerator; // 0 = none
    uint16 FirstTargetConsideration, NumTargetConsiderations;
    float  MinDuration, Cooldown, InertiaBonus;
    float  UpperBound;      // Weight × max personality multiplier, for pruning
};

struct FUtilityProfile {
    TArray<FUtilityOption> Options;   // sorted by bucket desc, UpperBound desc
    TArray<float> BucketThreshold;
    float SwitchMargin;
    uint8 SelectMode;                 // Best | WeightedRandomTopN
};
```

Authoring asset: `UAIUtilityProfile` (buckets → options → considerations as `FInstancedStruct` arrays, intent text per option). Cooked to `FUtilityProfile`.

## Runtime

```cpp
// Sketch
FUtilityChoice Evaluate(const FUtilityProfile& P, FEvalCtx& C, const FUtilityChoice& Cur)
{
    for (uint8 B = TopBucket; B != EndBucket; --B) {
        FBest Best;
        for (const FUtilityOption& O : P.OptionsIn(B)) {
            if (O.UpperBound * InertiaMax(O, Cur) < Best.Score) break;          // prune
            if (C.OnCooldown(O)) continue;
            if (O.EnterCondition && !Vm.EvalBool(O.EnterCondition, C)) { C.Trace.Rejected(O); continue; }
            auto ScoreOne = [&](FTargetRef T) {
                float Raw = 1.f;
                for (auto& K : Considerations(O, T)) {
                    const float x = Vm.EvalFloat(K.InputBytecode, C, T);
                    const float v = Luts[K.Lut].Sample(Saturate((x - K.InMin) / (K.InMax - K.InMin)));
                    C.Trace.Consideration(O, T, K, x, v);
                    if ((Raw *= v) == 0.f) break;
                }
                float S = Compensate(Raw, NumConsiderations(O, T)) * O.Weight * C.Personality(O) * C.Jitter(O);
                if (Cur.Is(O, T)) S *= 1.f + O.InertiaBonus;
                Best.Offer(O, T, S);
            };
            if (O.TargetGenerator) for (FTargetRef T : C.Targets(O.TargetGenerator)) ScoreOne(T);
            else ScoreOne({});
        }
        if (Best.Score >= P.BucketThreshold[B])
            return ApplySwitchRules(Select(P.SelectMode, Best, C.Rng), Cur, P.SwitchMargin);
    }
    return IdleFallback();
}
```

### Scheduling

- 5–10 Hz per near agent, staggered; immediately on interrupt events (damaged, grenade, job assigned, target lost, subtree completed).
- Agents sharing a profile are evaluated in batches (SoA blackboards, cooked offsets).
- Target candidates capped (e.g. best 4 tracks after a cheap pre-score).

### HFSM integration

A utility-selecting HFSM parent has one child per option. A new choice raises an internal `Reselect` transition → normal Exit/Enter. The option's target is written to the blackboard before Enter.

## Interfaces

| In | Out |
|---|---|
| Blackboard facts, event bits, job board offers, personality | Selected option + target, trace records, cooldown state |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Re-evaluation rate | 7 Hz | 2–10 Hz |
| Inertia bonus | 0.15 | 0–0.5 |
| Switch margin | 0.10 | 0–0.3 |
| Weight jitter | ±5% | 0–10% |
| WeightedRandomTopN window | 10% | 0–25% |
| Bucket activation thresholds | 0.2 / 0.1 / 0.1 / 0.05 / 0 | 0–0.5 |
| Max considerations per option | 5 (warn above) | — |

## Budgets

Target ≤ 4 µs per agent per evaluation (≈20 options × 3–4 considerations with pruning). Total ~0.4 ms average at 100 near agents.

## Failure modes & fallbacks

| Pitfall | Mitigation |
|---|---|
| Oscillation | Inertia, switch margin, min duration, cooldowns; near-tie metric |
| Score shrinkage | Compensation; keep 2–5 considerations |
| One consideration dominates | Dominant-consideration metric; reshape curve |
| All scores low → freeze | Constant-score fallback per bucket |
| Safety via weights | Forbidden: enter conditions only (cook validator flags safety-tagged inputs used as considerations) |
| Relative normalization drift | Absolute ranges only |

## Debugging

- Decision record per evaluation: bucket chosen, every option, rejected reason, per-consideration raw/normalized/curve values, margin to runner-up.
- Score timeline chart (last N s), switch markers.
- Curve inspector with live marker of the selected agent's current input.
- Freeze & tweak: re-evaluate frozen inputs with edited weights (pure function).
- "Why not X?": limiting factor of any option.

## Tests & KPIs

- Property: all scores in [0,1] and finite; bucket ranks respected for random inputs.
- Golden: decision fixtures (facts → expected ordering), see `weight-fitting.md`.
- Metamorphic: more caution → exposure time does not increase.
- KPIs: option frequency/duration, switch rate, near-tie rate (<5% margin), dead options, dominant considerations.

## Modding

Mods add options to buckets, considerations from the library, curves and weights overrides, and decision fixtures. Custom inputs via sandboxed script facts evaluated at low rate and cached.

## Open questions

- Product vs geometric mean as default combiner for creature profiles (currently product + compensation everywhere).

## See also

`consideration-library.md`, `personality-and-archetypes.md`, `weight-fitting.md`, `../hfsm/hfsm-runtime.md`, `../../05-squads-factions/job-board-and-claims.md`
