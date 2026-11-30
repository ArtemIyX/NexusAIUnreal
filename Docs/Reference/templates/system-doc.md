---
title: <System name>
status: draft            # draft | review | approved | implemented
owner: <team or person>
last-updated: YYYY-MM-DD
depends-on: [<relative paths>]
related-adrs: [<ADR-xxxx>]
---

# <System name>

## Purpose
One paragraph: what problem this system solves and for whom.

## Responsibilities / Non-goals
- Responsible for: …
- Not responsible for: … (name the system that is)

## Concepts
Terms, diagrams (ASCII/Mermaid), state machines.

## Data
Structs, assets, cooked formats. Mark code as **Sketch** until implemented; then link to source.

## Runtime
Algorithms, update rates, threading, ordering, LOD behaviour per tier.

## Interfaces
| Direction | What | Where |
|---|---|---|
| Reads | facts / snapshot fields / ports | … |
| Writes | facts / commands / events / tickets | … |

## Parameters
| Name | Unit | Default | Allowed range | Notes |
|---|---|---|---|---|

Every tunable has a declared range (validated by the cooker and swept by the sensitivity runner).

## Budgets
CPU per tick/agent, memory, caps, and what is deferred under overload.

## Failure modes & fallbacks
What can go wrong and what the system does (never crash; always a fallback).

## Debugging
Trace records, overlay layers, inspector panels.

## Tests & KPIs
- Invariants (property tests)
- Scenarios (temporal assertions)
- KPIs and target bands
- Perf gates

## Modding
What is overridable, how it is validated.

## Open questions

## See also
