---
title: Cooker and binary formats
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../01-core-runtime/blackboard-layout.md, ../01-core-runtime/condition-vm.md, ../04-decision/hfsm/statetree-authoring.md, ../17-modding/validation-and-versioning.md]
related-adrs: [adr-0002-statetree-editor-custom-runtime, adr-0005-own-tqs-instead-of-eqs, adr-0004-dual-utility-selection]
---

# Cooker and binary formats

## Purpose

Designers author AI content as Unreal assets (StateTree with our schema, utility profiles, HTN domains, TQS queries, blackboard layouts, perception/morale/creature profiles, activities, hazards...). The runtime never reads those UObjects. The **AI cooker** converts them into flat, versioned, validated **binary programs** that the AI thread executes. This file documents the cook pipeline, every cooked format, hashing/versioning and validation.

## Responsibilities / Non-goals

**Responsibilities**
- Read editor assets (UE editor module only), resolve references, compile expressions to [condition VM](../01-core-runtime/condition-vm.md) bytecode, bake curves to LUTs, assign blackboard offsets.
- Produce deterministic, versioned binaries (same input ⇒ same bytes).
- Validate content (structural, semantic, budget rules) and fail loudly with asset-level errors.
- Produce debug tables (index → editor GUID/name) and generated reference docs.
- Record asset → scenario dependencies for CI test selection.

**Non-goals**
- Runtime loading policy (streaming of AI binaries is handled by the asset manager like any data).
- Mod packaging (see [modding](../17-modding/modding-overview.md)); the same cooker is used for mods.

## Concepts

```
Editor assets (UObjects)                AI Cooker (editor module)                     Runtime (no UObjects)
───────────────────────                 ─────────────────────────                     ────────────────────
UAIBlackboardLayout          ─┐         1. Load + resolve references
UStateTree (AI schema)        │         2. Layouts → offsets, LayoutHash
UAIUtilityProfile             │         3. Expressions → VM bytecode
UAIHtnDomain                  ├───────► 4. Curves → 64-sample LUTs                ──► .aibin files
UAITacticalQuery              │         5. Programs → flat arrays + param blobs        (memcpy-loadable)
UAIPerceptionProfile ...      │         6. Validate (rules R1..Rn)                   ──► debug tables (.aidbg)
UAIActivityDef, UAIHazardDef ─┘         7. Hash, write, generate reference docs      ──► reference/*.md
                                        8. Emit dependency graph for CI                ──► deps.json
```

### Registries (shared contract between cooker and runtime)

| Registry | Contents | Hash used for |
|---|---|---|
| Verb registry | Verb names, param layouts, memory size/alignment | `VerbRegistryHash` |
| Predicate/function registry | VM natives, arity | `PredicateRegistryHash` |
| HTN operator registry | Operators, param layouts | `OperatorRegistryHash` |
| TQS registry | Generators, tests, cost classes, param layouts | `TqsRegistryHash` |
| Stimulus/hazard categories | IDs | `CategoryRegistryHash` |
| Blackboard layouts | Keys, offsets | `LayoutHash` |

A cooked file embeds every hash it depends on. At load, a mismatch refuses the file with a message naming the asset and the registry. This protects against mods built for another game version.

## Data

### File container

```cpp
// Sketch — every .aibin starts with this header
struct FAIBinHeader
{
    uint32 Magic;              // 'AIHF' HFSM, 'AIUT' utility, 'AIHN' HTN, 'AITQ' TQS, 'AIBB' layout, 'AIPR' profile...
    uint16 FormatVersion;
    uint16 Flags;              // HasDebugTable, IsModContent
    uint64 ContentHash;        // hash of payload (cache key, determinism check)
    uint32 LayoutHash;
    uint32 VerbRegistryHash, PredicateRegistryHash, OperatorRegistryHash, TqsRegistryHash, CategoryRegistryHash;
    uint32 NumSections;
    FAIBinSection Sections[];  // {Type, Offset, Size}: Header-relative, 16-byte aligned
};
```

All sections are POD arrays with relative offsets; loading = one read + pointer fix-ups (or direct use with offset accessors).

### HFSM program (`AIHF`)

```cpp
// Sketch
struct FHfsmState      { uint16 Parent, FirstChild, NumChildren, FirstTask, NumTasks,
                         FirstTransition, NumTransitions, FirstConsideration, NumConsiderations;
                         FVmProgramRef EnterCondition; uint8 Selection, Completion; uint16 Depth; uint32 MemoryOffset; };
struct FHfsmTransition { uint8 Trigger, Priority; uint32 EventMask; FVmProgramRef Condition; uint16 Target, CooldownTicks; };
struct FHfsmTask       { uint16 VerbId, ParamSize; uint32 ParamOffset, MemoryOffset; };
// Sections: States, Transitions, Tasks, Considerations, Params, Bytecode, Luts, Debug
```

Memory layout: a state's task memory follows its parent's; **siblings share memory** (only one path active). `AgentMemorySize` = max path memory; cook fails above budget.

### Utility profile (`AIUT`)

```cpp
// Sketch
struct FUtilityConsideration { FVmProgramRef Input; float InMin, InMax; uint16 Lut; uint16 DebugName; };
struct FUtilityOption        { uint16 OptionId; uint8 Bucket; float Weight; FVmProgramRef Enter;
                               uint16 FirstCons, NumCons, TargetGen, FirstTgtCons, NumTgtCons;
                               float MinDuration, Cooldown, Inertia, UpperBound; };
// Options sorted by bucket desc, UpperBound desc (enables pruning)
```

### HTN domain (`AIHN`)

```cpp
// Sketch
struct FHtnCompound  { uint16 FirstMethod, NumMethods; };
struct FHtnMethod    { FVmProgramRef Precondition; uint16 FirstSubtask, NumSubtasks, FirstCons, NumCons;
                       uint16 MinDurationTicks, CooldownTicks; uint8 Priority; uint8 InjectionLayer; };
struct FHtnSubtask   { uint8 Kind; uint16 Index; };
struct FHtnPrimitive { uint16 OperatorId; uint32 ParamOffset; FVmProgramRef Precondition, Effects, Invariant; };
```

Doctrine assets cook to per-faction **overlays**: weight multipliers, disabled methods, threshold overrides.

### TQS query (`AITQ`)

```cpp
// Sketch
struct FTqsTest  { uint16 TestId; uint8 Purpose, CostClass, ContextAggregate; uint16 ContextId;
                   float RangeMin, RangeMax, Weight, FilterMin, FilterMax; uint16 Lut; uint32 ParamOffset; };
struct FTqsQuery { uint16 FirstGen, NumGen, FirstTest, NumTest, TopK, MaxResults; uint8 SelectMode;
                   float MinSpacing; uint8 LodVariantMask; };
```

The cooker **sorts tests by cost class** (Cheap → Nav → Ray), filters before scores, and emits **LOD variants** (far variant strips Ray tests).

### Other cooked formats

| Magic | Source asset | Content |
|---|---|---|
| `AIBB` | Blackboard layout | Keys, offsets, defaults blob |
| `AIPR` | Perception / attention / vision / listener profiles | Thresholds, curves → LUTs, FOV zones |
| `AIMO` | Morale profile, personality, faction psych doctrine | Event deltas, thresholds, outcome weights |
| `AICR` | Species, ecology, attack, grab, psi ability defs | Creature data |
| `AIHZ` | Hazard defs | Footprints, time profiles, signatures, responses |
| `AIAC` | Activity, smart object, duty roster, culture defs | Daily life data + role subtree references |
| `AIWG` | World graph templates (POI templates, slot layouts) | Generation inputs |

### Debug tables (`.aidbg`)

Index → editor GUID + display name for states, transitions, options, considerations, methods, tests. Used by trace views and [editor live debug](debugging/editor-live-debug.md). Shipped for mod content (so mod authors get readable traces); stripped for base content in shipping if desired.

## Runtime (cook pipeline details)

### Expression compilation

Authored condition lists (StateTree-style AND/OR with indent) and expression assets are parsed into an AST, type-checked against the blackboard layout and predicate registry, constant-folded, and emitted as VM bytecode with forward jumps for short-circuit.

### Curve baking

`FRuntimeFloatCurve` → 64 evenly spaced samples over [0,1] after normalization; linear interpolation at runtime. The cooker verifies monotonicity when the asset declares it (e.g. considerations marked "monotone decreasing").

### Determinism of cooking

- Stable ordering everywhere (sort by GUID / name).
- No timestamps or machine paths in payloads.
- `ContentHash` identical across machines ⇒ CI caches cooked AI data.

### Validation rules (selection)

| ID | Rule | Severity |
|---|---|---|
| R1 | Every referenced blackboard key exists and has a compatible type | Error |
| R2 | Each blackboard key has exactly one writer | Error |
| R3 | Every verb/operator/test/predicate is registered; param layouts match | Error |
| R4 | HFSM: no unreachable states; leaves have tasks; utility parents have considerations on children | Error/Warning |
| R5 | HFSM: A↔B transition cycles without cooldown | Warning |
| R6 | HTN: every compound has a fallback method; recursion bounded; no method unreachable due to contradicting higher-priority preconditions | Error/Warning |
| R7 | Utility: every bucket has a fallback; weights within declared ranges; commitment bonus ≥ declared noise margin | Error |
| R8 | Utility: same input used twice in one option (double counting) | Warning |
| R9 | TQS: ray-cost tests without a preceding filter/TopK | Warning |
| R10 | Memory budgets: `AgentMemorySize`, blackboard size, TQS candidate cap | Error |
| R11 | Parameters within declared allowed ranges (all assets) | Error |
| R12 | Activities: role subtrees have exit paths; required anims/props exist; slots reachable (post-stream validation is runtime) | Error |
| R13 | Mod content: no override of protected IDs; injection targets exist | Error |

Errors stop the cook for that asset (other assets still cook); the report lists asset path, element GUID, rule ID and a fix hint.

### Generated reference

After cooking, the cooker writes [reference/](../reference/README.md) markdown: verbs, facts and blackboard keys, TQS generators/tests, HTN operators, stimulus categories, trace record types — always in sync with code.

### Dependency graph

`deps.json` maps each asset to the scenarios and arenas that use it (from scenario fixtures and profile references). CI uses it to run only affected behaviour tests on asset changes (see [sensitivity and regression](../15-testing-quality/sensitivity-and-regression.md)).

## Interfaces

| Reads | Writes |
|---|---|
| Editor assets, registries (from game C++ build), mod assets | `.aibin`, `.aidbg`, `reference/*.md`, `deps.json`, validation report |

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| `Cook.LutSamples` | samples | 64 | 32–256 |
| `Cook.MaxAgentMemory` | bytes | 4096 | 1024–16384 |
| `Cook.MaxVmProgramLength` | instr | 256 | 64–512 |
| `Cook.EmitDebugTables` | bool | true | — |
| `Cook.WarningsAsErrors` | bool | false (dev), true (release branch) | — |

## Budgets

Full AI content cook < 2 min on a dev machine; incremental cook of one asset < 2 s (hot reload loop). Cooked AI data in memory ~5 MB.

## Failure modes & fallbacks

| Failure | Behavior |
|---|---|
| Validation error | Asset not cooked; previous cooked version kept in dev (with warning banner); release build fails |
| Registry hash mismatch at load | File refused, readable error, agent falls back to archetype default program |
| Corrupt file | Content hash check fails → refused |

## Debugging

- Cook report UI in editor (errors clickable → open asset at element).
- Disassembler for `.aibin` (states, transitions, bytecode listing).
- Hot reload: recook on save → runtime swaps programs at a safe point (agents re-enter current state by debug GUID mapping, or restart from root if the state vanished).

## Tests & KPIs

- Golden tests: asset fixtures → expected binaries (byte-exact).
- Fuzz: mutated `.aibin` must be rejected or load safely.
- Validation unit tests per rule.
- KPI: cook time, number of warnings per content area.

## Modding

Mods are cooked with the same tool (modkit). Mod output is flagged `IsModContent`, includes debug tables, and is validated with the extra mod rules (R13, protected IDs, script hook budgets). See [validation and versioning](../17-modding/validation-and-versioning.md).

## Open questions

- Single combined `.aibin` per faction/archetype (fewer files) vs one file per asset (simpler hot reload)?
- Should doctrine overlays be applied at cook (one program per faction) or at load (shared program + overlay)?

## See also

[Blackboard layout](../01-core-runtime/blackboard-layout.md) · [Condition VM](../01-core-runtime/condition-vm.md) · [StateTree authoring](../04-decision/hfsm/statetree-authoring.md) · [HFSM runtime](../04-decision/hfsm/hfsm-runtime.md) · [Utility AI](../04-decision/utility/utility-ai.md) · [TQS overview](../06-spatial-reasoning/tqs/tqs-overview.md) · [Validation and versioning](../17-modding/validation-and-versioning.md)
