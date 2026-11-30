---
title: Intimidation and voice commands
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [morale-model.md, ../02-perception/hearing-propagation.md, ../03-memory-beliefs/memory-overview.md]
related-adrs: []
---

# Intimidation and voice commands

## Purpose

Let threat and contextual commands ("Drop it!", "Hands up!", "Get down!", "Freeze!", "Get lost!") change NPC behaviour through a compliance check. The same system lets NPCs command the player and each other (robberies, arrests).

## Responsibilities / Non-goals

**Responsibilities**: implicit threat → fear; command delivery as sound events; addressee selection; compliance scoring; escalation; AI using commands.
**Non-goals**: dialogue trees; reputation spread.

## Concepts

- **Implicit threat**: being aimed at (from VisPair + enemy aim direction), flanked, leader killed, warning shots near, flashbang, explosions, attacker reputation.
- **Command**: a **sound event with content**, heard through normal hearing (range, masking, portals). Cannot command someone who cannot hear.
- **Compliance**: comply / hesitate / defy / fake-comply (rare).
- **Escalation combos**: aim + command + warning shot ≫ command alone.

## Data

```cpp
// Sketch
enum class ECommand : uint8 { DropWeapon, HandsUp, GetDown, Freeze, GetLost, DropItems, Follow, Kneel };

struct FCommandEvent : FSoundEvent {   // emitted into stimulus bus
    ECommand  Command;
    uint32    Addressee;               // optional explicit target (aimed at)
    uint8     Repetition;              // escalation counter
};

struct FCommandDef {                   // asset
    ECommand Command;
    float    BaseCompliance;
    TArray<FComplianceModifier> Modifiers;
    FName    ResponseSubtree;          // HFSM subtree on comply
};
```

## Runtime

### Addressee

Explicit (aimed at / looked at), else nearest hostile or neutral in front within audibility.

### Compliance score

```
Comply = Fear(threat from commander: aiming at me, distance, gear, numbers, reputation)
       × (1 − StateResistance)        // Steady resists; Wavering/Broken complies
       × Personality(stubborn, fanatic, deceitful)
       × Doctrine(may surrender? punished by own faction?)
       × SquadPresence(alone ↑, leader watching ↓)
       × Escalation(repetition, recent warning shot)
```

Outcome thresholds: `> 0.6` comply, `0.35–0.6` hesitate (bark, slow reaction; repeat command raises score), `< 0.35` defy (reach for weapon → threat cue), fake-comply if Deceit rules met.

```cpp
// Sketch
ECommandResponse EvaluateCommand(const FCommandEvent& E, FAgentCtx& C) {
    const float Threat = C.Beliefs.ThreatFrom(E.Source);            // beliefs only
    float S = Threat * (1.f - ResistanceOf(C.Psyche.State))
            * C.Traits.StubbornMul * C.Doctrine.SurrenderMul
            * SquadPresenceMul(C) * (1.f + 0.2f * E.Repetition + C.RecentWarningShot * 0.3f);
    if (S > 0.6f) return CanFakeComply(C) ? ECommandResponse::FakeComply : ECommandResponse::Comply;
    if (S > 0.35f) return ECommandResponse::Hesitate;
    return ECommandResponse::Defy;
}
```

### Responses

Each command maps to a response subtree (drop weapon via inventory command → real world item; hands up loop; lie down; leave area). Complying shifts the agent toward Surrender/Captive ([surrender-and-prisoners.md](surrender-and-prisoners.md)).

### AI uses commands

Bandit hold-ups ("Drop your stuff!"), military arrests ("Weapons down!"), squad leaders to captives. Player receives them as real sound events and can comply or resist.

## Interfaces

Reads: hearing percepts, beliefs (threat), morale, doctrine. Writes: HFSM events, morale deltas (fear), captive state, social events.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Comply threshold | — | 0.6 | 0.4–0.8 |
| Hesitate threshold | — | 0.35 | 0.2–0.5 |
| Repetition bonus | per repeat | 0.2 | 0–0.4 |
| Warning shot bonus | — | 0.3 | 0–0.5 |
| Command audible range | m | 25 | 10–50 |

## Budgets

Command evaluation ≤ 5 µs per addressee; commands are rare events.

## Failure modes & fallbacks

- Addressee ambiguous → nearest in front.
- Command masked by gunfire → not heard (intended).

## Debugging

Compliance breakdown panel per command (each factor), escalation counter, response chosen.

## Tests & KPIs

- Metamorphic: aim + command + warning shot ≥ command alone in compliance rate.
- Commands not heard (masked) produce no response.
- KPIs: compliance rate by state/faction, escalation steps to comply.

## Modding

New commands via `CommandDef` + response subtree; compliance modifiers in data.

## Open questions

- Gesture-only commands (silent, visual) for stealth hold-ups?

## See also

[morale-model.md](morale-model.md), [surrender-and-prisoners.md](surrender-and-prisoners.md)
