---
title: Mod Validation and Versioning
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 17-modding/data-layering-and-injection.md
related-adrs: []
---

# Mod Validation and Versioning

## Purpose

Make sure that every combination of base data and mods either produces a **valid, safe, cooked AI dataset** or fails with **readable errors** — and that mods built for an older game version are detected, not crashed.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Cook-time validation rules (shared with base game) | Content quality review |
| Registry hashes and schema versions | Distribution platform policies |
| Error reporting for modders and players | |

## Concepts

### Versioned registries

| Registry | Hash in cooked header |
|---|---|
| Verb registry (names + param layouts) | `VerbRegistryHash` |
| HTN operators | `OperatorRegistryHash` |
| TQS generators/tests | `TqsRegistryHash` |
| Fact vocabulary / blackboard layout | `BlackboardLayoutHash` |
| Stimulus categories | `StimulusRegistryHash` |
| Script API | `ScriptApiVersion` |

A mod declares the game version range; cooked mod data stores the hashes it was built against. On mismatch: **recook from source** if the mod ships source assets; otherwise refuse with a clear message.

### Validation rules (examples)

| Rule | Severity |
|---|---|
| Unknown verb/operator/test/fact referenced | Error |
| Parameter outside declared range | Error or clamp+warning (per schema) |
| HTN compound without fallback method | Error |
| HTN unbounded recursion | Error |
| Method never applicable (contradicts higher-priority method) | Warning |
| Utility bucket without fallback option | Error |
| Utility option with > 6 considerations | Warning |
| Same input used twice in one option (double counting) | Warning |
| Transition cycle without cooldown | Warning |
| Activity without valid Exit path / missing animation/prop | Error |
| Smart object slot unreachable in template validation | Warning |
| Species missing required locomotion/anim set for declared roles | Error |
| Swarm count above cap | Warning (clamped at runtime) |
| Script declares hook in hot path | Error |
| Script memory declaration above limit | Error |
| Hazard without signatures (unperceivable) | Warning |
| Grab without telegraph windup ≥ species minimum | Error (fairness) |
| Missing debug names | Warning |

### Severity outcomes

| Severity | Outcome |
|---|---|
| Error | Asset (or whole mod if critical) disabled; listed in mod log |
| Warning | Loaded; listed in modkit report |
| Info | Modkit only |

## Data

```cpp
// Sketch
struct FAIValidationIssue {
    EIssueSeverity Severity;
    FName          RuleId;
    FString        AssetId;        // with element path
    FName          LayerId;        // which mod
    FString        Message;        // readable, with fix hint
};
```

## Runtime

- Modkit: validation on save and on cook; full report.
- Game start: merged validation (cached by content hash); errors disable offending content.
- Player-facing: concise mod log ("Mod X: 2 assets disabled — open mod log").

## Interfaces

- `AIValidate --mods ModA,ModB --report report.html`
- Report links each issue to the asset editor.

## Parameters

| Parameter | Default |
|---|---|
| Treat warnings as errors (modkit option) | Off |
| Cache validation by content hash | On |

## Budgets

Validation of full dataset ≤ 30 s; cached afterwards.

## Failure modes & fallbacks

| Situation | Behaviour |
|---|---|
| Registry hash mismatch, no source | Mod refused with version message |
| Partial failure | Only failing assets disabled; dependents checked again |
| Validator crash | Fuzzed; treated as P0 bug |

## Debugging

Issue list with provenance; "explain merged value" for patched fields.

## Tests & KPIs

Fuzzed mod datasets; validator rule unit tests; KPI: % community mods validating clean per game update.

## Modding

Modders see exactly the same rules as the base game team.

## Open questions

- Automatic migration scripts for renamed ids across game versions.

## See also

- [data-layering-and-injection.md](data-layering-and-injection.md), [scripting-sandbox.md](scripting-sandbox.md)
