---
title: "ADR-0003: HTN for squad and platoon tactics"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0003: HTN for squad and platoon tactics

## Context
FEAR-style per-soldier GOAP struggles in open terrain and is hard to tune. Squad tactics (bounding overwatch,
fix-and-flank, room clearing, siege) are known recipes that designers want to control and doctrine-vary.

## Decision
Squads, platoons and creature packs plan with an **HTN** over a compact squad world state. Primitives are **orders**
(assign role, post job, move element via TQS, wait-until, callout, shift/lift fire). Plans are **phases with sync
points**. Valid methods may be ranked by utility and faction **doctrine**; commitment via method trace.
GOAP remains an option only for open-ended individual sandbox goals (A-Life needs, covert agendas).

## Options considered
| Option | Why not |
|---|---|
| Per-agent GOAP | Expensive, unpredictable, weak squad coordination, poor open-terrain play |
| Scripted squad behaviours | Rigid, explode combinatorially |
| **HTN + job board** | Chosen: authorable, cheap, predictable, coordinates via jobs |

## Consequences
- + Designers author tactics; doctrine data varies factions; cheap planning (~dozens of steps).
- − Needs good squad sensors (fire superiority, viewsheds) to choose well; domains must always have fallbacks.

See [squad-htn](../../04-decision/htn/squad-htn.md).
