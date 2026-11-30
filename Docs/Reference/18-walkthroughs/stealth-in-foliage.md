---
title: "Walkthrough: stealth in foliage"
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../02-perception/vision-candidates-and-rays.md
  - ../02-perception/vision-foliage-density.md
  - ../02-perception/vision-detection-stages.md
  - ../03-memory-beliefs/navmesh-particle-filter.md
  - ../07-combat/aim-model.md
  - ../06-spatial-reasoning/tqs/tqs-overview.md
---

# Walkthrough: stealth in foliage

The player sneaks past a bandit post using bushes, then fires from inside a bush. Shows the foliage density field, detection stages, suspicion tracks, and why a bush is concealment but not invisibility.

---

## 1. Scenario setup

- **Time:** dusk (light level 0.35).
- **Bandit post:** two bandits on a dirt road junction.
  - "Shpala" (Rookie, lazy, 1 h into a guard shift — vigilance decayed, [duty-rosters](../13-daily-life/duty-rosters.md)).
  - "Gvozd" (Average, smoking at a barrel).
- **Terrain:** field with scattered bushes (σ ≈ 4–6 per metre, baked from leaf cards) and a dense hedge 25 m from the post.
- **Player:** crouch-walking, dark outfit, suppressed AK.

All times relative to the player entering Shpala's view range (t = 0).

---

## 2. Phase 1 — Approach (t = 0 → 40 s)

### Candidates ([vision-candidates-and-rays](../02-perception/vision-candidates-and-rays.md))
- View range at dusk = base × LightFactor 0.6 → player is a candidate for both bandits from ~90 m.
- FOV zone: player in Shpala's peripheral zone (~70°), Gvozd's central zone at first, then behind him.

### Ray scheduler
- Candidate, never seen → **2–5 Hz**, chest + head points.
- Budget fine (quiet scene).

### Visibility ([vision-foliage-density](../02-perception/vision-foliage-density.md))
```
T_point = SolidHit ? 0 : exp(−Σ σ_i · dl_i)
```
| Player position | Foliage along ray | T (chest) | V (weighted) |
|---|---|---|---|
| Open field, 80 m | 0 | 1.0 | 0.85 |
| Behind thin bush edge (0.2 m) | σ 5 × 0.2 | 0.37 | 0.30 |
| Inside dense hedge (1.2 m) | σ 5 × 1.2 | 0.002 | 0.02 |

### Detection accumulator ([vision-detection-stages](../02-perception/vision-detection-stages.md))
```
gain = AngularSize × V × Contrast(dusk, dark outfit) × Motion(crouch-walk) × FovZone × AttentionGain × Skill × (1−Fatigue)
```
- Open field 80 m, peripheral, slow movement: gain ≈ 0.02/s → stays under Glimpse (0.15) **as long as exposure is short**.
- The player moves bush to bush; accumulator decays between exposures.

### Mistake at t ≈ 28 s
The player crosses 6 m of open ground at a jog. Motion in periphery ×3 → gain 0.09/s for 2 s → accumulator 0.18 → **Glimpse** for Shpala.

---

## 3. Phase 2 — Glimpse and suspicion (t = 28 → 45 s)

| t | System | What happens |
|---|---|---|
| 28.2 s | Reflex | Glimpse → head turns toward it (eyes → fovea, gain ↑) ([attention-salience-reflexes](../02-perception/attention-salience-reflexes.md)) |
| 28.5 s | Vision | Player already in the hedge: V 0.02 → gain ≈ 0 |
| 29.0 s | Beliefs | Glimpse alone doesn't reach Noticed; **suspicion track** created (wide particles around the hedge) ([navmesh-particle-filter](../03-memory-beliefs/navmesh-particle-filter.md)) |
| 29.5 s | Bark | Shpala: "Huh? ...Gvozd, did you see something?" (player gets feedback) |
| 30 s | Utility | Shpala: `Investigate(track)` 0.38 vs `GuardPost` 0.44 (lazy, inertia) → stays, keeps looking ([utility-ai](../04-decision/utility/utility-ai.md)) |
| 30–45 s | Vision | Shpala's head fixed on the hedge (attention gain inside focus ×1.45), player motionless → gain stays ~0 |
| 45 s | Decay | Suspicion decays slowly; track not forgotten ([tracks](../03-memory-beliefs/tracks.md)) |

**Repeated suspicion escalates:** if the player is glimpsed in the same area again within ~2 min, Shpala reaches Noticed and the squad posts `Investigate`.

---

## 4. Phase 3 — Shooting from the hedge (t = 60 s)

The player shoots Gvozd (suppressed AK, 25 m). Gvozd dies.

### Stimuli
| Signature | Through foliage | Perceived by Shpala |
|---|---|---|
| Suppressed shot sound | Not affected | Yes: SNR moderate; distance **overestimated** (suppressor) ([sound-localization-error](../02-perception/sound-localization-error.md)) |
| Muzzle flash (suppressed: small) | σ × 0.3 for bright light | Faint, in fovea (he was watching the hedge!) → visual percept "flash in hedge" |
| Gvozd falls, death sound | — | Yes |
| Bush shaking from recoil/motion | Motion in foliage percept | Yes |

### Beliefs (t ≈ 60.6 s)
- New hostile track, particles concentrated **inside the hedge** (flash + sound wedge + prior suspicion area).
- VisPair for the player: points T ≈ 0.002 → **no body points visible**.

### Aim gating ([aim-model](../07-combat/aim-model.md))
```
CanAimedFire(player): Stage >= Identified? NO (Noticed via flash)  → aimed fire forbidden
                      visible points?        NO                     → no bone targeting
→ allowed: SuppressiveFire(hypothesis area) / ThrowGrenade / reposition
```

### Morale and utility (Shpala, rookie, alone now) ([morale-model](../10-psychology/morale-model.md))
- Teammate killed nearby: morale −−− → **Shaken → Wavering**.
- Options:
  - `SuppressiveFire(hedge)` 0.55 (wide spread, recon by fire)
  - `TakeCover` 0.62 → chosen first
  - `FindViewpoint` (TQS: candidate positions with **lower optical depth** to the hypothesis) 0.40
  - `Rout` (if morale breaks) — rookie, alone, low discipline

---

## 5. Phase 4 — Outcomes

### Branch A — Shpala recons by fire
- From cover, bursts into the hedge with wide spread (no bone targeting). Some rounds pass through foliage near the player (physical misses, suppression on the player).
- The player relocates inside the hedge → **motion in foliage** percept → particles shift.

### Branch B — Shpala looks for a viewpoint
- TQS `FindViewpoint(hedge hypotheses)` ([tqs-overview](../06-spatial-reasoning/tqs/tqs-overview.md)): score = foliage transmittance toward the strongest mode + cover + distance.
- Moves 15 m east, where the hedge is thin (σ path 0.4 m) → player T ≈ 0.13 → Glimpse → Noticed.

### Branch C — Shpala breaks
- Morale broken + escape route exists → **Rout** ([breakdowns](../10-psychology/breakdowns.md)): runs toward the bandit camp, shouting. Later reports "someone in the hedge by the junction" → faction intel, danger map, possibly a revenge goal.

### Branch D — Shpala calls for help on the radio (if he has one)
- Camp squad dispatched (A-Life goal), arrives in ~2 min, uses `CordonAndSearch` with hypothesis search around the hedge.

---

## 6. Cross-section trace (t = 60.8 s)

```
[PERCEP] Shpala: SuppressedShot#77 SNR 18 dB dist est 60–140 m (true 25 m, suppressor bias)
         Light#78 muzzle flash, foliage T(flash)=0.41 (σ×0.3), fovea → Noticed
[VIS]    VisPair(player): head T=0.003 chest T=0.002 legs T=0.01 V=0.004 Stage=Noticed
[BELIEF] track#12 hostile, 31 particles in hedge cells (0.78), 9 around (0.22)
[AIM]    CanAimedFire=0 (no visible points) → SuppressiveFire allowed, spread 6°
[MORALE] Shpala: TeammateKilled(−0.35) → Wavering (0.29)
[UTIL]   TakeCover 0.62 | SuppressiveFire 0.55 | FindViewpoint 0.40 | Rout 0.31
```

---

## 7. What this demonstrates

- **Continuous concealment:** transmittance, not bush spheres.
- **Stealth works through low gain**, but Glimpse/Noticed create feedback (head turns, barks) and suspicion tracks — the AI doesn't forget instantly.
- **Shooting from foliage has consequences** via flash, sound and motion, without letting the AI headshot an invisible target.
- **One VisPair record** gates both detection and aiming.
- **Foliage-aware tactics:** recon by fire, finding a better viewpoint.

---

## 8. Related tests

- Property: no aimed shot when all body points have T < 0.3 (aim gating).
- Scenario `HedgeShooter` (64 seeds): Shpala never achieves `Identified` while the player stays motionless inside the hedge with σ·dl > 4.
- Scenario: a jog across open ground at 30 m in periphery triggers Glimpse in ≥ 80 % of seeds; crouch-walk in ≤ 20 %.
- Invariant: suspicion tracks decay but are not deleted within the configured memory time.
- Metamorphic: more foliage density never decreases detection time ([test-strategy](../15-testing-quality/test-strategy.md)).
