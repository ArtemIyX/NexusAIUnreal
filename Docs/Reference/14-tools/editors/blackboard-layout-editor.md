---
title: Blackboard layout editor
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 01-core-runtime/blackboard-layout.md
  - 14-tools/cooker-and-binary-formats.md
related-adrs:
  - adr-0002-statetree-editor-custom-runtime
---

# Blackboard layout editor

## Purpose

Edit `UAIBlackboardLayout` assets — the **ABI between AI systems**. Perception, beliefs, squad sensors, utility, HFSM, HTN, TQS and daily life all read and write agent data through keys defined here; the cooker turns each key into a fixed byte offset. The editor makes keys discoverable, documented, safe to rename, and validated against producers and consumers.

## Users

| User | Use |
|---|---|
| AI programmers | Register keys backed by C++ fact producers, check layout size |
| Designers | Browse keys, create derived keys, read documentation, find usages |
| Modders | Extend layouts with appended keys and derived keys |

## Features

- Key table with filtering by category, producer, type, usage.
- Derived keys (expressions in the condition VM).
- Units and ranges (used by utility normalization defaults and validation).
- Layout preview (offsets, alignment, size, hash).
- Usage search and safe rename/refactor across assets.
- Archetype layouts: shared base + archetype extensions (human, creature, swarm, hazard).
- Mod layering (append-only).
- Live values from a selected agent in PIE.

## Asset fields edited

| Field | Type | Notes |
|---|---|---|
| `Name` | FName | Unique within layout chain |
| `Type` | enum | bool, int32, float, vec3, entity, track, tag, enum, fixed-array<N> |
| `Category` | FName | Threat, Self, Squad, Hazard, Needs, Social, Movement... |
| `Unit` | enum | m, s, m/s, deg, dB, 0..1, count, none |
| `Range` | float2 | Declared min/max (float/int) |
| `Default` | variant | Initial value on agent creation |
| `Description` | text | Required |
| `Producer` | ref | C++ producer id (auto from registry) or `Derived` |
| `DerivedExpr` | text | Condition VM expression (derived keys only) |
| `Persistence` | enum | Transient (per tick), Persistent (saved in record), LOD-compressed |
| `Replicated` | bool | Always false (AI never replicates); field shown read-only for clarity |
| `Deprecated` | bool + replacement | For migration |
| `ParentLayout` | ref | Base layout for archetype/mod extensions |

## UI layout (text mock)

### Main panel

```
┌ Blackboard: BB_HumanCombat  (parent: BB_AgentBase) ───────────────────────────────────────┐
│ [Filter: threat      ] [Category ▾ All] [Producer ▾ All] [Show inherited ☑]                │
│ [+ Key] [+ Derived] [Rename] [Deprecate] [Validate] [Usages] [Live: Agent 17 ▾]           │
├──────────────────────┬────────┬──────┬─────────┬───────────┬──────────┬──────┬────────────┤
│ Key                  │ Type   │ Unit │ Range   │ Producer  │ Persist. │ Uses │ Live value │
│ PrimaryThreat        │ track  │ —    │ —       │ Beliefs   │ Trans.   │ 41   │ T#3        │
│ ThreatDistance       │ float  │ m    │ 0–500   │ Beliefs   │ Trans.   │ 27   │ 37.4       │
│ ThreatUncertainty    │ float  │ m    │ 0–200   │ Beliefs   │ Trans.   │ 9    │ 4.1        │
│ RearThreatProb       │ float  │ 0..1 │ 0–1     │ Beliefs   │ Trans.   │ 6    │ 0.12       │
│ MagFraction          │ float  │ 0..1 │ 0–1     │ Inventory │ Trans.   │ 4    │ 0.80       │
│ Desperate ƒ          │ bool   │ —    │ —       │ Derived   │ Trans.   │ 3    │ false      │
│ ⤷ inherited: Health, Stamina, Stance, HandsState ...                                      │
└──────────────────────┴────────┴──────┴─────────┴───────────┴──────────┴──────┴────────────┘
```

### Details panel

```
┌ Key: ThreatDistance ─────────────────────────────────────────────────────────┐
│ Type float   Unit m   Range [0, 500]   Default 9999                          │
│ Category Threat   Persistence Transient                                      │
│ Producer: FBeliefFactsProducer::ThreatDistance (C++)                         │
│ Description: distance to primary threat's best mode (belief, never truth)    │
│ Offset 0x48  Size 4  Align 4                                                 │
│ Consumers (27): UP_HumanCombat.TakeCover · UP_HumanCombat.Engage ·           │
│                 HTN_HumanSquad.Assault(pre) · TQS_FindCover.WeaponRange ...  │
│ [Open consumer] [Copy reference]                                             │
└──────────────────────────────────────────────────────────────────────────────┘
```

### Derived key editor

```
┌ Derived: Desperate ─────────────────────────────────────────────────────────┐
│ Expr: Morale < 0.3 && MagFraction < 0.2 && !SquadNearby                     │
│ Type: bool ✓   Inputs: Morale, MagFraction, SquadNearby                     │
│ Test values: Morale [0.25] MagFraction [0.1] SquadNearby [false] → true     │
│ Bytecode: 14 ops · est. 40 ns                                               │
└─────────────────────────────────────────────────────────────────────────────┘
```

### Layout preview

```
Layout BB_HumanCombat: 312 B/agent (budget 1024)  hash 0x8F3A21C4
 0x000 AgentBase (96 B) | 0x060 Threat (64 B) | 0x0A0 Squad (48 B) | 0x0D0 Needs (40 B) ...
```

## Validation

| Rule | Severity |
|---|---|
| Key without producer and not derived | Error |
| Derived expression references unknown key or wrong type | Error |
| Derived cycle (A uses B uses A) | Error |
| Duplicate name across layout chain | Error |
| Mod layout removes/reorders/retypes base keys | Error |
| Truth-sounding name (`True*`, `Actual*`, `Real*Position`) | Error (truth-leak naming rule) |
| Float/int key without unit or range | Warning |
| Key with zero consumers | Warning |
| Missing description | Warning |
| Layout size > budget (1 KB/agent default) | Warning |
| Deprecated key still used | Warning with list of users |

## Workflows

**Programmer: add a new fact**
1. Implement producer in C++ and register `(name, type, unit)` in the fact registry.
2. Open layout → `+ Key` → pick producer from dropdown (fields prefilled).
3. Fill range, category, description → Validate → Save.
4. Cook; key appears in all editors' dropdowns; `reference/facts-and-blackboard-keys.md` regenerates.

**Designer: create derived key**
1. `+ Derived` → write expression with autocomplete.
2. Enter test values → check result.
3. Use the key in utility considerations or HFSM conditions.

**Rename / deprecate**
1. Select key → Rename → editor lists affected assets → Confirm (assets updated, recooked).
2. For mods: Deprecate with replacement; old name kept as alias for one version.

**Modder: extend layout**
1. Create layout with `ParentLayout = BB_HumanCombat`.
2. Append keys (derived keys or script-backed producers).
3. Validate: append-only rule enforced.

## Live preview / debug integration

- `Live: Agent N` column shows current values for the selected PIE agent (from trace Focused level).
- Clicking a value opens the Agent inspector at that key.

## Hot reload

- Any key add/remove/retype changes `BlackboardLayoutHash` → **requires agent re-creation**: the editor offers "restart AI" in PIE (agents rebuilt from records).
- Derived expression edits that do not change key types/offsets: hot reload allowed (bytecode swapped at next tick).
- Description/category edits: no cook impact.

## CI hooks

- Cook validation (errors fail the build).
- Unused/undocumented key report on nightly.
- Generated reference diff posted on merge requests that change layouts.

## Integration

- Cooker assigns offsets and `BlackboardLayoutHash`; cooked programs refuse to load on mismatch.
- `FAIParam*` details customizations read keys from here.

## Open questions

- Per-archetype layouts vs single union layout — proposed: shared base + archetype extensions.

## See also

- [utility-profile-editor.md](utility-profile-editor.md)
- [htn-domain-editor.md](htn-domain-editor.md)
- [../debugging/inspectors.md](../debugging/inspectors.md)
