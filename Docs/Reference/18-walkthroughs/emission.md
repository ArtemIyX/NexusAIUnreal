---
title: "Walkthrough: emission (blowout)"
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../12-environment/environment-overview.md
  - ../12-environment/hazard-framework.md
  - ../01-core-runtime/reservations-and-leases.md
  - ../09-alife-lod/economy-population-events.md
  - ../11-creatures/drives-and-courage.md
  - ../10-psychology/morale-model.md
  - ../09-alife-lod/tier-transitions.md
---

# Walkthrough: emission (blowout)

A regional emission: pre-warning, countdown, shelter competition with capacity reservations, creatures sensing it early, people caught outside, and the aftermath. Shows strategic hazards, urgency escalation, reservations at world scale, and A-Life integration ([emission-and-regional-events](../12-environment/emission-and-regional-events.md)).

---

## 1. Scenario setup

- **Region:** swamp + industrial area, 3 × 3 km.
- **Population in region:** 14 human squads (52 agents), 9 creature populations, the player.
- **Shelters (POIs with `Shelter` flag):**

| Shelter | Capacity | Owner | Doctrine |
|---|---|---|---|
| Pump station bunker | 12 | Duty | Allies only |
| Old tunnel | 20 | none | Neutral, first come |
| Factory basement | 8 | Bandits | Bandits; others at gunpoint |

- Emission timeline (`EmissionDef`, [hazard-framework](../12-environment/hazard-framework.md)): pre-warning 6 min, warning 4 min, imminent 1 min, emission 90 s.

---

## 2. Phase 1 — Pre-warning (T−11 min → T−5 min)

### Instinct ([drives-and-courage](../11-creatures/drives-and-courage.md))
- Creature species with `EmissionInstinct` sense it at T−11 min: Fear ↑, restlessness, **flee to lairs**.
- Their movement is a **signature** for observant humans: veterans notice "animals running" (perception → episode "animals restless").

### Humans
- Aware only via perception/knowledge:
  - Sky/sound changes (ambient condition stimuli, [ambient-conditions](../12-environment/ambient-conditions.md)) at T−8 min → veterans classify "emission coming" (knowledge skill); rookies don't.
  - Radio warnings at T−6 min → squads with radios know the countdown.
- `HazardTrack(Emission)`: TimeToEffect estimate with σ (veteran ±30 s, rookie unknown until radio).

---

## 3. Phase 2 — Warning (T−5 min → T−1 min)

### Utility escalation ([environment-overview](../12-environment/environment-overview.md))
```
SeekShelter: Needs bucket at T−5 min (0.4) → Combat bucket priority at T−2 min → Emergency at T−1 min
Key ratio: TimeToEffect / TimeToReachShelter
```

### Shelter choice (A-Life + TQS)
- Each squad scores shelters: distance (route ETA), capacity left (**reservation table**, [reservations-and-leases](../01-core-runtime/reservations-and-leases.md)), faction access, danger on route.
- **Reservations:** a squad claims N places with a lease; lease renews while travelling; expires if the squad dies or reroutes.

| t | Event |
|---|---|
| T−4:30 | Duty squads (3, 11 agents) reserve the bunker → 11/12 |
| T−4:00 | Stalker squads reserve the tunnel: 9/20, then 17/20 |
| T−3:10 | Bandits-2 (5) reserve the basement 5/8 |
| T−2:40 | Bandits-7 (4) find basement 5/8 + 4 = 9 > 8 → **reservation fails** → next: tunnel 17/20 + 4 = 21 > 20 → fails → **bunker** 11/12 (no access) → doctrine: **take by force?** |

### Emergent conflict
- Bandits-7 HTN: `SeizeShelter(tunnel)` vs `RiskOutside`: utility → seize (desperate, armed).
- Approach the tunnel → escalation ladder with stalkers inside → standoff → firefight at the tunnel mouth (T−1:50).
- Tunnel doctrine: neutral zone, but defenders protect their reserved places.

---

## 4. Phase 3 — Imminent (T−1 min → T)

- `SeekShelter` in Emergency bucket (top rank) — overrides combat for most agents (except berserk/fanatics, [breakdowns](../10-psychology/breakdowns.md)).
- Firefight at the tunnel collapses: both sides prioritize shelter. Bandits-7 survivors (2) flee to an industrial pipe room (not a shelter: risk).
- Player: uses the same capacity system; arrives at the tunnel at 18/20 → **gets in**.

---

## 5. Phase 4 — Emission (T → T+90 s)

- Agents outside: lethal damage over time + psi effects (phantoms, panic, [psi-and-phantoms](../11-creatures/psi-and-phantoms.md)). Caught agents with partial cover (pipe room) roll survival by protection (psi gear).
- Very far tier: statistical casualties per squad outside shelter (capped per event — anti-extinction, [economy-population-events](../09-alife-lod/economy-population-events.md)).
- Inside shelters: morale + stress events; trauma for some ([long-term-psychology](../10-psychology/long-term-psychology.md)); drinking/storytelling scenes afterwards ([scenes](../13-daily-life/scenes.md)).

---

## 6. Phase 5 — Aftermath (T+90 s → T+2 h)

| System | Effect |
|---|---|
| Hazards | New anomaly instances spawned; old ones moved (world graph updated) |
| A-Life goals | Opportunity: `ArtifactSearch` goals spike (new artifacts) |
| Creatures | Some species frenzy for 10 min (aggression ↑), then return to normal |
| Corpses | Records with inventory → scavengers (creatures + stalkers) attracted |
| Reservations | All shelter leases released at T+90 s |
| Memory | Episodes "emission at swamp", trauma for survivors outside, grudges (Bandits-7 vs tunnel stalkers) |
| Population | Inflow continues (new stalkers arrive at entry points) |

---

## 7. Cross-section trace (T−2:40)

```
[EMISSION] region Swamp: state WARNING, TTE 160 s
[SQUAD]    Bandits-7: SeekShelter score 0.84 (Combat bucket), TTE/TTReach: basement 3.1, tunnel 2.2, bunker 1.6
[RESERVE]  basement: 5/8 held (Bandits-2 lease 12 s)  → request 4 → FAIL (capacity)
           tunnel:  17/20 held                          → request 4 → FAIL
           bunker:  11/12 held, access Duty-only        → FAIL (access)
[HTN]      Bandits-7: methods SeizeShelter(tunnel) 0.61 | RiskOutside 0.22 | SeekPartialCover 0.48
[BELIEF]   Bandits-7 knows tunnel occupants: 3 tracks (from scouting)
```

---

## 8. Branches

| Branch | Outcome |
|---|---|
| Player helps bandits seize the tunnel | Reputation changes with stalkers (witnessed) |
| Rookie squad without radio and no veteran | Unaware until imminent sky change → too late → casualties |
| Duty truce doctrine | Duty admits allies of allies; capacity still enforced |
| Player's shelter full | Player must find partial cover or fight for a place |

---

## 9. What this demonstrates

- Strategic hazard with escalating urgency through dual-utility buckets.
- Awareness via instinct, perception, knowledge and radio — not automatic.
- World-scale **reservations** with capacity, access rules and leases → emergent fights.
- Consistent behaviour across tiers (statistical very-far casualties, capped; [tier-transitions](../09-alife-lod/tier-transitions.md)).
- Aftermath feeding A-Life: anomalies, artifacts, scavengers, memories.

---

## 10. Related tests

- Invariant: shelter occupancy never exceeds capacity (property test over random arrival orders).
- Scenario: all aware agents with a reachable shelter reach it or die; none stays idle outside.
- Scenario: creatures with instinct begin fleeing before humans receive radio warnings.
- KPI: shelter fights per emission; casualties per emission within band; no faction extinct globally ([kpi-catalogue](../15-testing-quality/kpi-catalogue.md)).
- Invariant: every shelter lease is released at emission end, or when its holder dies or reroutes.
- Scenario: a rookie squad without a radio or a veteran becomes aware no earlier than the imminent sky change.
- Perf: 2,000 agents seeking shelter at once keep the AI tick p99 within budget ([scheduler-and-budgets](../01-core-runtime/scheduler-and-budgets.md)).
