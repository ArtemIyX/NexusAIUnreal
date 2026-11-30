---
title: Perception overview
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../01-core-runtime/ports-and-contracts.md
  - ../01-core-runtime/snapshot-and-commands.md
  - ../01-core-runtime/threading-and-frame-timeline.md
  - ../03-memory-beliefs/tracks.md
related-adrs:
  - ../00-overview/decisions/adr-0001-ports-and-async-tickets.md
  - ../00-overview/decisions/adr-0006-foliage-density-field.md
---

# Perception overview

## Purpose

Perception is the **only** AI system allowed to read ground truth. It turns world events and the body snapshot into **percepts** (with delay, error and uncertainty) and writes them into **beliefs**. Every decision layer (utility, HFSM, HTN, TQS, aim) reads beliefs only.

The design goal: AI that perceives like a human or animal (delayed, imperfect, attention-limited), scales to ~100 near agents plus ~500 far agents, and is fair and learnable for the player.

## Responsibilities / Non-goals

**Responsibilities**
- Consume stimuli from the stimulus bus (sound, light, smell, damage, special) and visibility from the ray scheduler.
- Propagate, receive, delay, classify and localize stimuli per listener/observer.
- Run the **two-path model**: fast reflex path (body only) and slower cognitive path (beliefs).
- Maintain attention state (arousal, focus, habituation) per agent.
- Publish percepts to the belief system and reflex commands to the body.

**Non-goals**
- Deciding what to do with a percept (that is utility/HFSM/HTN).
- Generating stimuli (ECS systems emit; see [stimulus-bus.md](stimulus-bus.md)).
- Owning physics or render data (accessed only through ports).

## Concepts

```
 WORLD (Flecs/ECS)                     PERCEPTION SERVICE (AI thread + shared workers)              BRAIN
 weapons, feet, doors, ──► 1. Stimulus bus (time-stamped, coalesced once, ordered)
 explosions, voices,           │
 hazards, lights               ▼
                          2. Propagation  (sound: dB model + horizon + portals; vision: ray scheduler)
                               │
                               ▼
                          3. Reception per listener/observer (noise floor, masking, inbox, FOV)
                               │
                               ▼
                          4. Sensory delay buffer (speed of sound + nerve/brain latency)
                      ┌────────┴─────────┐
                      ▼                  ▼
                5a. REFLEX path     5b. COGNITIVE path
                ~100–250 ms         ~300–1000 ms
                orient, flinch,     classify, localize with error,
                duck, head turn     associate with tracks, explain
                      │                  │
                      ▼                  ▼
                body commands     6. Beliefs (tracks, hypotheses) ──► facts for decision layers
```

| Concept | Meaning |
|---|---|
| Stimulus | A world event with truth fields (source, exact position). Only perception reads truth. |
| Percept | What one agent believes it perceived: category (maybe wrong), direction cone, distance range, confidence, time. |
| Reflex | Body-only response (head turn, flinch, crouch, weapon ready). Never changes plans. |
| Cognitive interpretation | Classification, localization, association to tracks, explanation (friendly/known). |
| Attention | Arousal, focus spotlight, cognitive load, habituation. Gates both paths. |
| VisPair | Per observer–target visibility record; single source of truth for detection and aiming. |

## Data

Per-agent perception state lives in AI-owned SoA pools (brain), keyed by generation-safe entity handle.

```cpp
// Sketch
struct FPerceptionAgentState {
    FAttentionState Attention;          // see attention-salience-reflexes.md
    FListenerState  Hearing;            // noise floor, hearing modifiers, inbox
    FObserverState  Vision;             // FOV zones, VisPair set, light adaptation
    FSmellState     Smell;              // nose sample, scent memory (creatures)
    FDelayBuffer    Delay;              // ring buffer of pending percepts, sorted by ready time
    uint16          ProfileId;          // cooked perception profile (species/archetype)
};
```

Profiles are cooked assets (`ListenerProfile`, `VisionProfile`, `AttentionProfile`, `SmellProfile`, `StimulusResponseProfile`) selected per archetype or species.

## Runtime

| Stage | Thread | Rate |
|---|---|---|
| Stimulus intake | AI thread | 60 Hz (per tick) |
| Sound propagation (event × listener) | Shared workers | 30 Hz batches |
| Vision candidates + ray scheduling | AI thread (select) + workers (rays, foliage march) | 30 Hz staggered |
| Smell puff sampling | Workers | 10–30 Hz |
| Delay buffer release | AI thread | 60 Hz |
| Reflex evaluation | AI thread | 60 Hz on released items |
| Cognitive interpretation | AI thread | 30 Hz staggered (half the agents per tick) |
| Belief publish | AI thread | on cognitive completion |

**Determinism:** all inputs (snapshot rows, stimuli, ticket results) are processed in a fixed order (sim time, then source id / ticket id). Error sampling uses per-(listener, event) seeds.

## Interfaces

**Inputs**
- Snapshot: positions, velocities, head/eye/muzzle pose, stance, light level, equipment flags.
- Stimulus bus events (see [stimulus-bus.md](stimulus-bus.md)).
- Physics port: batched rays (tickets). Own foliage density field.
- Environment: ambient conditions (light, fog, rain, wind, thunder) and hazard field layers.
- Room/portal graph and terrain horizon data (tactical data per tile).

**Outputs**
- Reflex commands: `LookAt`, `Flinch`, `Crouch`, `WeaponReady` + reflex event bits for HFSM.
- Percepts → belief system (tracks, hypotheses, hazard tracks).
- Derived facts (via beliefs) for decision layers.
- Trace records (dev).

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| CognitiveRateHz | Hz | 30 | 10–30 |
| ReflexLatencyBase | ms | 150 | 100–250 |
| CognitiveLatencyBase | ms | 450 | 300–1000 |
| MaxInboxNear | items | 16 | 8–16 |
| MaxInboxFar | items | 4 | 2–4 |
| RayBudgetMinSpec | rays/frame | 1500 | 500–3000 |

## Budgets

From [16-performance](../16-performance/): perception cognitive stage ≤ 0.6 ms avg / 1.0 ms peak on the AI thread; rays + foliage march ≤ 2.0 ms avg / 3.3 ms peak core-time on workers; sound propagation ≤ 0.2 / 0.4 ms core-time.

## LOD per tier

| Tier | Hearing | Vision | Smell | Reflexes |
|---|---|---|---|---|
| Near | Full: portals, error model, masking | Full VisPair, per-point rays, foliage march | Puff sampling, trails | Full (animated) |
| Far | Distance + horizon, inbox 2–4 | Squad-level centroid rays at 1–2 Hz | Direction only | State changes only |
| Very far | Region-level events ("gunfire in sector X") | Encounter probability | None | None |

## Weather and hazard modifiers

Perception reads ambient conditions and hazard fields directly (no per-agent cost):
- **Rain / storm / fire crackle** raise the environmental noise floor. Thunder spikes it.
- **Fog, smoke, gas** add optical density to the vision transmittance march (same math as foliage).
- **Darkness** lowers vision gain via the light probe; flashlights, muzzle flashes and fire light are strong multipliers.
- **Wind** drives smell puffs and slightly biases sound (louder downwind).

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Ray budget exhausted | Lower-priority pairs refresh later; engaged targets keep fairness floor |
| Inbox full | Drop least salient stimulus |
| Portal table missing (tile not refined) | Straight-line attenuation + wall loss estimate |
| Light probe unavailable | Use time-of-day ambient value |
| Stale entity handle | Drop percept binding; track keeps last belief |

## Debugging

Trace records: `Perception`, `BeliefUpdate`. Views: sound rings and portal paths, per-listener SNR/noise floor/salience/band, vision rays colour-coded, VisPair panel, attention spotlight, belief-vs-truth ghost. See [../14-tools/debugging/](../14-tools/debugging/).

## Tests & KPIs

- Unperceived stimuli never produce reactions (truth-leak guard).
- Reaction delays always respected (no reaction before `arrival + latency`).
- Determinism: same seed → same percepts.
- KPIs: detection time distributions by light/foliage/stance, hearing detection distance by weather, reflex vs cognitive latency histograms.

## Modding

Mods add stimulus categories, profiles, materials and response rules as data. No mod code in perception hot loops.

## Open questions

- Light probe resolution from the custom renderer (grid size, update rate).
- Exact far-tier visibility model for vehicles (none planned now).

## See also

[stimulus-bus.md](stimulus-bus.md) · [attention-salience-reflexes.md](attention-salience-reflexes.md) · [vision-detection-stages.md](vision-detection-stages.md) · [../03-memory-beliefs/tracks.md](../03-memory-beliefs/tracks.md) · [../07-combat/aim-model.md](../07-combat/aim-model.md)
