---
title: "HTN domain: <Name>"
status: draft
owner: <designer>
last-updated: YYYY-MM-DD
depends-on: [../../squad-htn.md, ../../operators.md]
---

# HTN domain: <Name>

## Intent
What this tactic achieves and when a squad should use it.

## Preconditions / facts read
| Fact | Meaning | Threshold |
|---|---|---|

## Decomposition
```
<Compound>
├─ Method "<A>"   if <precondition>       priority N   (utility considerations: …)
│    → Operator(...)
│    → WaitUntil(..., timeout)
└─ Method "<Fallback>"
```

## Jobs posted
| Job | maxClaimants | Typical claimant | Lease |
|---|---|---|---|

## TQS queries used
## Hard rules (constraints)
## Replan triggers / invariants
## Failure handling
## Doctrine variations
## Tests
Golden plans (world state → plan), scenarios with temporal assertions, KPIs.
