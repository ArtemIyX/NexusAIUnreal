---
title: Other stimuli
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - stimulus-bus.md
  - stimulus-response-profiles.md
related-adrs: []
---

# Other stimuli

## Purpose

Cover stimuli beyond plain sound/vision/smell that still go through the same bus and pipeline: damage, near-misses, communication, corpses, world change, light-only percepts, hazard signatures and social events.

## Responsibilities / Non-goals

**Responsibilities:** define each stimulus type, how it's perceived and what percept it produces.

**Non-goals:** the reactions themselves (response profiles, utility).

## Concepts

| Stimulus | Perceived via | Percept | Notes |
|---|---|---|---|
| **Damage** | Direct (body) | Rough direction from hit side + pain startle; `Damaged` event | Direction error by hit location; no shooter identity |
| **Near-miss / impact** | Hearing (crack, impact) + vision (dust, sparks) | Suppression, direction from trajectory (veteran) or impact side (rookie) | Bracketing for long-range (combat) |
| **Callouts** | Hearing (sound event with content) | Wedge from speaker position + content (contact, grenade, frag out, clear) | Range-limited, delayed, maskable; language/doctrine gate for enemy callouts |
| **Commands** | Hearing | Compliance input (morale docs) | "Drop it!", "Get lost!" |
| **Radio** | Radio channel (not propagation) | Squad/faction message with latency | Requires radio + operator |
| **Corpse found** | Vision of body | Strong unexplained percept → investigate, evidence for attribution | Also scent source (creatures) |
| **World change** (optional, guards) | Vision vs memory of post state | "Door was closed" percept | Change detection at assigned posts |
| **Light-only** | Vision (bright source) | Flashlight beam, muzzle flash, campfire, scope glint | Hypotheses without body |
| **Tracers** | Vision | Line back toward shooter area | |
| **Hazard signatures** | Any modality (from `HazardDef`) | Hazard track (Suspected/Known/Imminent) | Grenade bounce, fire crackle, detector beep, gas smell |
| **Social acts** | Vision/hearing classification | Social event for witness system | Robbery, execution, theft |
| **Swarm** | Aggregate sound + vision | **Area track** (moving region with density) | One percept per swarm, not per member |
| **Ground vibration** | Tremor sense | See special senses | |

## Data

```cpp
// Sketch
struct FDamageStimulus  { FEntityHandle Victim; FVector3f HitDirTruth; uint8 BodyPart; float Amount; uint8 DamageType; };
struct FCalloutPayload  { uint16 CalloutType; FVector3f SpeakerBelievedTargetDir; float SpeakerDistEstimate; uint32 SpeakerTrackRef; };
struct FSocialActPayload{ uint16 ActType; FEntityHandle ActorTruth; FEntityHandle VictimTruth; float Severity; };
```

Payloads ride in `FStimulusBatch::Payload` (see [stimulus-bus.md](stimulus-bus.md)).

## Runtime

- Damage: delivered directly to the victim's perception (no propagation), direction error by body part, triggers reflex band "startle".
- Callouts: listener converts the speaker's wedge into its own frame from the speaker's **believed** position; provenance recorded (prevents rumour echo).
- Corpses: corpse entities are vision targets with a special category; first sighting emits a high-salience percept.
- Social acts: classified with confidence; identity attribution from VisPair recognition stage or descriptor.

```cpp
// Sketch — damage perception (victim only, no propagation)
void OnDamage(const FDamageStimulus& D, FAgentCtx& C)
{
    const float Sigma = DamageDirSigma(D.BodyPart, C.Profile);
    const FVector3f Dir = RotateRandom(D.HitDirTruth, C.Rng(D), Sigma);    // truth only inside perception
    C.Reflex.Startle(Dir, /*bands*/ EReflex::Flinch | EReflex::Duck);
    C.Beliefs.AddDamagePercept(Dir, /*distance unknown*/ FFloatRange(5, 400), C.NowUs());
    C.Hfsm.RaiseEvents(EV_Damaged);
    C.Morale.OnEvent(EMoraleEvent::Wounded, D.Amount);
}
```

### Callout content conversion

```
listenerBelief.dir = Normalize( speakerBelievedPos + speakerTargetDir × speakerDistEstimate − listenerPos )
σ_listener = σ_speaker + σ(speaker position belief) + distance-class error
```

### Area tracks (swarms)

A swarm stimulus carries centroid, radius estimate and density; observers create one area track with polygonal hypothesis region. Area tracks are handled by area tactics (fire, grenades, retreat, close doors) rather than per-target engagement.

## Interfaces

- In: stimulus batches, snapshot, radio channel messages.
- Out: percepts, hazard tracks, social events (witness system), area tracks.

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| DamageDirSigma (torso) | deg | 30 | 10–60 |
| CalloutDelay (speech) | s | 0.8 | 0.4–1.5 |
| RadioLatency | s | 1.5 | 0.5–5 |
| CorpseSalience | salience | 0.9 | 0.6–1.0 |

## Budgets

Included in perception budgets; social classification is event-driven and rare.

## LOD

Far: damage, callouts (squad-level), corpses as squad events. Very far: region events and A-Life episodes.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Unknown payload type | Drop + log |
| Speaker position belief missing | Use listener-heard direction of the callout itself |
| Radio operator dead / no radio | Radio messages not sent; squads fall back to voice range |
| Corpse entity streamed out | Corpse record remains; re-sighting on stream-in still triggers percept once |
| Social act classification low confidence | Recorded as "suspicious act" without attribution |

### Additional parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| CalloutRange (shout) | m | 60 | 30–120 |
| CalloutRange (whisper) | m | 8 | 3–15 |
| SocialActMinConfidence | 0..1 | 0.5 | 0.3–0.8 |
| WorldChangeCheckInterval (guards) | s | 20 | 5–60 |

## Debugging

Callout lines speaker → listeners, social act classification labels, area track outlines for swarms.

## Tests & KPIs

- Callout reaches only listeners in audibility range; masked in heavy fire.
- Witness killed before reporting → no faction reputation change (social docs).
- Swarm produces one area track per observer, not N.
- Damage direction error distribution matches body-part σ (statistical test).
- Corpse first sighting triggers exactly one investigate response per squad.
- KPI: callout delivery rate in combat vs calm; social act misattribution rate (designed, non-zero).

## Modding

New callout types, social act types, swarm categories as data. Each callout type defines: loudness, range class, payload fields, which response facts it writes in listeners. Mods cannot inject damage or social stimuli directly; they come only from real game events.

## Open questions

- Enemy-language understanding per faction pair (data table) — confirm with design.

## See also

[stimulus-bus.md](stimulus-bus.md) · [special-senses.md](special-senses.md) · [../03-memory-beliefs/squad-knowledge-and-comms.md](../03-memory-beliefs/squad-knowledge-and-comms.md) · [../12-environment/](../12-environment/)
