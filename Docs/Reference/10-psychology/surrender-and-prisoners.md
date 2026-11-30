---
title: Surrender and prisoners
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [breakdowns.md, intimidation-and-commands.md, ../09-alife-lod/lod-tiers-and-relevance.md, ../03-memory-beliefs/memory-overview.md]
related-adrs: []
---

# Surrender and prisoners

## Purpose

Specify what happens once someone surrenders — NPC to player, NPC to NPC, and **player to NPC** — including captivity, robbery, escort, hand-over, recruitment (temporary helpers), execution, fake surrender, escape attempts, A-Life prisoners and **real jail POIs** with an escape loop.

## Responsibilities / Non-goals

**Responsibilities**: captive state machine; captor behaviours; fake surrender rules; prisoner records and jail POIs in A-Life; player surrender outcomes by faction rules.
**Non-goals**: reputation spread (social/witness docs); jail level design (POI templates).

## Concepts

```
SURRENDERING  hands up, drop weapon (real world item), plead
     │ captor acknowledges
CAPTIVE       obeys commands (kneel, stay, follow, turn around), watches for opportunities
     ├─► ROBBED        inventory opened (player UI / AI loot verb)
     ├─► RELEASED      memory: fear / gratitude / grudge
     ├─► ESCORTED      follows captor; may attempt escape
     ├─► HANDED OVER   reward / ransom at base or trader
     ├─► RECRUITED     temporary helper (time/task limited, low loyalty)
     └─► EXECUTED      witnesses → reputation, "kills prisoners" flag
```

**Fake surrender** is rare and requires all of: Deceit above threshold, a weapon in reach (hidden sidearm/grenade or nearby), and an opportunity (captor not watching per the captive's own perception). Always telegraphed: eyes flick to weapon, hand twitches toward holster, nervous shifting.

## Data

```cpp
// Sketch
enum class ECaptiveState : uint8 { Surrendering, Captive, Escorted, Held, Released, Recruited };

struct FCaptiveRecord {
    uint32 Captive, Captor;           // entity or record ids
    uint16 CaptorFaction;
    ECaptiveState State;
    float  RecoveredMorale;           // rises when unattended
    uint32 HeldAtPoi; uint16 PrisonSlot;
    uint32 SinceTick;
};

struct FSurrenderRules {              // FactionPsychDoctrine section
    bool  AcceptsSurrender;
    float RobProbability, ExecuteProbability, RansomValue;
    bool  ArrestsToJail;              // military: escort to jail POI
    float GreedFactor, CrueltyFactor; // modulated by individual traits
};
```

## Runtime

### Captor behaviour (AI)

Squad HTN domain `HandleCaptive`: disarm (`CommandDropWeapon`), search (`LootTarget`), decide outcome by `FSurrenderRules` × individual Greed/Cruelty × grudges × witnesses present × player reputation; then escort/release/execute. One member claims `GuardCaptive` job (claims prevent everyone staring at the prisoner).

### Captive behaviour

Utility options in a **Captive bucket**: `Comply`, `Plead`, `AttemptEscape` (needs recovered morale + opportunity: captor distracted, cover nearby, friendly forces near), `BetrayCapture` (fake surrender rules). Escape is telegraphed (looking around, slowing).

### Opportunity check (captive's perception)

```cpp
// Sketch
bool CaptorNotWatching(const FAgentBeliefs& B, uint32 Captor) {
    const FTrack* T = B.FindTrack(Captor);
    return T && (!T->Flags.Has(ETrackFlag::AimingAtMe) && T->HeadAngleToMe > 60.f
              || T->Flags.Has(ETrackFlag::Reloading) || B.Facts.InCombatNearby);
}
```

### Player surrender to AI

Player triggers surrender (hands up, drop weapon). Captor faction rules decide:

| Faction type | Outcome |
|---|---|
| Bandits | Robbery (Greed decides how much), then release or kill (Cruelty, grudge, witnesses) |
| Military | Arrest → escort to **real jail POI**; confiscation; detention with escape loop |
| Zealots | No prisoners — surrender ignored |
| Neutral stalkers | "Get lost", maybe a fee |

### Jail POIs

- A-Life POI with **prison slots**, guard posts, patrol routes, cell checks (daily-life duty roster).
- Guards use human AI with alert levels; a missing prisoner triggers **hypothesis search** and `Lockdown` HTN domain.
- NPC prisoners occupy the same jails → breakouts can free them (they flee or join temporarily).
- Player escape loop: cell → opportunities (guard routine gaps, shift change, distractions) → stealth or fight out → recover confiscated gear (stash smart object).

### A-Life prisoners

Prisoner records at bases; faction goals: ransom exchanges via traders, rescue raids, executions (relations/morale consequences). These emit systemic tasks for the player.

### Recruits

Recruited prisoners become **temporary helpers**: companion model (softened, see [companions.md](companions.md)) with low Loyalty and a time/task limit; desert or betray if mistreated.

## Interfaces

Reads: commands, morale, beliefs, doctrine, reputation flags. Writes: captive records, social events (rob/release/execute/betray), episodes, A-Life goals (ransom/rescue), tasks.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Fake surrender Deceit threshold | — | 0.8 | 0.6–1 |
| Captive morale recovery | /s unattended | 0.01 | 0–0.05 |
| Escape attempt threshold | morale | 0.4 | 0.2–0.7 |
| Recruit helper duration | min | 30 | 5–180 |
| Jail cell check interval | min | 20 | 5–60 |

## Budgets

Captive agents cost like idle agents (≤ 15 µs). Jail POI AI follows daily-life budgets.

## Failure modes & fallbacks

- Captor dies → captive recovers morale quickly, flees or re-arms.
- No jail POI reachable → fine/confiscation fallback for military.

## Debugging

Captive inspector: state, opportunity checks, escape utility; jail panel: prisoners, guards, alert level.

## Tests & KPIs

- Fake surrender only with Deceit + weapon + opportunity, and tells always played first.
- Zealots never accept surrender.
- Player surrender to bandits: robbed per Greed, survives in most seeds unless grudge/high Cruelty.
- Jail: missing prisoner → search starts within N s.
- KPIs: surrender outcome distribution, escape success rate, fake-surrender frequency (rare).

## Modding

Surrender rules per faction in data; new captive outcomes via data + sandboxed scripts; jail POI templates moddable.

## Open questions

- Can the player bail out an NPC prisoner with money at the jail directly?

## See also

[breakdowns.md](breakdowns.md), [intimidation-and-commands.md](intimidation-and-commands.md), [companions.md](companions.md)
