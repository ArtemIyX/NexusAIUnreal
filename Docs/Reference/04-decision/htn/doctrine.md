---
title: Doctrine
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [squad-htn.md, ../utility/personality-and-archetypes.md]
related-adrs: [adr-0003]
---

# Doctrine

## Purpose

Doctrine is the **faction-level data layer** on top of shared HTN domains and utility profiles: which methods a faction prefers, which it never uses, its thresholds, timers and rules (ROE, surrender, prisoners). Same domain + different doctrine = different faction behaviour.

## Responsibilities / Non-goals

- **Responsible for:** method weights/enables, thresholds, stalemate timers, ROE, surrender and prisoner rules, comms discipline, culture deltas on personality.
- **Not responsible for:** domain structure (domains), individual skill (archetypes).

## Concepts

| Doctrine area | Examples |
|---|---|
| Method preferences | Military: FixAndFlank 1.0, Bounding 1.0, BreakContact only at heavy losses. Bandits: Rush/Ambush high, BreakContact early |
| Method enables | Zealots: BreakContact disabled; no Surrender |
| Thresholds | Casualty % to break contact, ForceRatio to assault |
| Timers | Stalemate escalation (military: minutes; bandits: shorter) |
| ROE | Warning required? Warning shots? Fire on unknowns at night? |
| Range | Desired engagement band (default 30–150 m), long-range engagement allowed only for DMR roles |
| Comms | Quiet callouts during stack-up; radio availability |
| Surrender/prisoners | Accepts surrender, robs, ransoms, executes |
| Culture deltas | Personality shifts (Discipline, Aggression), activity sets, light discipline at night |

## Data

```cpp
// Sketch
USTRUCT() struct FDoctrineMethodRule { FName Method; float Weight = 1.f; bool bEnabled = true; };
UCLASS() class UAIDoctrine : public UDataAsset {
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere) TArray<FDoctrineMethodRule> Methods;
    UPROPERTY(EditAnywhere) float BreakContactCasualtyPct = 0.5f;
    UPROPERTY(EditAnywhere) float AssaultMinForceRatio = 1.5f;
    UPROPERTY(EditAnywhere) float StalemateEscalationSec = 180.f;
    UPROPERTY(EditAnywhere) FFloatRange EngagementBand = {30.f, 150.f};
    UPROPERTY(EditAnywhere) bool bRequireWarningBeforeFire = true;
    UPROPERTY(EditAnywhere) bool bAcceptsSurrender = true;
    UPROPERTY(EditAnywhere) EPrisonerPolicy PrisonerPolicy = EPrisonerPolicy::Hold;
    UPROPERTY(EditAnywhere) FPersonalityDelta CultureDelta;
    UPROPERTY(EditAnywhere) bool bQuietCommsInCQB = true;
};
```

### Examples

| Faction | Highlights |
|---|---|
| Military | Full procedures, observation halts, disciplined shifts, rally strong, arrests, quiet CQB comms |
| Stalkers | Simplified procedures, fewer halts, accept surrender, trade |
| Bandits | Ambush/rob, lax duty, short stalemate timer, break contact early, fake surrender possible |
| Zealots | No retreat/surrender, berserk-leaning, one warning in forbidden zones |
| Mutant packs | Pack domain doctrine: encircle radius, attack token count, abort losses |

## Runtime

Cooked into per-faction method weight tables and threshold constants read by sensors and method preconditions. Applied at planning time: `score(method) × doctrine weight`; disabled methods are skipped.

**Hard rules stay hard:** doctrine can't disable constraints like "no open-ground crossing in contact without smoke/superiority" or friendly-fire lanes (validator prevents).

## Interfaces

Read by squad HTN, sensors, morale (surrender acceptance), social escalation (ROE), daily life (culture).

## Parameters

See data asset fields; ranges declared per field.

## Budgets

Negligible.

## Failure modes & fallbacks

A doctrine disabling every method of a compound → cook error (fallback must stay enabled).

## Debugging

Squad inspector shows doctrine weight per method score.

## Tests & KPIs

- Same scenario across doctrines: behaviour differs in the intended direction (metamorphic).
- KPIs per faction: method usage distribution, break rate.

## Modding

Mods add factions/doctrines; validated against domains.

## Open questions

- Doctrine evolution over a playthrough (faction learning) — handled via learning hooks, not by editing doctrine.

## See also

`squad-htn.md`, `domains/*`, `../utility/personality-and-archetypes.md`
