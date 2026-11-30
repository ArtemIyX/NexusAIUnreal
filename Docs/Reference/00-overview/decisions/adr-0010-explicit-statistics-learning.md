---
title: "ADR-0010: Explicit statistics for learning and adaptation"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0010: Explicit statistics for learning

## Context
The AI should learn player habits (combat, routes, loadout, tricks) at fight, individual and faction scope, while
staying explainable, testable, bounded and fun.

## Decision
Learning uses **explicit decaying statistics** (Beta distributions, decayed histograms, route edge weights) built only
from **perceived** observations; tendencies act only above confidence thresholds; adaptation flows through **bounded
hooks** (per-hook caps + total budget) into priors, TQS weights, HTN scores, utility, attention priors, A-Life and
economy-limited loadouts. Learning never changes skill (aim, reaction, perception accuracy). Adaptation is readable
(barks, rumours, behaviour). No ML policies.

## Consequences
- + Every adaptation traceable; metamorphic/bounds tests; player can outplay it.
- − Counters must be designed per tendency (each with a documented weakness).

See [learning-and-adaptation](../../03-memory-beliefs/learning-and-adaptation.md).
