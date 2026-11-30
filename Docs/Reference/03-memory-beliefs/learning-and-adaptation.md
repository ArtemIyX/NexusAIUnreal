---
title: Learning and adaptation
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [episodic-spatial-social.md, squad-knowledge-and-comms.md, ../04-decision/utility/utility-ai.md]
related-adrs: [adr-0004-dual-utility-selection]
---

# Learning and adaptation

## Purpose

AI learns the player's habits and adapts tactics — within a fight, per individual survivor, and per faction — using **explicit statistics**, **bounded** and **readable**. Learning changes tactics, never skill.

## Decisions (from design interview)

| Topic | Decision |
|---|---|
| Scopes | Within a fight, per faction (persistent), per individual |
| Learned | Combat habits, movement & routes, loadout, stealth & tricks |
| Technique | Explicit statistics |
| Limits | Bounded + readable |

## Responsibilities / Non-goals

**Responsible:** observations, profiles, tendencies, hooks with caps, budget, decay, readability signals.

**Not responsible:** aim skill, reaction time, perception accuracy, fairness constraints — **never modified by learning**.

## Concepts

### Principles

1. Learn only from what was **perceived** (no survivors → faction learns nothing).
2. Explicit, explainable statistics.
3. Learning changes priors, weights, method choices, placements, loadouts — never skill.
4. Bounded: per-hook caps + total budget.
5. Forgetting; faster when player changes style.
6. Every counter has a designed weakness.
7. Readable through behaviour, barks, rumours.

### Pipeline

```
Perception / beliefs / witnessed events (attributed to identity or descriptor)
   → OBSERVATIONS (typed, featured)
   → PROFILES (decayed stats per scope)
   → TENDENCIES (estimate + confidence)
   → HOOKS (bounded modifiers into existing systems)
   → READABILITY (barks, rumours, visible behaviour/gear)
```

### Observations

| Category | Features |
|---|---|
| Engagement | Opening range, firing position type (elevated, building, foliage, open), time of day |
| Peeking | Side, height, interval, same spot vs new |
| Relocation | Stays vs moves after firing (distance, time) |
| Manoeuvre | Flank direction, width, rush vs hold |
| Explosives | When, distance, cooking |
| Range preference | Sniping / medium / CQB |
| Routes & times | World-graph edges, hours, rest/stash locations (when discovered) |
| Loadout | Armor class, weapon class/caliber, suppressor, NVG (at Recognized) |
| Stealth & tricks | Stealth kills (evidence), decoys (discovered), bait traps, disguise revealed, framing discovered, anomaly luring |

### Scopes

| Scope | Lives in | Fed by | Half-life | Weight |
|---|---|---|---|---|
| Fight | Squad blackboard | All members now | Minutes | Highest in fight |
| Individual | Agent record (survivors, legends) | Own encounters | Days | Medium; "cunning" legends learn faster, cap higher |
| Faction | Faction intel | **Reported** observations (witness spread) | Days–weeks | Baseline |

Per player, or per **descriptor** until identity known (merge on identification). Co-op: per-player + group profile. Cross-faction rumours: weak low-confidence copy.

## Data

```cpp
// Sketch
struct FTendencyBeta  { float Alpha = 1, Beta = 1; };          // binary tendencies
struct FTendencyHist  { float Bins[8] = {}; };                 // distributions
struct FRouteUsage    { TSparseArray<float> EdgeWeight; };      // world-graph edges

struct FPlayerProfile {
    uint32 Subject;                 // player handle or descriptor id
    FTendencyBeta PeekLeft, PeekHigh, Relocates, Rusher, PrefersElevated, PrefersBuildings,
                  FlankLeft, NightActive, UsesDecoys, UsesBait, UsesDisguise, LuresAnomalies;
    FTendencyHist RangeBand, PeekInterval, ExplosiveSituation;
    FRouteUsage   Routes;
    FTendencyHist LoadoutArmor, LoadoutWeapon;
    uint32        LastUpdateTick;
};

inline float Confidence(const FTendencyBeta& T) { return 1.f - 1.f / (1.f + 0.25f * (T.Alpha + T.Beta - 2.f)); }
inline float Mean(const FTendencyBeta& T)       { return T.Alpha / (T.Alpha + T.Beta); }

inline void Observe(FTendencyBeta& T, bool bTrue, float DecayFactor, float ContradictBoost) {
    T.Alpha *= DecayFactor; T.Beta *= DecayFactor;                // time decay
    if (bTrue) { T.Alpha += 1; T.Beta *= ContradictBoost; }       // faster forgetting of opposite
    else       { T.Beta  += 1; T.Alpha *= ContradictBoost; }
}
```

A few hundred floats per player per faction; saved.

## Runtime

### Hooks (bounded)

Modifier = `clamp(Strength × (Mean − 0.5) × 2, −Cap, +Cap) × Confidence`, active only when `Confidence ≥ MinConfidence`.

| Tendency | Counter (hook target) | Designed weakness |
|---|---|---|
| Peek bias | Held-angle / pre-aim weights, reappearance points | Other side; cap guarantees coverage |
| Camper | Siege, grenade, flank ↑; exit cordon; longer patience | Relocate |
| Shoot-and-move | Particle prior along relocation routes; wider reappearance coverage | Stay put once |
| Sniper | Counter-sniper earlier; stricter open-ground; DMR in hunting squads; smoke ↑ | Close distance (DMR squads weak in CQB) |
| Rusher | Defensive ambush, held angles, feint retreats, CQB loadouts | Be patient |
| Elevated/buildings | Scan-point weights on windows/roofs; CordonAndSearch/Siege ↑ | Ground positions |
| Flank side | Security jobs weighted to that side; rear security earlier | Flank other side |
| Explosives | Spacing ↑; attention prior to throw signatures after you go quiet (no detection of unseen grenades) | Fewer explosives |
| Night activity | Night patrols, NVG allocation (resource-limited), light discipline | Daytime ops |
| Routes | Ambushes/patrols on frequent routes (A-Life); stash raids if found | Change routes |
| Loadout | Counter-gear from economy (AP vs armor, DMRs, suppressors), resource-limited | Switch loadout |
| Decoys | Isolated single sounds → cautious investigation with overwatch | Real pressure |
| Bait | Lower trust in unattended loot, scouting | Bait less |
| Disguise | More hails on that faction outfit in area | Other/no disguise |
| Anomaly luring | Route probing near anomalies when chasing | Use their slowness |

**Total budget:** Σ|modifiers| per squad and per faction ≤ `TotalAdaptationBudget`; scale down proportionally. Exploration stays (weighted random selection).

### Within-fight loop

Squad accumulates fight-scope stats; after 2–3 consistent observations (confidence threshold) hooks activate for this fight; barks announce ("He keeps peeking left!"). End of fight: survivors compress into individual profiles and report to faction (witness path).

### Faction loop

Reported observations → faction profile → A-Life decisions: hunt-the-player goals with counter-loadouts, route ambushes, region avoidance (fear) or reinforcement (grudge), patrol schedules matched to the player's active hours.

## Interfaces

| System | Reads via |
|---|---|
| Particle filter | Motion priors |
| TQS | Weights (held angles, scan points, ambush placement, security sectors) |
| Squad HTN | Method score modifiers |
| Utility | Considerations (window caution, decoy suspicion) |
| Attention | Signature priors |
| A-Life | Hunt goals, ambush placement, schedules, loadouts |
| Economy | Counter-gear availability |
| Barks/rumours | Readability lines |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| `HalfLife.Fight` | 10 min | 2–30 min |
| `HalfLife.Individual` | 3 days | 1–14 days |
| `HalfLife.Faction` | 7 days | 1–30 days |
| `MinConfidence` | 0.5 | 0.3–0.8 |
| `ContradictBoost` | 0.85 | 0.6–1.0 |
| `Cap.PreAimBias` | +30% | 10–50% |
| `Cap.MethodScore` | ±0.2 | 0.05–0.3 |
| `TotalAdaptationBudget` | 1.0 | 0.5–2.0 |
| `DifficultyScale` (optional) | 1.0 | 0–1.5 |

## Budgets

Event-driven updates; inference cached; ≤ 0.05 ms/tick.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Too few observations | No adaptation (confidence gate) |
| Profile corrupted/out of range | Reset to prior, log |
| Hooks stacking | Total budget scaling |

## Debugging

Profile inspector (per player / faction / squad / individual): tendencies + confidence + backing observations (provenance), active hook modifiers, timeline; "why this ambush here?" link from A-Life placement to route habits.

## Tests & KPIs

- Metamorphic: 80% left peeks → left pre-aim weight ↑ but ≤ cap; right still covered.
- Style switch → old adaptation below threshold within N engagements.
- No survivors → faction profile unchanged.
- Truth guard: only perceived actions recorded.
- Property: total budget never exceeded.
- Economy: counter-loadouts ≤ faction resources.
- Determinism: same observation stream → same profile.
- KPIs: player win rate band over playthrough (must not collapse), time to detect style change, counterability success rate, adaptation-bark rate.

## Modding

Hook caps, half-lives, observation weights in `LearningProfile`; mods can add tendencies via data + derived observation rules; no truth access.

## Open questions

- Should profiles carry across new game+ / world seeds? Default: no.

## See also

[derived-facts.md](derived-facts.md) · [navmesh-particle-filter.md](navmesh-particle-filter.md) · [episodic-spatial-social.md](episodic-spatial-social.md) · `09-alife-lod/`
