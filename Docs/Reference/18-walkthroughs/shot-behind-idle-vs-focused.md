---
title: "Walkthrough: shot behind — idle vs focused"
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../02-perception/stimulus-bus.md
  - ../02-perception/hearing-propagation.md
  - ../02-perception/hearing-reception-masking.md
  - ../02-perception/sound-localization-error.md
  - ../02-perception/attention-salience-reflexes.md
  - ../02-perception/stimulus-response-profiles.md
  - ../05-squads-factions/job-board-and-claims.md
---

# Walkthrough: shot behind — idle vs focused

The same stimulus — an unexplained gunshot behind an agent — produces very different reactions depending on attention state. This walkthrough runs the perception pipeline twice and shows where the paths diverge.

---

## 1. Scenario setup

**Stimulus (both cases):** an unexplained `Gunshot` (rifle, unsuppressed, Loudness1m ≈ 155 dB) fired by a third party:
- Case A: 60 m behind the agent.
- Case B: 100 m behind the agent.

**Case A — idle guard "Kostya"** (stalker, Average archetype)
- Sitting at a campfire slot, eating (daily-life activity `EatAtCampfire`, [activities-and-smart-objects](../13-daily-life/activities-and-smart-objects.md)).
- Arousal 0.15 (Relaxed), focus diffuse (FocusStrength 0.1), cognitive load low.

**Case B — engaged soldier "Grom"** (military, Veteran)
- In a firefight, aiming north (ADS), FocusStrength 0.9, CognitiveLoad high (2 tracked threats, under fire).
- Noise floor high from his own and enemy gunfire.

All times relative to the shot (t = 0).

---

## 2. Shared front-end: stimulus and propagation

| Step | Case A | Case B | Doc |
|---|---|---|---|
| Event | `Gunshot`, Count 1, outdoors | Same | [stimulus-bus](../02-perception/stimulus-bus.md) |
| Arrival | 60 / 343 ≈ **175 ms** | 100 / 343 ≈ **290 ms** | [hearing-propagation](../02-perception/hearing-propagation.md) |
| Attenuation | Direct + slight terrain loss | Direct | |
| Noise floor | ~30 dB (camp chatter, fire crackle) | ~70 dB (gunfire masking, decaying) | [hearing-reception-masking](../02-perception/hearing-reception-masking.md) |
| SNR | Very high | Still high (gunshots are loud) | |

Both agents **hear** the shot. Everything below differs.

---

## 3. Localization ([sound-localization-error](../02-perception/sound-localization-error.md))

| | Case A | Case B |
|---|---|---|
| Azimuth σ | ~6° | ~10° (masking, stress) |
| Front/back flip chance | ~5 % | ~12 % (low attention to rear) |
| Distance estimate | 40–90 m (log-normal) | 60–180 m |
| Class | Gunshot, rifle, 0.9 conf | Gunshot, 0.8 conf (veteran: "AK-type") |

The percept is a **wedge**, not a point.

---

## 4. Salience and attention gating ([attention-salience-reflexes](../02-perception/attention-salience-reflexes.md))

```
Salience = Prior(gunshot 1.0) × Onset(impulsive 1.0) × SNR curve × Proximity × Novelty × Unexplained
AttentionGain(dir) = outside focus cone: 1 − 0.7·FocusStrength·(1 + CognitiveLoad)
```

| Term | Case A | Case B |
|---|---|---|
| Salience | 0.92 | 0.85 |
| Direction vs focus | Outside, but focus diffuse | **Outside a tight focus cone** |
| AttentionGain | 1 − 0.7·0.1·1.2 ≈ **0.92** | 1 − 0.7·0.9·1.8 ≈ **−0.13 → clamp 0.15** |
| S_eff | **0.85** | **0.13** |
| Orient threshold (by arousal) | 0.30 (relaxed → low threshold) | 0.45 |
| Notice threshold | 0.10 | 0.10 |
| Startle override? | No (60 m) | No (100 m) |

**Decision band:** Case A → **orienting response**. Case B → **notice only** (cognitive path, no body reflex).

---

## 5. Case A timeline — idle guard

| t | System | What happens |
|---|---|---|
| 0.175 s | Hearing | Arrival in Kostya's inbox |
| +0.20 s (≈ 0.38 s) | **Reflex path** | Flinch, drops the food, head and torso turn toward the wedge; front/back confusion resolved by the turn |
| 0.38 s | Activity | `EatAtCampfire` interrupt profile → layer 3 (**Ready**): put bowl down, weapon to ready, stand up ([interrupts-and-resume](../13-daily-life/interrupts-and-resume.md)) |
| 0.45 s | Vision | Head now faces the source area → VisPair candidates in the new FOV (nobody visible yet) |
| ~0.8 s | **Cognitive path** | Classified "gunshot, rear, ~40–90 m, unknown"; no friendly explanation → new track (wedge particles) ([tracks](../03-memory-beliefs/tracks.md)) |
| 0.8 s | Morale / arousal | Arousal → Danger (0.75) |
| 0.8 s | HFSM event | `HeardGunfire` → transition out of Leisure into Combat/Alert ([hfsm-runtime](../04-decision/hfsm/hfsm-runtime.md)) |
| ~0.9 s | Utility | Combat bucket: `TakeCoverFrom(ThreatHypotheses)` 0.74 wins ([utility-ai](../04-decision/utility/utility-ai.md)) |
| ~1.0 s | TQS | `FindCoverFromThreat` against the wedge hypotheses (ticket, 1–2 ticks) ([tqs-overview](../06-spatial-reasoning/tqs/tqs-overview.md)) |
| ~1.1 s | Comms | Callout "Shots behind!" → sound event; camp members hear with delay |
| ~1.2 s | Movement | Crouch-run to a log behind the campfire, arrive pose `CoverLowL` |
| ~2 s | Squad HTN | Camp squad replans: `Investigate` (if no further shots) or `Combat` ([squad-htn](../04-decision/htn/squad-htn.md)) |

About 1 s from shot to purposeful movement.

---

## 6. Case B timeline — focused soldier

| t | System | What happens |
|---|---|---|
| 0.29 s | Hearing | Arrival; SNR still high but noise floor high |
| 0.29 s | Reflex path | S_eff 0.13 < orient threshold → **no body turn**. Grom keeps aiming north and firing |
| ~0.9 s | Cognitive path (slower under load) | "Gunshot, rear, far, unexplained" → `RearThreatProbability ↑` (0.35) ([stimulus-response-profiles](../02-perception/stimulus-response-profiles.md)) |
| ~0.9 s | Facts | Individual fact `RearThreatProbability`; squad fact `FlankRisk(south)` via report ([derived-facts](../03-memory-beliefs/derived-facts.md)) |
| ~1.5 s | Comms | Grom's callout "Shots from the rear!" (short, combat bark) |
| ~2.0 s | Squad HTN | Replan trigger `FlankRisk`: posts job `RearSecurity(south)`, maxClaimants 1 |
| ~2.1 s | Job board | Claimed by the member with lowest current engagement value (Rear-element rifleman). **Grom keeps his job** ([job-board-and-claims](../05-squads-factions/job-board-and-claims.md)) |
| ~2.5 s | TQS | Rifleman: `FindOverwatch(sector south)` |

The squad absorbs the surprise through one claimed job; nobody spins around.

---

## 7. Cross-section trace (Case B, t = 2.10 s)

```
[PERCEP] Grom inbox: Gunshot#4412 L=96dB floor=71dB SNR=25 sal=0.85 gain=0.15 S_eff=0.13 → NOTICE
[BELIEF] track#9 (unknown, rear, wedge az 186° ±10°, 60–180 m, conf 0.4)
[FACTS]  Grom.RearThreatProbability=0.35   Squad.FlankRisk(S)=0.42
[SQUAD]  replan trigger FlankRisk → method Combat.HoldAndFight + job RearSecurity(S) posted
[JOBS]   RearSecurity(S) max1: Vasya 0.61 (engaged 0.2), Grom 0.18 (engaged 0.9) → Vasya
[UTIL]   Grom: Engage(T#3) 0.71 (inertia +15%) | TakeCover 0.52 | DoJob(none)
```

---

## 8. Branches

| Branch | Trigger | Outcome |
|---|---|---|
| B1: second shot closer (40 m) | Proximity ↑, salience ↑ | S_eff crosses orient threshold → Grom glances (head only) while keeping aim |
| B2: bullet cracks past Grom | Startle override | Duck into cover immediately regardless of focus, suppression ↑, then orient |
| B3: teammate hit from behind | Unexplained casualty | Squad replans `Combat` with a two-front method; individual utility may turn Grom |
| B4: the shot was a friendly | Squad knowledge explains it | Salience × 0.1 ("explained") → no rear-security job |
| A1: shots keep coming from far (300 m), no approach | Habituation | Kostya's camp goes back to activities after ~30–60 s, arousal stays elevated |
| A2: front/back flip (5 %) | Error model | Kostya turns the wrong way first, head turn finds nothing, corrects within ~1 s |

---

## 9. What this demonstrates

- **Two-path perception:** reflexes are fast and bodily; cognition is slower and publishes facts.
- **Attention gating** makes focus matter: idle people react with their whole body; focused fighters only register.
- **Squad absorption:** surprises are handled by the job board, not by every individual.
- **No truth leak:** reactions are based on wedges with error, not the true shooter position.
- **Habituation and explanation** remove noise and friendly sounds from brain time.

---

## 10. Related tests

- Scenario `ShotBehind_IdleVsFocused` (32 seeds) ([scenario-dsl](../15-testing-quality/scenario-dsl.md)):
  - A: head turn within 0.5 s after arrival in ≥ 95 % of seeds.
  - B: **no body turn** in ≥ 95 % of seeds; `RearSecurity` job claimed within 3 s.
- Invariant: reflex never fires before arrival time + minimum reflex latency.
- Metamorphic: increasing FocusStrength never increases the chance of an orienting turn for out-of-cone stimuli.
- Property: explained (friendly) shots never create rear-security jobs.
