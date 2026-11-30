---
title: In-game AI overlay
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 14-tools/debugging/trace-system.md
  - 14-tools/debugging/inspectors.md
  - 14-tools/debugging/timeline-and-aitrace.md
related-adrs: []
---

# In-game AI overlay

## Purpose

World-space debug drawing of AI state, so anyone can see at a glance what agents **perceive, believe, intend and reserve**. It is the first tool used when "the AI did something weird". Available in dev builds and in the modkit (`-aidebug`), never in shipping.

## Users

| User | Typical use |
|---|---|
| AI programmers | Verify perception rays, beliefs, reservations, tickets |
| Designers | Watch tactics, squads, daily life, tune by eye |
| QA | Reproduce and capture bugs with visual context |
| Modders | Understand how modded assets behave |

## Features

### Layers

Each layer is toggleable and filterable (selected agent / squad / faction / all within radius).

| Layer | Shows | Required trace level |
|---|---|---|
| Agent badges | Icon + short text above head: option/state, role, arousal, morale state, LOD tier colour | Summary |
| Vision | FOV zones, attention spotlight, rays (green clear / yellow foliage-attenuated / red blocked), VisPair stage per target | Focused |
| Hearing | Sound rings, portal propagation paths, received dB / SNR per listener, perceived wedge vs true source | Focused |
| Smell | Puffs, wind arrows, ground trails coloured by age | Focused |
| Beliefs | Particles coloured by weight, modes, σ circles, expected reappearance points, **ghost: believed vs true** | Focused |
| Tactical | Cover points + 16-dir masks, reservations (agent→point lines), fire lanes, sectors, nav path coloured by cost profile | Summary |
| Influence maps | Threat, danger memory, control, enemy viewshed, dead ground (heatmaps) | Summary |
| Squad | Elements, roles, job claims, attack tokens, formation slots, tactical picture gauge | Summary |
| Hazards | Fire/smoke/gas/radiation/anomaly fields, forecast fronts, hazard tracks, escape candidates | Focused |
| Body channels | Move/look/aim/lean arrows with limit cones, stance transition %, traversal link state | Focused |
| Aim | Aim line vs desired aim point, error ellipse at target distance, chosen body point | Focused |
| Daily life | Slots (free/reserved/occupied), scenes and roles, duty coverage, vigilance bars | Summary |
| A-Life edge | Promotion/demotion radii, pinned squads, placement query candidates | Summary |
| Performance | Per-agent µs heat (colour), ray budget bar, overload step indicator | Summary |

### Interaction

- Hover agent → tooltip with one-line status.
- Click agent → select + open Agent inspector.
- Shift-click → add to selection (multi-agent compare).
- `Ctrl+F` → freeze time (AI thread paused, world paused), overlay keeps drawing.
- Number keys toggle layer presets ("Combat", "Stealth", "Daily life", "Perf").

## UI layout (text mock)

```
┌ AI Overlay [F6] ─────────────────────────────────────────────────────────────────┐
│ Preset: [Combat ▾]   Filter: (•) Selected ( ) Squad ( ) Faction [Military ▾]      │
│         ( ) All within [80] m                                                     │
│ Layers: [x] Badges [x] Vision [ ] Hearing [ ] Smell [x] Beliefs [x] Tactical      │
│         [ ] Influence [x] Squad [ ] Hazards [ ] Body [x] Aim [ ] Daily [ ] Perf   │
│ Trace level for selection: Focused (auto-raised)                                  │
└───────────────────────────────────────────────────────────────────────────────────┘

World view (example):
        [Second · Combat/TakeCover .71 (+.23) · Shaken · NEAR]
                 o──────▶ (aim)   ◌ ghost "player believed here" σ 4 m
           ╲ green ray  ╲ yellow ray (foliage T=.42)
   ▣ cover point (mask ▓▓░░▓▓▓░...) ── reserved by Second
```

### Badge format

```
<Name> · <Bucket>/<Option or HFSM leaf> <score> (+margin) · <MoraleState> · <Tier>
```

## Data it edits / reads

| Source | Data |
|---|---|
| Trace records (live or recorded) | Decisions, perception samples, beliefs, claims |
| Snapshot | Positions, stance, body channels |
| Field layers | Hazard and influence grids |
| Tactical data | Cover points, portals, horizon |

Edits nothing (read-only), except debug commands from the command palette (freeze, step, force state) which go through the debug command channel.

### Draw primitive budget

```cpp
// Sketch
struct FOverlayBudget {
    uint32 MaxLines   = 20000;
    uint32 MaxSpheres = 2000;
    uint32 MaxTexts   = 400;
    float  TextCullDistance = 60.f;   // m
};
```

When over budget, primitives are culled by distance from camera, then by layer priority (Badges > Tactical > Beliefs > Vision > rest).

## Validation

- Layers that need a higher trace level show "no data — raise to Focused?" and raise it for the current selection on confirm.
- When drawing from a recording, a banner shows `REPLAY t=18342 (−12.4 s)` to avoid confusion with live state.
- Ghost-vs-truth layer is disabled in network clients (truth not available) unless connected to server debug channel.

## Workflows

**Investigate "he saw me through a bush"**
1. F6 → preset Stealth → select the agent.
2. Watch Vision layer: rays to the player's body points with transmittance labels.
3. Freeze when the stage changes; open Perception inspector for gain breakdown.

**Watch a squad flank**
1. Preset Combat, filter Squad.
2. Enable Influence (enemy viewshed) + Tactical.
3. Verify the manoeuvre path stays in dead ground; check fire lanes.

**Check a camp**
1. Preset Daily life, filter All within 50 m.
2. See slot reservations, scenes, duty coverage, guard vigilance.

## Integration

- Draws via the custom renderer's debug primitive API.
- Consumes the trace system; in paused/scrub mode draws from the recorder at tick t.
- Dedicated server: overlay on a client subscribed to the server debug channel (dev only).
- Opens inspectors, timeline and editor live debug from context menu.

## Tests

| Test | Expectation |
|---|---|
| Overlay off | Zero AI-thread cost (no trace level raise) |
| Overlay on, 100 near agents, all layers | Within primitive budget; frame cost ≤ 2 ms render-side |
| Recorded playback | Identical drawing to live at same tick (golden image of primitives list) |
| Client without debug channel | Ghost layer hidden, no truth leak to clients |

## Open questions

- Should designers be able to save custom presets per project? Proposed: yes, in user settings.
- VR/ultrawide text scaling — low priority.

## See also

- [trace-system.md](trace-system.md)
- [inspectors.md](inspectors.md)
- [timeline-and-aitrace.md](timeline-and-aitrace.md)
