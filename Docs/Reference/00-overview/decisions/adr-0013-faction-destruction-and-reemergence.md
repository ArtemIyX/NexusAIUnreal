---
title: "ADR-0013: Factions can be destroyed and may re-emerge"
status: accepted
owner: AI team
last-updated: 2026-11-26
---

# ADR-0013: Faction destruction and re-emergence

## Context
The first A-Life design said regions can be wiped but factions and species can never go globally extinct
(minimum global inflow). During the factions/reputation design the decision was changed for factions.

## Decision
- **Factions** can be **destroyed** globally: no POIs and no members → `Destroyed` (inflow stops, territory
  released, records archived, world event + rumours).
- A destroyed faction **may re-emerge** through a data-driven **re-emergence rule** (minimum dormant time, chance
  per strategic review, triggers such as surviving ex-members, a sponsor faction or unowned regions). Revived
  factions start small, out of player perception, and restore relations from the archive with modifiers.
- Lifecycle: `Active → Collapsing → Destroyed → Reemerging → Active`.
- **Creature species keep their global minimum inflow** (no global species extinction).
- Faction lifecycle and strategy are owned by the factions system (`ClaudeNotes/factions`); A-Life executes the
  population side.

## Options considered
| Option | Why not |
|---|---|
| Factions never die globally (previous) | Removes meaningful player/world outcomes |
| Permanent destruction | World can collapse into a monoculture with no recovery |
| **Destruction + re-emergence** | Chosen |

## Consequences
- + Real consequences for wars and player actions; the world can still recover.
- − Needs KPI on active-faction count, re-emergence invariants, and archive/restore of relations.
- Supersedes the faction part of "region yes, world no" in [economy-population-events](../../09-alife-lod/economy-population-events.md).
