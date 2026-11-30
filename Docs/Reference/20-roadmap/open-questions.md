---
title: Open Questions
status: draft
owner: AI team
last-updated: 2026-11-25
---

# Open questions

Questions not yet decided. Each should become an ADR or a parameter decision.

| # | Question | Area | Notes / current default |
|---|---|---|---|
| Q1 | Scripting runtime for mods: Lua or WASM? | Modding | Decide at implementation; budget and API identical either way |
| Q2 | HTN/StateTree authoring long-term: keep StateTree/EQS editors or build own graph editors? | Tools | Start with StateTree/EQS front-ends (ADR-0002/0005) |
| Q3 | Exact tile size and loaded tile radius (affects tactical data memory ~15 MB estimate) | Spatial / world | Measure in M4 |
| Q4 | Server tick 30 or 60 Hz for AI on dedicated servers | Server | 60 Hz default; 30 Hz variant supported |
| Q5 | Player arrest details at checkpoints: always jail, or fines for minor offences? | Psychology / A-Life | Real jail POI exists; minor offence handling open |
| Q6 | Bounties on players in co-op: can other players take them (PvP)? | A-Life | AI-only by default |
| Q7 | Full psi player control: allowed actions per creature/difficulty (walk only vs fire) | Creatures | Designer-configurable; default walk + forced look |
| Q8 | Hardware presets: how "AI quality" scales caps (rays, rates) without affecting fairness | Performance | Fairness floor fixed across presets |
| Q9 | How many seeded legends per species by default | Creatures / A-Life | World config (e.g. 100 bears, 50 dogs) |
| Q10 | Which factions treat shelters as truce zones during emissions | Environment | Doctrine data |
| Q11 | Recruited prisoners: exact duration/task limits for temporary helpers | Psychology | Temporary only (decided); limits open |
| Q12 | Barks/voice content pipeline (states → lines) | Content | Out of this layer; needs the state catalogue from AI |

See [risks](risks.md), [milestones](milestones.md).
