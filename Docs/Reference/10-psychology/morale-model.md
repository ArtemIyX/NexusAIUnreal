---
title: Morale model
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../02-perception/perception-overview.md, ../03-memory-beliefs/memory-overview.md, ../04-decision/utility/utility-ai.md, ../04-decision/htn/squad-htn.md]
related-adrs: [adr-0004-dual-utility-selection]
---

# Morale model

## Purpose

Define the psychological state of human NPCs: how stress, fear, morale, anger and pain are computed, how they change from perceived events, how individual and squad morale interact, and how the result feeds every decision system. Morale decides **when a soldier stops fighting** and **how** (see [breakdowns.md](breakdowns.md)).

## Responsibilities / Non-goals

**Responsibilities**
- Per-agent psychological state at three time scales (traits, long-term, short-term).
- Squad morale, cohesion, leadership and contagion.
- Morale state machine with hysteresis (Steady → Shaken → Pinned / Wavering → Broken).
- Publishing facts for utility, HTN, aim, perception and barks.

**Non-goals**
- Player character psychology. The player uses its own camera/input/post-process systems. Both may share a `Psyche` ECS component (stress, fear, substances), but only NPC *decisions* are AI scope.
- Breakdown behaviours themselves ([breakdowns.md](breakdowns.md)).
- Creature courage ([../11-creatures/drives-and-courage.md](../11-creatures/drives-and-courage.md)) — same idea, separate model.

## Concepts

```
TRAITS (archetype + personality roll, near-permanent)
  Bravery, Discipline, Experience, Fanaticism, Temperament, Loyalty, Deceit, Cruelty, Greed
        │ modulate sensitivities
LONG-TERM (hours–days)
  Hardening, Trauma[type], Grudges[entity|faction], Bravado, Substance effects
        │ shift baselines
SHORT-TERM (seconds–minutes)
  Stress  — physiological arousal (aim, perception, reaction)
  Fear    — current threat appraisal
  Morale  — will to keep fighting
  Anger   — provocation, grudges, friends lost
  Pain    — wounds (maskable by painkillers)
        │
SQUAD
  SquadMorale, Cohesion, Leadership
```

**Stress ≠ Morale.** A veteran under heavy fire has high stress and high morale: shaky but fighting. A rookie whose friends died has low stress and broken morale: surrenders.

| | Stress | Morale |
|---|---|---|
| Raised/lowered by | Suppression, near misses, surprise, noise | Casualties, losing, isolation, fear of enemy |
| Affects | Aim error floor (inverted U), attention tunnelling, decision noise | Which options exist (push, hold, retreat, surrender, rout) |

## Data

```cpp
// Sketch
struct FPsycheTraits {            // cooked from PersonalityDef ranges + seeded roll
    float Bravery, Discipline, Experience, Fanaticism;
    float Temperament;            // 0 calm … 1 volatile
    float Loyalty, Deceit, Cruelty, Greed;
};

struct FPsycheShortTerm {
    float Stress, Fear, Morale, Anger, Pain;
    EMoraleState State;           // Steady, Shaken, Pinned, Wavering, Broken
    uint32 StateEnterTick;
    TStaticArray<FMoraleEvent, 16> ActiveEvents;  // decaying contributions
};

struct FMoraleEvent { uint16 Type; float Delta; float HalfLifeSec; uint32 Tick; uint32 Source; };

struct FSquadPsyche { float SquadMorale, Cohesion, Leadership; uint32 LeaderAgent; };
```

Assets: `PersonalityDef`, `MoraleProfile` (event deltas, decays, thresholds, contagion factors), `FactionPsychDoctrine` (fanaticism floor, rally ability).

## Runtime

### Morale computation

```
Morale = TraitBaseline(Bravery, Discipline, Experience)
       + LongTermModifiers(Hardening, Trauma, Bravado, Substances, GearConfidence)
       + Σ ActiveEvents (exponentially decayed)
       + Continuous(CohesionPull, ComradesNearby, InCover, DefendingHome)
```

Evaluated at 5 Hz staggered and immediately on morale events.

### Event table (perceived only — never truth)

| Event | ΔMorale | Scaled by |
|---|---|---|
| Teammate killed nearby (seen/heard) | −−− | Bond, distance, visibility, Discipline |
| Leader killed | −−−− | Cohesion, doctrine succession |
| Wounded | −− | Pain, Bravery |
| Sustained suppression | − (+stress) | Experience |
| Outnumbered (belief `EnemyCountEstimate`) | −− | Can be wrong (deception works) |
| Feared enemy recognised (reputation, legend) | −− before contact | Grudge converts to Anger |
| Ammo low / weapon jammed | − | |
| Exposed, no cover | − | |
| Outgunned (gear confidence) | − | [substances-and-gear.md](substances-and-gear.md) |
| Killed an enemy | ++ | Bravado |
| Enemy retreats / surrenders | ++ | |
| Reinforcements arrive / heard | +++ | |
| Leader rally | ++ | Leadership, comms |

### State machine with hysteresis

```
STEADY ⇄ SHAKEN ⇄ WAVERING → BROKEN → (breakdown outcome)
            ↓ suppression high
          PINNED (recovers when suppression decays)
```

Each state: enter threshold, exit threshold (enter − margin), minimum duration. No flicker.

### Squad morale and contagion

- `SquadMorale = cohesion-weighted mean(member morale) + Leadership + squad events`.
- Each member is pulled toward SquadMorale by `Cohesion × dt`.
- **Contagion** via perception: a routing/screaming member is a stimulus; witnesses take `ΔMorale = −k × (1 − Discipline) × proximity × visibility`.
- **Rally** verb by a Steady leader near shaken members, requires comms (sound or radio).
- **Compliance**: members accept squad jobs only if their state permits; refusals become squad fact `LowCompliance`.

## Interfaces

| Reads | Writes (facts) |
|---|---|
| Perception events, beliefs (EnemyCountEstimate, tracks), episodes, social memory (grudges), inventory (ammo), snapshot (health) | `MoraleState`, `Morale`, `Stress`, `Fear`, `Anger`, `SquadMorale`, `LowCompliance`, events `MoraleBroken`, `Pinned` |

Consumers: aim (stress), perception (attention), utility (bucket availability, considerations), squad HTN (`BreakContact`), attack tokens, barks, animation posture layers.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Shaken enter / exit | morale | 0.55 / 0.62 | 0.3–0.8 |
| Wavering enter / exit | morale | 0.35 / 0.42 | 0.2–0.6 |
| Broken enter | morale | 0.15 | 0.05–0.3 |
| Min state duration | s | 3 | 1–10 |
| Teammate-killed delta | morale | −0.25 | −0.5–0 |
| Leader-killed delta | morale | −0.4 | −0.7–0 |
| Event half-life (default) | s | 45 | 10–300 |
| Contagion factor k | — | 0.15 | 0–0.4 |
| Cohesion pull rate | /s | 0.05 | 0–0.2 |

## Budgets

≤ 3 µs per near agent per evaluation; squad update ≤ 10 µs per squad at 2 Hz. Memory ~200 B per agent.

## Failure modes & fallbacks

- Missing doctrine → defaults (no fanaticism floor, surrender allowed).
- Leader handle stale → leadership = 0 until succession.
- Event overflow (>16) → merge oldest same-type events.

## Debugging

Morale timeline per agent with annotated events ("teammate died −0.25"), state bands, squad contagion graph (who infected whom), compliance refusals.

## Tests & KPIs

- Leader killed before bandit squad → cascade rout within N s; military squad → rally within N s if second-in-command Steady.
- Property: Fanaticism above floor → state never reaches Broken outcomes Rout/Surrender.
- Metamorphic: higher Discipline → contagion never increases.
- KPIs: breakdown rate per faction, time pinned, rally success.

## Modding

Mods override `MoraleProfile`, `PersonalityDef`, `FactionPsychDoctrine`; new event types via data mapping from existing perception events; scripts may add low-rate morale modifiers (sandboxed).

## Open questions

- Should squads of mixed factions (temporary alliances) share squad morale?

## See also

[breakdowns.md](breakdowns.md), [intimidation-and-commands.md](intimidation-and-commands.md), [long-term-psychology.md](long-term-psychology.md), [substances-and-gear.md](substances-and-gear.md), [companions.md](companions.md)
