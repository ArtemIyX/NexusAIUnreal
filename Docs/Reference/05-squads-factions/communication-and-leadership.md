---
title: Communication and leadership
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../02-perception/stimulus-bus.md
  - ../03-memory-beliefs/squad-knowledge-and-comms.md
  - squads-and-elements.md
related-adrs: []
---

# Communication and leadership

## Purpose

Orders and knowledge move through **callouts (sound events) and radio**, with delay, range and
masking. Squads are therefore not telepathic: the player can break coordination by killing the
radio operator, splitting members, or fighting loudly enough to mask callouts. Leadership
determines how fast a squad decides, rallies and recovers.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Callout types, content encoding (lossy wedges) | Voice line selection/audio (barks system) |
| Radio model (needs radio item, operator, latency) | Belief fusion maths (memory docs) |
| Order delivery and compliance hooks | |
| Leadership: rally, succession, confusion window | |

## Concepts

| Term | Meaning |
|---|---|
| Callout | Sound event with content: contact, grenade, reloading, moving, clear, frag out, cover me |
| Order | Job assignment delivered via callout or radio to a member |
| Radio | Item + operator; no propagation, has latency, range by equipment |
| Leadership | Leader trait + state (alive, steady, near) |
| Rally | Leader verb restoring morale of shaken members |

## Data

```cpp
// Sketch
struct FCalloutContent {
    ECalloutType Type;            // Contact, Grenade, Reloading, Moving, Clear, CoverMe, FragOut...
    uint8  DirBucket;             // 16 directions relative to speaker
    uint8  DistBucket;            // near/medium/far
    uint8  TargetKind;            // human, creature, vehicle, unknown
    uint32 SourceProvenance;      // original observer + tick (no echo double counting)
};
```

## Runtime

### Callouts

- Emitted as `FSoundEvent(Callout)` with content; loudness by doctrine (whisper during stack-up,
  shout in contact).
- Delivery = hearing pipeline: range, portals, **masking by gunfire**.
- Delay = speech duration + reaction time (~0.5–1.5 s).
- Receivers convert wedge into their frame from the speaker's **believed** position.
- Enemies (including player) hear callouts → they reveal positions (fair and readable).

### Radio

| Property | Rule |
|---|---|
| Requires | Radio item + conscious operator |
| Latency | 1–3 s (encode/speak) |
| Range | Equipment-based |
| Failure | Operator dead / jammed / item destroyed → squad loses radio links (platoon, faction) |
| Content | Same as callouts + squad reports (casualties, position, request support) |

### Orders and compliance

1. Squad HTN posts job → job board allocates claimant.
2. Claim becomes active for the member **only when the order is delivered** (callout heard or
   radio). Out of earshot → member continues individual utility.
3. Member compliance depends on morale state (see morale docs): wavering members refuse.

### Leadership

| Mechanism | Effect |
|---|---|
| Leader alive & steady & near | Morale contagion damped, faster replans |
| `Rally` verb | Callout + presence → morale + for shaken members in earshot |
| Leader killed | Confusion window (2–5 s), morale hit, succession by rank/experience |
| Doctrine | Military: fast succession, good rally. Bandits: slow, often scatter |

## Interfaces

| Direction | Data |
|---|---|
| In | Member beliefs (to publish), HTN orders, morale states |
| Out | Sound events (callouts), radio messages, squad picture updates, rally effects |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Callout reaction+speech delay | 0.8 s | 0.3–2 s |
| Whisper loudness | 45 dB | 30–60 |
| Shout loudness | 85 dB | 70–100 |
| Radio latency | 2 s | 0.5–5 s |
| Confusion window | 3 s | 1–8 s |
| Rally radius | 15 m | 5–40 m |

## Budgets

Callouts are ordinary sound events (coalesced per speaker): negligible beyond hearing costs.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Callout masked | Not delivered; member keeps acting on stale info |
| No radio | Squad independent from platoon |
| No leader & no succession | Members act individually; squad record persists |

## Debugging

Communication timeline: who said what, who received it (and when), who missed it (masked/out of
range). Provenance chains in squad picture.

## Tests & KPIs

- Scenario: heavy gunfire masks callout → distant member does not receive order.
- Scenario: radio operator killed → platoon coordination drops, squads go independent.
- KPI: order delivery latency distribution; rally success rate per doctrine.

## Modding

Callout types/content, doctrine loudness, radio equipment are data.

## Open questions

- Should enemies understand each other's language (e.g. "Frag out!") per faction? Default: only
  same-language factions; others classify as "shouting".

## See also

- [Squad knowledge and comms](../03-memory-beliefs/squad-knowledge-and-comms.md)
- [Platoon coordination](platoon-coordination.md)
- [Hearing propagation](../02-perception/hearing-propagation.md)
