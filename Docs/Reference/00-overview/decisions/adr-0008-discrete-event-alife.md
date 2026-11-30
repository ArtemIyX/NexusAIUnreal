---
title: "ADR-0008: Discrete-event A-Life with records"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0008: Discrete-event A-Life

## Context
Thousands of agents must live, travel, fight and trade without the player. Ticking them is too expensive; classic
offline A-Life suffered teleports, loot changes and pop-in.

## Decision
- Very-far simulation is **event-driven** (priority queue of next-event times: arrivals, activity ends, need
  thresholds, encounters, combat rounds, world events). Position on the world graph is a function of time.
- One **persistent record** per agent/squad; **intent** is the bridge between tiers; inventory becomes concrete on
  first materialization and stays concrete; common creatures as **population records**.
- Statistical combat **calibrated** against near-tier arenas.
- Promotion: catch-up, invisible placement via TQS, mid-fight joins.

## Consequences
- + Idle squads cost nothing; exact catch-up after budget overruns; deterministic saves.
- − Calibration work; strict rules for promotions/demotions.

See [discrete-event-simulation](../../09-alife-lod/discrete-event-simulation.md), [tier-transitions](../../09-alife-lod/tier-transitions.md).
