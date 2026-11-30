---
title: Aim model
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - engagement-decision.md
  - ../02-perception/vision-detection-stages.md
  - ../08-movement-animation/intents-and-body-channels.md
related-adrs: []
---

# Aim model

## Purpose

Make AI aim like a **body**, not a dice roll. The AI moves a real aim direction over time with a
human error model; bullets go where the barrel points (same weapon system as the player). Misses
are physical: tracers fly past, dirt kicks up near the target, and the player *feels* the AI
converging.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Aim point from beliefs + lead + holdover | Choosing target/mode (engagement decision) |
| Error model: acquisition, floor, tracking, wander, recoil, flinch | Projectile simulation (ECS ballistics) |
| Aim direction stream to ECS at 60 Hz | Animation (aim offsets in anim framework) |
| Self error estimate for trigger control | |

## Concepts

### Aim point (from beliefs only)

```
AimPoint = VisPair point position as perceived (delayed by perception latency, noise ∝ 1−V)
         + Lead     = TrackVelocity × TimeOfFlight × LeadAccuracy (+ error)
         + Holdover = BulletDrop(EstimatedDistance)      ← distance estimate has log-normal error
```

Point choice: visible points only; head with probability from `HeadPreference` (scaled down by
distance and motion), else centre mass; legs if only legs visible.

### Error components

| Component | Model |
|---|---|
| **Acquisition** | Swing time `T ≈ a + b·log2(D/W + 1)` (Fitts), capped by `FlickSpeed`; then `e(t) = e0·exp(−t/AcquireTau) + e_floor`. Pre-aimed angles: `D ≈ 0` |
| **Floor** | `ErrorFloorDeg × Stance × Support × Weapon × Fatigue × Wounds × Stress` |
| **Tracking** | `+ TrackingPenalty × angular speed of target (+ own motion)` |
| **Wander** | Ornstein–Uhlenbeck noise, σ = floor, correlation 0.3–0.8 s (smooth human wobble) |
| **Recoil** | Same recoil pattern as player; compensate `RecoilControl` after `RecoilReactMs` |
| **Flinch** | Near miss / impact adds jerk × (1 − FlinchResist), stress ↑ for seconds |

Stance multipliers: prone 0.5, crouch 0.75, stand 1.0, moving 2–3; rested on cover/bipod 0.5.

## Data

```cpp
// Sketch
struct FAimSkill {
    float ReactionMs, FlickSpeed, AcquireTau, ErrorFloorDeg, TrackingPenalty;
    float LeadAccuracy, RangeEstError, RecoilControl, RecoilReactMs, FlinchResist, HeadPreference;
};

struct FAimState {
    FVector2f Aim, AimVel, Wander;
    float     TimeOnTarget, AcquireError0, SelfErrorEstimate;
    uint32    TargetTrack; uint8 PointIdx;
};
```

## Runtime

```cpp
// Sketch — AI thread, 60 Hz, engaged agents only
void UpdateAim(FAimState& S, const FAimSkill& K, const FAimInputs& In, float Dt)
{
    const FVector2f Desired = DirToAngles(In.PerceivedAimPoint + In.Lead + In.Holdover - In.EyePos);
    S.AimVel = CriticallyDamped(S.Aim, Desired, S.AimVel, K.AcquireTau, K.FlickSpeed, Dt);
    S.Aim   += S.AimVel * Dt;

    const float Floor = K.ErrorFloorDeg * In.StanceMul * In.SupportMul * In.WeaponMul
                      * In.FatigueMul * In.WoundMul * In.StressMul;
    const float Track = K.TrackingPenalty * In.TargetAngularSpeed;
    const float Conv  = S.AcquireError0 * FMath::Exp(-S.TimeOnTarget / K.AcquireTau);
    const float Sigma = FMath::DegreesToRadians(Floor + Track) + Conv;

    S.Wander += (-S.Wander / In.WanderTau) * Dt
              + In.Rng.Gauss2() * Sigma * FMath::Sqrt(2.f * Dt / In.WanderTau);
    const FVector2f Recoil = In.RecoilOffset * (1.f - K.RecoilControl * In.RecoilCompReady);

    S.TimeOnTarget += Dt;
    S.SelfErrorEstimate = Sigma;
    Emit(FAimDirCommand{ S.Aim + S.Wander + Recoil + In.FlinchJerk });
}
```

ECS turns the aim direction into muzzle direction via animation; **bullets spawn at the animated
muzzle socket**, so visible aim and shots always match. Aimed fire requires snapshot
`WeaponReady` for the requested mode.

## Interfaces

| Direction | Data |
|---|---|
| In | Engagement choice, VisPair points, track velocity, distance estimate, snapshot (recoil offset, stance, weapon ready), stress |
| Out | `AimDirCommand` (60 Hz), `SelfErrorEstimate` to trigger control |

## Parameters (archetype starting values; tune against hit curves)

| Archetype | Reaction | AcquireTau | Floor | Lead | Recoil ctrl | Range est. | Head pref |
|---|---|---|---|---|---|---|---|
| Rookie bandit | 300–450 ms | 0.8 s | 2.5° | 0.4 | 0.3 | poor | 0.05 |
| Average stalker | 220–320 ms | 0.5 s | 1.5° | 0.6 | 0.5 | medium | 0.15 |
| Veteran military | 180–250 ms | 0.35 s | 0.8° | 0.8 | 0.75 | good | 0.3 |
| Elite / sniper | 150–220 ms | 0.25 s | 0.4° | 0.9 | 0.85 | very good | 0.5 |

## Budgets

≤ 2 µs per engaged agent per tick; 40 engaged → ~0.1–0.2 ms.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Target point no longer visible | Stop aimed fire; switch to suppress/hold (engagement decision) |
| Weapon not ready | Wait (`CanFire=false`), aim converges meanwhile |
| Track teleport (misassociation) | Reset acquisition (new e0) |

## Debugging

Per shot: aim line vs desired point, error ellipse at target distance, breakdown (acquisition,
floor, tracking, stress, recoil residual, range-estimate holdover error), chosen point + VisPair
age. Answers "how did he hit me?".

## Tests & KPIs

- Arena hit-probability curves per archetype vs targets (CI regression).
- Property: no hit on a point invisible to the shooter in the last N ms.
- KPI: time-to-first-hit, TTK distributions vs player bot.

## Modding

Skill profiles and archetype parameters are data; error component models are code.

## Open questions

- Should elite snipers get a "rest/bipod" requirement for best floor? (Default: yes, via Support.)

## See also

- [Engagement decision](engagement-decision.md) · [Trigger control](trigger-control.md) · [Difficulty and fairness](difficulty-and-fairness.md)
