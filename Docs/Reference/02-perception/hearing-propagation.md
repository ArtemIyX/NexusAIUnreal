---
title: Hearing — propagation
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - stimulus-bus.md
  - ../06-spatial-reasoning/cqb-room-portal-graph.md
  - ../06-spatial-reasoning/tactical-data-generation.md
related-adrs: []
---

# Hearing — propagation

## Purpose

Compute how loud each sound is at each potential listener, from where it seems to come, and when it arrives — cheaply, without ray spam, for outdoor terrain, buildings, tunnels and mixed spaces.

## Responsibilities / Non-goals

**Responsibilities:** loudness model, terrain occlusion, room/portal propagation, through-wall transmission, speed-of-sound arrival time, supersonic crack, listener candidate selection.

**Non-goals:** what a listener can hear given its noise floor (see [hearing-reception-masking.md](hearing-reception-masking.md)); localization error (see [sound-localization-error.md](sound-localization-error.md)); audio playback.

## Concepts

### Loudness model

```
L(r) = L1m − 20·log10(r) − absorption(band)·r − groundEffect − occlusion
```

- `20·log10(r)` — inverse-square spreading.
- `absorption(band)` — atmospheric loss: High band dies fastest, Low band carries.
- Every category has a hard `MaxRange` (unsuppressed rifle ~1500 m, suppressed ~150–250 m, footsteps 15–40 m by surface/gait).

### Outdoors: terrain occlusion in O(1)

Reuse terrain horizon data (16 horizon angles per terrain cell):
- If the listener is below its horizon toward the source, subtract a band-dependent diffraction loss.
- Forest density along the path (coarse cell data) adds a small loss.
- Near tier only, optionally **one** ray for large buildings.

### Indoors: portal graph

```
Source room ──door(open, −3 dB)──► Corridor ──door(closed, −20 dB)──► Listener room
                       └──window(−6 dB)──► Outside
```

- Sound travels through portals. Attenuation = sum of segment distances + portal losses.
- **Through-wall** direct path minus wall material loss (loud sounds only).
- **Perceived direction = last portal**, not the source. Agents hear shots "from the door".
- Room-to-room tables precomputed per building at stream-in, refreshed when a door changes state.

### Speed of sound and bullet crack

- `arrivalTime = SimTime + distance / 343 m/s`.
- Supersonic **crack** is emitted along the trajectory near listeners and arrives before the muzzle report; it seems to come perpendicular to the trajectory. Skilled listeners use crack–thump timing (see [sound-localization-error.md](sound-localization-error.md)).

## Data

```cpp
// Sketch — cooked from SoundStimulusDef
enum class ESoundBand : uint8 { Low, Mid, High };
struct FSoundCategory {
    float      Loudness1m;     // dB
    ESoundBand Band;
    float      MaxRange;       // m
    float      SalienceBase;   // used by attention
    uint8      OnsetType;      // Impulsive / Continuous
    uint8      ThreatClass;
};

// Per building, built at stream-in
struct FPortalAcousticTable {
    uint16 NumRooms;
    TArray<float>  RoomToRoomLossDb;   // NumRooms²
    TArray<uint16> LastPortal;         // portal through which sound enters listener room
};
```

## Runtime

```
Per perception tick (30 Hz), worker threads:
  for each coalesced event (parallel-for, deterministic merge):
      candidates = ListenerGrid.Query(event.Pos, MaxRange(category))      // AI-owned spatial index
      for listener in candidates (SoA):
          L = Attenuate(event, listener)       // math + horizon lookup or portal table
          if L < listener.NoiseFloor + HearingThreshold → skip (early out)
          listener.Inbox.Push(event, L, arrivalTime = t + dist/343, perceivedFromPos)
```

Attenuate cases:
1. Both outdoors → distance + absorption + horizon diffraction.
2. Either indoors → portal table lookup (`RoomToRoomLossDb`), perceived position = last portal; plus through-wall alternative, take the louder.
3. Underground/tunnels → same portal graph.

Weather: wind adds ±1–3 dB downwind/upwind (optional); rain doesn't change propagation, it raises noise floors.

## Interfaces

- In: stimulus batches, ambient sources, AI spatial index, horizon grid, portal tables, door states.
- Out: inbox entries `{event ref, receivedDb, arrivalTime, perceivedFromPos, viaPortal}` per listener.

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| SpeedOfSound | m/s | 343 | fixed |
| AbsorptionHigh | dB/m | 0.02 | 0.005–0.05 |
| AbsorptionLow | dB/m | 0.002 | 0.0005–0.01 |
| HorizonDiffractionLossHigh | dB | 15 | 5–25 |
| HorizonDiffractionLossLow | dB | 6 | 2–12 |
| ClosedDoorLoss | dB | 20 | 10–30 |
| OpenDoorLoss | dB | 3 | 0–6 |
| WindowLoss | dB | 6 | 3–12 |

## Budgets

≤ 0.2 ms avg / 0.4 ms peak core-time on workers. Zero rays in the common case.

## LOD

- Near: full model (portals, through-wall, crack).
- Far: distance + horizon only; no portals unless building data is loaded.
- Very far: region-level "battle heard" events aggregated once per second per region.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Building not refined yet | Straight distance + default wall loss |
| Door state unknown | Assume closed |
| Listener grid overloaded | Process loudest events first |

## Debugging

Draw: sound rings, portal path lines, per-listener received dB vs floor. Trace: `SoundReceived(listener, event, dB, via)`.

## Tests & KPIs

- Shot in the next room heard through wall; footstep in the next room not heard.
- Indoor percept direction points to the door.
- Arrival delay equals distance/343 ± one tick.
- Golden tests on portal tables per sample building.

## Modding

Material acoustic losses (`MaterialAcoustics`) and categories are data.

## Open questions

- Whether to model reverb tail as a separate continuous "presence" signal indoors.

## See also

[hearing-reception-masking.md](hearing-reception-masking.md) · [sound-localization-error.md](sound-localization-error.md) · [../06-spatial-reasoning/cqb-room-portal-graph.md](../06-spatial-reasoning/cqb-room-portal-graph.md)
