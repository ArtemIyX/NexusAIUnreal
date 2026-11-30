---
title: "ADR-0002: StateTree editor as authoring front-end, custom HFSM runtime"
status: accepted
owner: AI team
last-updated: 2026-11-25
---

# ADR-0002: StateTree editor, custom HFSM runtime

## Context
We don't want Behavior Trees. UE StateTree has a good authoring model (hierarchical states, prioritized transitions,
concurrent tasks, utility selection) but its runtime assumes UObject owners, per-instance memory, reflection-based
bindings and the game thread. We need thousands of agents ticking on the AI thread, mod-cooked binaries and SoA memory.

## Decision
- **Author** behaviour in the StateTree editor with a **custom schema** that allows only AI descriptor structs
  (no Blueprint tasks, no external UObject data).
- Task parameters use **our own `FAIParam*` types** (literal / blackboard / snapshot), not StateTree bindings.
- A **cooker** converts StateTree editor data into a flat HFSM binary; a **custom runtime** executes it.
- **Phase 1:** descriptors also run under stock StateTree on the game thread (adapter) for prototyping.
- **Fallback:** if editor-data churn across engine versions becomes costly, replace the front-end with our own graph
  editor; binary format and runtime stay.

## Options considered
| Option | Why not |
|---|---|
| Stock StateTree runtime | UObject/game-thread assumptions, no SoA batching, binding reflection at runtime |
| Fully custom editor from day one | Months of tooling before value |
| **StateTree editor + custom runtime** | Chosen |

## Consequences
- + Familiar editor and debugger; data-oriented runtime; mod-safe cooked format with hashes.
- − Cooker must track StateTree editor-data changes per engine upgrade (reference-asset cooker tests).

See [statetree-authoring](../../04-decision/hfsm/statetree-authoring.md), [hfsm-runtime](../../04-decision/hfsm/hfsm-runtime.md).
